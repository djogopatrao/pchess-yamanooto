#!/usr/bin/env python3
"""Dois MSX no openMSX, com o programa de verdade, jogando pela rede simulada.

As portas 0x5C e 0x5D de cada um são atendidas pelo código do firmware, neste
processo: o openMSX para a cada acesso e pergunta por TCP local. As teclas são
digitadas como por uma pessoa.

Uma máquina com ":dos1" ou ":dos2" roda o PCHESSU.COM no MSX-DOS, com a BIOS UNAPI do
SM-X num cartucho; ela fala com o módulo WiFi simulado pelas portas 6 e 7. Os
arquivos não vêm com o jogo. Uma só máquina, sem --bios: ensaia a falta da UNAPI. A BIOS é o ESP8266.rom de MSX-SM/WiFi, em
github.com/ducasp/MSX-Development, e os do DOS estão em tools/build/DOS da MSXgl.

Com --internet, jogam na sala pela internet, com o servidor IRC de irc.py.

Uso: python3 openmsx.py [--internet] [--maquinas A,B:dos2] [--bios ESP8266.rom] [--dos PASTA] [--fotos PASTA]"""
import argparse
import ctypes
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

import base
import irc

OUT = base.AQUI.parent / "out"
TCL = r'''
set s [socket 127.0.0.1 PORTA]
fconfigure $s -translation binary -buffering none
proc perguntar {l} { puts -nonewline $::s "$l\n"; gets $::s r; return $r }
PORTAS
proc ordem {} {
    set l [perguntar "o 0 [machine_info time]"]
    if {$l ne ""} { if {[catch $l r]} { set r "erro $r" }; perguntar "a 0 0 [string map {"\n" " "} $r]" }
    after time 0.05 ordem
}
proc texto {end n} { set t ""; for {set i 0} {$i < $n} {incr i} { set c [debug read memory [expr {$end + $i}]]; if {$c == 0} break; append t [format %c $c] }; return $t }
proc w {a} { expr {[debug read memory $a] + 256 * [debug read memory [expr {$a + 1}]]} }
set renderer SDLGL-PP
after time 1 ordem
'''
CARTUCHO = r'''
debug set_bp ESTADO {} { reg A [perguntar "r 0 [machine_info time]"] }
debug set_bp DADO {} { reg A [perguntar "r 1 [machine_info time]"] }
debug set_watchpoint write_io 0x5C {} { perguntar "w 0 [machine_info time] $::wp_last_value" }
debug set_watchpoint write_io 0x5D {} { perguntar "w 1 [machine_info time] $::wp_last_value" }
'''
# A BIOS tem um "in a,(6)" ou "in a,(7)" em cada espera: para logo depois de cada um.
SISTEMA = "list [w 0xF349] [w 0xFC4A] [w 0xFD9F] [w 0xFDA1]"     # HIMSAV, HIMEM e o gancho H.TIMI
SMX = r'''
foreach a {ESTADOS} { debug set_bp $a {[pc_in_slot 1]} { reg A [perguntar "r 0 [machine_info time]"] } }
foreach a {DADOS} { debug set_bp $a {[pc_in_slot 1]} { reg A [perguntar "r 1 [machine_info time]"] } }
foreach a {BLOCOS} { debug set_bp $a {[pc_in_slot 1]} { debug write memory [expr {[reg HL] - 1}] [perguntar "r 1 [machine_info time]"] } }
debug set_watchpoint write_io 6 {} { perguntar "w 0 [machine_info time] $::wp_last_value" }
debug set_watchpoint write_io 7 {} { perguntar "w 1 [machine_info time] $::wp_last_value" }
'''


class Modulo:
    """O WiFi do SM-X visto pelas portas 6 (dado, comando da serial) e 7 (pedido, estado)."""
    def __init__(self, lib):
        self.l, self.pedido, self.resp, self.pedidos = lib, b"", bytearray(), 0
        lib.fw_pedir(b"", 0, None)

    def fw_passo(self, us):
        self.l.fw_passo(us)

    def fw_ler(self, dado):
        if not dado:
            return 1 if self.resp else 0
        return self.resp.pop(0) if self.resp else 0xFF

    def fw_escrever(self, dado, v):
        if not dado:
            if v == 20:
                self.resp.clear(); self.pedido = b""
            return
        self.pedido += bytes([v])
        p = self.pedido
        if p[0] > 29 and p[0] != 206:                 # os de uma letra, da partida: módulo que não responde
            self.pedido = b""
        elif len(p) >= 3 and len(p) == 3 + p[1] * 256 + p[2]:
            r = ctypes.create_string_buffer(600)
            n = self.l.fw_pedir(p, len(p), r)
            self.resp += r.raw[:n]
            self.pedido, self.pedidos = b"", self.pedidos + 1


class Modem(irc.Tcp, base.Jogador):
    pass


class Msx:
    def __init__(self, n, maquina, rede, pasta):
        self.j = Modem(bytes([10, 0, 0, n + 1]), n + 1)   # daqui só se usa o firmware
        maquina, _, self.dos = maquina.partition(":")
        self.prog = "pchessu" if self.dos else "pchess"
        self.portas = Modulo(self.j.l) if self.dos else self.j.l
        self.rede, self.n, self.t = rede, n, 0.0
        self.ordens, self.respostas, self.trava = [], [], threading.Lock()
        srv = socket.create_server(("127.0.0.1", 0))
        s = simbolos(self.prog)
        d = pasta / f"msx{n}"
        (d / "home").mkdir(parents=True)
        if self.dos:
            bios = ARGS.bios.read_bytes() if ARGS.bios else b""
            def depois(*cod):
                return " ".join(str(0x4002 + i) for i in range(len(bios) - 1) if bios[i:i + 2] in cod)
            portas = SMX.replace("ESTADOS", depois(b"\xdb\x07")).replace("DADOS", depois(b"\xdb\x06")).replace("BLOCOS", depois(b"\xed\xa2"))
            (d / "disco").mkdir()
            for a in ("MSXDOS.SYS", "COMMAND.COM") if self.dos == "dos1" else ("MSXDOS2.SYS", "COMMAND2.COM"):
                shutil.copy(ARGS.dos / a, d / "disco")
            shutil.copy(OUT / "PCHESSU.COM", d / "disco")
            (d / "disco/AUTOEXEC.BAT").write_text("PCHESSU\r\n")
            midia = [*(["-carta", str(ARGS.bios), "-romtype", "0x4000"] if bios else []), "-diska", str(d / "disco")]
        else:
            portas = CARTUCHO.replace("ESTADO", str(s["_rede_estado_lido"])).replace("DADO", str(s["_rede_ler_lido"]))
            midia = ["-carta", str(OUT / "pchess.rom"), "-romtype", "Yamanooto"]
        tcl = TCL.replace("PORTAS", portas).replace("PORTA", str(srv.getsockname()[1]))
        (d / "r.tcl").write_text(tcl)
        env = dict(os.environ, SDL_VIDEODRIVER="offscreen", SDL_AUDIODRIVER="dummy", OPENMSX_HOME=str(d / "home"))
        env.setdefault("OPENMSX_USER_DATA", str(Path.home() / ".openMSX/share"))
        self.log = open(d / "log", "w+")
        self.p = subprocess.Popen(["openmsx", "-machine", maquina, *midia,
                                   "-script", str(d / "r.tcl")], env=env, stdout=self.log, stderr=subprocess.STDOUT)
        srv.settimeout(20)
        self.c, _ = srv.accept()
        srv.close()
        threading.Thread(target=self.atender, daemon=True).start()

    def atender(self):
        f = self.c.makefile("rb")
        for l in f:
            q, dado, t, *v = l.decode("latin1").rstrip("\n").split(" ", 3)
            r = ""
            if q == "a":
                self.respostas.append(v[0])
            else:
                with self.rede.trava:
                    us, self.t = int((float(t) - self.t) * 1e6), float(t)
                    self.portas.fw_passo(max(us, 40) + 39)
                    if q == "r":
                        r = str(self.portas.fw_ler(int(dado)))
                    elif q == "w":
                        self.portas.fw_escrever(int(dado), int(v[0]))
                    elif self.ordens:
                        r = self.ordens.pop(0)
                    self.rede.levar(self)
            try:
                self.c.sendall((r + "\n").encode())
            except OSError:
                return

    def tcl(self, cmd):
        n = len(self.respostas)
        self.ordens.append(cmd)
        fim = time.time() + 20
        while len(self.respostas) == n:
            if time.time() > fim:
                raise AssertionError(f"msx{self.n} parou de responder")
            time.sleep(0.01)
        return self.respostas[n]

    def digitar(self, t, espera=0.3):
        self.tcl('type_via_keybuf "' + t + '"')
        time.sleep(espera)

    def tecla(self, linha, bit):
        self.tcl(f"keymatrixdown {linha} {bit}; after time 0.06 {{keymatrixup {linha} {bit}}}")
        time.sleep(0.25)

    def sistema(self):
        """Repete se a máquina estava com outro slot na página 3 naquele instante."""
        while "65535" in (r := self.tcl(SISTEMA)):
            time.sleep(0.05)
        return r

    def status(self):
        return self.tcl(f"texto {simbolos(self.prog)['_status_text']} 48")

    def tabuleiro(self):
        e = simbolos(self.prog)["_board"]
        return "".join(chr(int(x)) if x != "0" else "." for x in self.tcl(
            f"set l {{}}; for {{set i 0}} {{$i < 64}} {{incr i}} {{ lappend l [debug read memory [expr {{{e} + $i}}]] }}; set l").split())


class Terceiro:
    """Um jogador a mais na sala, sem MSX: o código do jogo, em tempo real."""
    dos = ""

    def __init__(self, rede):
        self.j, self.rede, self.vivo = base.Jogador(bytes([10, 0, 0, 99]), 99), rede, True
        self.j.cmd("pchess join msx")
        threading.Thread(target=self.rodar, daemon=True).start()

    def rodar(self):
        t = time.time()
        while self.vivo:
            time.sleep(0.01)
            with self.rede.trava:
                agora = time.time()
                self.j.passo(int((agora - t) * 1e6)); t = agora
                self.rede.levar(self)

    def status(self):
        with self.rede.trava:
            return self.j.tela()


class Servidor(irc.Internet):
    """O IRC para os MSX emulados, em tempo real."""
    def __init__(self, rede):
        super().__init__(1)
        self.j, self.ligado = [m.j for m in rede.m], [False] * len(rede.m)
        threading.Thread(target=self.rodar, args=(rede,), daemon=True).start()

    def rodar(self, rede):
        antes = time.time()
        while True:
            time.sleep(0.01)
            with rede.trava:
                agora = time.time()
                self.passo((agora - antes) * 1000); antes = agora


class Rede:
    def __init__(self):
        self.trava, self.m, self.extra, self.n = threading.RLock(), [], [], 0

    def levar(self, de):
        for para, porta, d in de.j.saidas():
            self.n += 1
            for m in self.m + self.extra:
                if m is not de and para[:4] in (b"\xff" * 4, m.j.ip) and m.j.l.fw_porta() == int.from_bytes(para[4:], "little"):
                    m.j.chegar(de.j.ip, porta, d)


_s = {}
ARGS = None


def simbolos(prog):
    s = _s.setdefault(prog, {})
    if not s:
        for l in (OUT / f"{prog}.noi").read_text().splitlines():
            p = l.split()
            if len(p) == 3 and p[0] == "DEF":
                s[p[1]] = int(p[2], 0)
        # As variáveis "static" só aparecem na tabela do módulo, contadas do começo da
        # área; no primeiro módulo (inicio*.s), _vram_n é o último byte de _DATA.
        inicio = {l.split()[0]: int(l.split()[1], 16) for l in (OUT / f"{prog}.map").read_text().splitlines()
                  if l.startswith("_INITIALIZED ") and "bytes" in l}
        for l in (OUT / f"{prog}.sym").read_text().splitlines():
            p = l.split()
            if len(p) == 4 and p[0] in "12" and p[1].startswith("_"):
                s.setdefault(p[1], int(p[2], 16) + (s["_vram_n"] + 1 if p[0] == "1" else inicio["_INITIALIZED"]))
    return s


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--maquinas", default="Panasonic_FS-A1ST,Philips_NMS_8245")
    p.add_argument("--fotos", type=Path)
    p.add_argument("--bios", type=Path)
    p.add_argument("--dos", type=Path)
    p.add_argument("--internet", action="store_true")
    a = p.parse_args()
    sala, espera = ("3", " - WAITING") if a.internet else ("2", "SEARCHING")
    global ARGS
    ARGS = a
    if ":" in a.maquinas and "," in a.maquinas and not a.bios:
        p.error("para jogar em rede, o MSX-DOS precisa de --bios")
    if ":" in a.maquinas and not a.dos:
        p.error("MSX-DOS precisa de --dos, a pasta com MSXDOS.SYS e os outros")
    pasta, rede = Path(tempfile.mkdtemp(prefix="pchess_msx_")), Rede()
    passos, antes = [], []

    def ate(cond, s, oque):
        fim = time.time() + s
        while not cond():
            if time.time() > fim:
                raise AssertionError(f"{oque}; telas: {[m.status() for m in rede.m]}")
            time.sleep(0.2)
        passos.append(oque)

    def foto(nome):
        if a.fotos:
            a.fotos.mkdir(parents=True, exist_ok=True)
            for m in rede.m:
                m.tcl(f'screenshot -raw "{(a.fotos / f"{nome}_{m.n}.png").resolve()}"')

    def sair_do_dos():
        """Volta à linha de comando, com o sistema inteiro, e roda de novo."""
        for m, era in zip(rede.m, antes):
            if not m.dos:
                continue
            for vez in 1, 2:
                m.digitar("\\x1b", 1)
                for _ in range(6):
                    m.digitar("\\x1f", 0.2)
                foto(f"8_menu_dos_{vez}"); m.digitar("\\r", 1)
                if m.status().startswith("LEAVE"):
                    m.digitar("y", 0.5)
                ate(lambda: ">" in m.tcl("get_screen"), 20, f"saiu para o DOS ({m.dos})")
                time.sleep(3)           # o DOS joga fora o que se digita antes de ele ficar pronto
                m.tcl('type "dir\\r"')
                ate(lambda: str((OUT / "PCHESSU.COM").stat().st_size) in m.tcl("get_screen").split("PCHESSU")[-1], 30, "DIR"); time.sleep(3); foto(f"9_dos_{vez}")
                conferir = m.sistema()
                ate(lambda: conferir == era, 1, f"memória do sistema: {era} e {conferir}")
                if vez == 1:
                    m.tcl('type "pchessu\\r"'); ate(lambda: "LOCAL" in m.status() and "NETWORK" in m.status(), 60, "rodou de novo")
                    m.digitar(sala); m.digitar("so\\r"); ate(lambda: (espera if a.bios else "NO TCP/IP UNAPI") in m.status(), 15, "sala de novo")

    try:
        for n, maq in enumerate(a.maquinas.split(",")):
            rede.m.append(Msx(n, maq, rede, pasta))
        ate(lambda: all("LOCAL" in m.status() for m in rede.m), 90, "os dois ligam")
        antes.extend(m.sistema() for m in rede.m)
        if len(rede.m) == 1:            # sem adversário: só a falta da UNAPI, partida local e saída
            m, = rede.m
            m.digitar("2"); m.digitar("\\r"); ate(lambda: m.status() == "NO TCP/IP UNAPI FOUND", 10, "aviso de falta da UNAPI")
            m.digitar("1"); m.digitar("e2e4\\r", 1.5); ate(lambda: m.status() == "BLACK TURN", 10, "lance local")
            sair_do_dos()
            print(f"ok    {a.maquinas} sem UNAPI: " + ", ".join(passos))
            return 0
        x, y = rede.m
        servidor = Servidor(rede) if a.internet else None
        foto("1_inicio")
        # Partida local, com a rede parada
        x.digitar("1"); x.digitar("e2e4\\r", 1.5)
        ate(lambda: x.status() == "BLACK TURN" and x.tabuleiro()[36] == "P", 10, "lance local")
        x.digitar("e2e4\\r"); ate(lambda: x.status() == "ILLEGAL MOVE", 5, "lance impossível recusado")
        for _ in range(4):
            x.digitar("\\x08", 0.15)
        x.digitar("\\x1b", 0.8); foto("1_menu"); x.digitar("\\r"); ate(lambda: x.status().startswith("START A NEW"), 5, "jogo novo pede confirmação")
        x.digitar("n"); ate(lambda: x.tabuleiro()[36] == "P", 5, "jogo novo recusado")
        x.digitar("\\x1b", 0.8); x.digitar("\\r"); x.digitar("y"); ate(lambda: x.status() == "WHITE TURN" and x.tabuleiro()[36] == ".", 10, "jogo novo local")
        # Sala: um com o nome padrão, o outro escrito
        x.digitar(sala); x.digitar("\\r"); ate(lambda: espera in x.status(), 15, "procurando"); foto("2_procurando")
        y.digitar(sala); y.digitar("msx\\r")
        ate(lambda: all(m.status().startswith("YOU ARE") for m in rede.m), 20, "partida em rede")
        foto("3_partida")
        def vez():
            return x if "YOUR MOVE" in x.status() else y
        for l in "f2f3", "e7e5":
            m = vez(); o = y if m is x else x
            m.digitar(l + "\\r"); ate(lambda: "YOUR MOVE" in o.status() and x.tabuleiro() == y.tabuleiro(), 15, f"lance {l}")
        # A conexão de um cartucho cai: dá para jogar assim mesmo, e a partida continua
        cartuchos = [m for m in rede.m if not m.dos] if servidor else []
        if cartuchos:
            brancas = vez(); pretas = y if brancas is x else x
            for i, (q, o, l) in enumerate(((brancas, pretas, "a2a3"), (pretas, brancas, "a7a6"))):
                c = cartuchos[i % len(cartuchos)]
                with rede.trava:
                    servidor.cair(c.j)
                ate(lambda: c.status() == "CONNECTION LOST - RETRYING", 15, "queda"); foto(f"3_queda_{i}")
                q.digitar(l + "\\r")
                ate(lambda: "YOUR MOVE" in o.status() and x.tabuleiro() == y.tabuleiro(), 40, "volta, com o lance da queda")
        # Um terceiro na mesma sala: é avisado, e a partida segue
        if not servidor:
            z = Terceiro(rede); rede.extra.append(z)
            ate(lambda: "FULL" in z.status(), 20, "terceiro avisado")
        # Conversa
        m, o = x, y
        m.digitar("\\t", 1.5); m.digitar("oi, tudo bem?\\r", 1.5); foto("4_conversa"); m.digitar("\\x1b", 1.5)
        o.digitar("\\t", 1.5); foto("5_conversa_lida")
        ate(lambda: "OI, TUDO BEM?" in o.tcl(f"texto {simbolos(o.prog)['_chat_log']} 42"), 10, "conversa chegou")
        o.digitar("\\x1b", 1.5)
        # Menu aberto num lado enquanto o outro joga: a rede continua
        m = vez(); o = y if m is x else x
        o.digitar("\\x1b", 0.8); foto("6_menu"); m.digitar("g2g4\\r", 1.5); o.digitar("\\x1b", 0.8)
        ate(lambda: "YOUR MOVE" in o.status() and x.tabuleiro() == y.tabuleiro(), 15, "lance com o menu aberto")
        o.digitar("\\x1b", 0.8); antes_ = o.tabuleiro(); o.digitar("\\r"); ate(lambda: o.status().startswith("FINISH OR RESIGN") and o.tabuleiro() == antes_, 5, "jogo novo negado no meio da partida")
        # Mate do louco
        o.digitar("Qh4\\r"); ate(lambda: x.status() == y.status() == "BLACK WINS", 15, "mate"); foto("7_mate")
        if not servidor:
            ate(lambda: "FULL" in z.status(), 1, "terceiro ainda avisado"); z.vivo = False; rede.extra.clear(); time.sleep(0.1)
        # Revanche na mesma sala e saída
        x.digitar("\\x1b", 0.8); x.digitar("\\r")
        ate(lambda: all(m.status().startswith("YOU ARE") for m in rede.m), 20, "revanche pelo menu"); foto("8_revanche")
        y.digitar("\\x1b", 0.8); y.digitar("\\x1f"); y.digitar("\\x1f"); y.digitar("\\r"); y.digitar("y")
        ate(lambda: all("RESIGNED" in m.status() for m in rede.m), 20, "desistência pelo menu")
        x.digitar(sala); x.digitar("y"); x.digitar("\\r")
        ate(lambda: all(m.status().startswith("YOU ARE") for m in rede.m), 20, "revanche pela tecla")
        x.digitar("1"); x.digitar("y"); ate(lambda: "LEFT" in y.status(), 15, "o par saiu")
        sair_do_dos()
        print(f"ok    {a.maquinas}: " + ", ".join(passos) + (f"; {len(servidor.linhas)} linhas de IRC" if servidor else f"; {rede.n} pacotes"))
        return 0
    except AssertionError as e:
        foto("falha")
        print(f"FALHA {a.maquinas}: {e}; passou: {', '.join(passos)}")
        return 1
    finally:
        for m in rede.m:
            m.p.terminate()
        for m in rede.m:
            m.p.wait(10)
        shutil.rmtree(pasta, ignore_errors=True)
        base.limpar()


if __name__ == "__main__":
    sys.exit(main())
