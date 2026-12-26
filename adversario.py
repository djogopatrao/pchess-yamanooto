#!/usr/bin/env python3
"""PChess no PC, em texto, para jogar com o do MSX: sozinho ou com você no teclado.

Usa as regras e a rede do próprio jogo. Sozinho, joga mal de propósito: dá mate se
puder, come a peça mais valiosa ou sorteia um lance; aceita empate.

Uso: python3 adversario.py [--internet] [--eu] [--sala MSX] [--pensar 1.5]
  --internet  a sala da tecla 3, por IRC; sem isso, a da rede local (tecla 2)
  --eu        você joga: e2e4, Nf3, O-O; /fala oi, /empate, /desisto, /revanche, /sair
Precisa do gcc e do código do firmware ao lado. Ctrl+C sai da sala."""
import argparse
import queue
import random
import socket
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "testes"))
import base

SERVIDOR = ("irc.libera.chat", 6667)        # o de fonte/irc.c
VALOR = {"p": 1, "n": 3, "b": 3, "r": 5, "q": 9, "k": 0}


def escolher(j: base.Jogador) -> str:
    pecas = {}
    for y, fila in enumerate(j.fen().split()[0].split("/")):
        x = 0
        for c in fila:
            if c.isdigit():
                x += int(c)
            else:
                pecas["abcdefgh"[x] + str(8 - y)] = c.lower()
                x += 1
    lances = j.lances().split()
    for l in lances:
        if j.da_mate(l.encode()):
            return l
    return max(lances, key=lambda l: (VALOR[pecas.get(l[2:4], "k")] * 2 + (8 if l[4:] == "q" else 0), random.random()))


def tabuleiro(j: base.Jogador, pretas: bool) -> str:
    """Brancas em maiúsculas; quem joga de pretas vê o tabuleiro virado."""
    filas = [f"{8 - y} " + " ".join("".join("." * int(c) if c.isdigit() else c for c in f))
             for y, f in enumerate(j.fen().split()[0].split("/"))] + ["  a b c d e f g h"]
    if pretas:
        filas = [f[0] + " " + f[:1:-1] for f in filas[7::-1]] + ["  h g f e d c b a"]
    return "\n".join("    " + f for f in filas)


class Local:
    """UDP na rede local."""
    tecla = 2

    def __init__(self, sala: str):
        self.sala, self.s, self.porta, self.meu, self.ouviu = sala, None, 0, b"", None

    def passo(self, j: base.Jogador) -> None:
        if (n := j.l.fw_porta()) and n != self.porta:
            if self.s:
                self.s.close()
            self.s, self.porta = socket.socket(socket.AF_INET, socket.SOCK_DGRAM), n
            self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            self.s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            self.s.bind(("0.0.0.0", n))
            self.s.settimeout(0.005)
            print(f"Sala {self.sala}, porta UDP {n}.", flush=True)
        self.enviar(j)
        if not self.s:
            time.sleep(0.005)
            return
        try:
            d, de = self.s.recvfrom(300)
        except TimeoutError:
            return
        if d != self.meu and len(d) <= 255:
            if de[0] != self.ouviu:
                self.ouviu = de[0]
                print("Ouvi", de[0], flush=True)
            j.chegar(socket.inet_aton(de[0]), de[1], d)

    def enviar(self, j: base.Jogador) -> None:
        for para, _, d in j.saidas():
            if self.s:
                if para[:4] == b"\xff" * 4:
                    self.meu = d                # o PC ouve o próprio anúncio
                try:
                    self.s.sendto(d, (socket.inet_ntoa(para[:4]), int.from_bytes(para[4:], "little")))
                except OSError as e:
                    print("envio:", e, flush=True)

    def sair(self, j: base.Jogador) -> None:
        self.meu = b""
        self.enviar(j)


class Internet:
    """A conexão TCP que o jogo abre no módulo WiFi simulado, levada ao servidor de verdade."""
    tecla = 3

    def __init__(self, sala: str):
        self.sala, self.s, self.vez, self.caiu = sala, None, 0, 0.0

    def passo(self, j: base.Jogador) -> None:
        agora, vez = time.monotonic(), j.l.fw_tcp()
        if self.s and vez // 10 != self.vez:
            self.fechar()
        if vez % 10 == 4 and not self.s:
            self.vez = vez // 10
            try:
                self.s = socket.create_connection(SERVIDOR, 10)
                self.s.settimeout(0.005)
            except OSError as e:
                print("conexão:", e, flush=True)
                j.l.fw_tcp_cair()
        if self.s:
            try:
                self.enviar(j)
                if d := self.s.recv(1024):
                    j.l.fw_tcp_chegar(d, len(d))
                else:
                    raise ConnectionError("o servidor fechou")
            except TimeoutError:
                pass
            except OSError as e:
                print("conexão:", e, flush=True)
                self.fechar()
                j.l.fw_tcp_cair()
        else:
            time.sleep(0.005)
        # O MSX espera o jogador entrar de novo; aqui, tenta sozinho
        if j.irc():
            self.caiu = 0.0
        elif not self.caiu:
            self.caiu = agora
        elif agora - self.caiu > 15:
            self.caiu = 0.0
            print("Entrando de novo.", flush=True)
            j.cmd("pchess irc " + self.sala)

    def enviar(self, j: base.Jogador) -> None:
        d = base.C.create_string_buffer(16384)
        if n := j.l.fw_tcp_saiu(d):
            self.s.settimeout(5)
            self.s.sendall(d.raw[:n])
            self.s.settimeout(0.005)

    def fechar(self) -> None:
        if self.s:
            self.s.close()
            self.s = None

    def sair(self, j: base.Jogador) -> None:
        if self.s:
            try:
                self.enviar(j)                  # o QUIT
            except OSError:
                pass
        self.fechar()


def teclado(fila: queue.Queue) -> None:
    for l in sys.stdin:
        fila.put(l.strip())
    fila.put("/sair")


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--internet", action="store_true")
    p.add_argument("--eu", action="store_true")
    p.add_argument("--sala", default="MSX")
    p.add_argument("--pensar", type=float, default=1.5, help="segundos antes de cada lance, sozinho")
    a = p.parse_args()
    sala = a.sala.upper()
    j = base.Jogador(b"\0\0\0\0", random.randrange(1 << 31), a.internet)
    entrar = ("pchess irc " if a.internet else "pchess join ") + sala
    if not j.cmd(entrar):
        raise SystemExit(j.status())
    rede = Internet(sala) if a.internet else Local(sala)
    print(f"No MSX: tecla {rede.tecla}, {sala} e Return.", flush=True)
    fila: queue.Queue = queue.Queue()
    if a.eu:
        threading.Thread(target=teclado, args=(fila,), daemon=True).start()
    antes, status, vez_em, fen, partida, falou, pretas = time.monotonic(), "", None, j.fen(), "", "", False
    try:
        while True:
            agora = time.monotonic()
            j.passo(max(1, int((agora - antes) * 1e6)))
            antes = agora
            rede.passo(j)
            if (t := j.tela()) != status:
                status = t
                if t.startswith("YOU ARE"):
                    pretas = "BLACK" in t[:14]
                print(t, flush=True)
            if j.fase() == 3 and (j.partida() != partida or j.fen() != fen):
                partida, fen = j.partida(), j.fen()
                print(tabuleiro(j, pretas), flush=True)
            if n := j.conversa():
                for i in range(n):
                    print("  " + j.linha(i), flush=True)
                j.limpar_conversa()
                if not a.eu and falou != (partida or "-"):      # uma vez por partida: o outro pode ser outro PC
                    falou = partida or "-"
                    j.cmd("pchess say oi! aqui e o pc")
            if a.eu:
                while not fila.empty():
                    l = fila.get()
                    if l == "/sair":
                        raise KeyboardInterrupt
                    c = {"/empate": "pchess draw", "/desisto": "pchess resign", "/revanche": entrar}.get(l)
                    if l.startswith("/fala "):
                        c = "pchess say " + l[6:106]
                    elif not c and l and l[0] != "/":
                        c = "pchess move " + l[:10]
                    if not c:
                        print("e2e4, /fala TEXTO, /empate, /desisto, /revanche, /sair", flush=True)
                    elif not j.cmd(c):
                        print("  >", j.status(), flush=True)
                continue
            if "OFFERS DRAW" in status and j.fase() == 3 and not j.fim():
                print("Aceito o empate.", flush=True)
                j.cmd("pchess draw")
            if not j.vez():
                vez_em = None
            elif vez_em is None:
                vez_em = agora
            elif agora - vez_em >= a.pensar:
                l = escolher(j)
                print("Jogo", l, flush=True)
                j.cmd("pchess move " + l)
    except KeyboardInterrupt:
        j.cmd("pchess new local")
        rede.sair(j)
        print("\nSaí da sala.")
    finally:
        base.limpar()


if __name__ == "__main__":
    main()
