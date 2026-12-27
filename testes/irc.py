#!/usr/bin/env python3
"""A sala pela internet (fonte/irc.c), com um servidor IRC de mentira que faz como o Libera.

Uso: python3 irc.py [--sementes 6] [--msxpi PASTA]
--msxpi é uma cópia de github.com/costarc/MSXPi: aí o adversário é também o PChess original,
o de UNAPI (pchess_tcp.c) e o do servidor (msxpi_game_irc.py, que pede o pacote python chess)."""
import argparse
import random
import re
import subprocess
import sys
from concurrent.futures import ProcessPoolExecutor
from ctypes import create_string_buffer
from multiprocessing import get_context
from pathlib import Path

import base

MSXPI = None
AVISOS = b":copper.libera.chat NOTICE * :*** Checking Ident\r\n"


def conferir(c, m):
    if not c:
        raise AssertionError(m)


def dobrar(s):
    return s.lower().translate(str.maketrans("[]\\^", "{}|~"))


class Tcp:
    """O lado do servidor de quem usa o módulo simulado."""
    def tcp(self):
        return self.l.fw_tcp()

    def saiu(self):
        d = create_string_buffer(16384)
        n = self.l.fw_tcp_saiu(d)
        return d.raw[:n]


class Nosso(Tcp, base.Jogador):
    """O PCHESSU.COM."""
    dos = True

    def __init__(self, i, semente):
        super().__init__(bytes([10, 0, 0, i + 1]), semente, self.dos)

    def entrar(self, sala):
        return self.cmd("pchess irc " + sala)


class Rom(Nosso):
    """A ROM: o IRC é do código do firmware, com SSL."""
    dos = False


class OriginalC(Nosso):
    """pchess_tcp.c do MSXPi."""
    original = True

    def entrar(self, sala):
        return self.cmd("pchess join " + sala)


class OriginalPy:
    """A classe Peer do servidor do MSXPi, com uma conexão simples por baixo."""
    def __init__(self, i, semente):
        sys.path.insert(0, str(MSXPI / "software/Server/Python/src"))
        import msxpi_game_irc as m
        self.m, self.t, self.vez_tcp, self.sai, self.vem, self.apelido = m, 0.0, 0, b"", b"", f"pch{i}{semente % 1000}"
        self.p = None
        self.pronto = False
        self.ouvidas = []

    def relogio(self):
        self.m.time.monotonic = lambda: self.t      # um relógio por jogador; só há um original por ensaio

    def entrar(self, sala):
        self.relogio()
        if self.p and self.pronto:
            self.p.announce_room()
            return True
        self.p = self.m.Peer(self.apelido, lambda a, x: self.linha(f"PRIVMSG {a} :{x}"), "#pchess-" + sala)
        self.ligar()
        return True

    def ligar(self):
        self.vez_tcp += 1
        self.pronto, self.vem = False, b""
        self.sai = b""
        self.linha(f"NICK {self.apelido}"); self.linha(f"USER {self.apelido} 0 * :MSXPi PChess")

    def linha(self, x):
        self.sai += x.encode() + b"\r\n"

    def tcp(self):
        return self.vez_tcp

    def saiu(self):
        d, self.sai = self.sai, b""
        return d

    def chegar_tcp(self, d):
        self.relogio()
        self.vem += d
        while b"\n" in self.vem:
            l, self.vem = self.vem.split(b"\n", 1)
            l = l.decode("utf-8", "replace").rstrip("\r")
            if l.startswith("PING "):
                self.linha("PONG " + l[5:]); continue
            p = l.split(" ", 3)
            if p[1] == "001":
                self.linha("JOIN " + self.p.room)
            elif p[1] == "JOIN" and dobrar(p[0][1:].split("!")[0]) == dobrar(self.apelido):
                self.pronto = True
                if self.p.free():
                    self.p.announce_room()
            elif p[1] == "401":
                self.p.no_such_nick(p[3].split(" :")[0])
            elif p[1] == "PRIVMSG":
                de, x = p[0][1:].split("!")[0], p[3][1:]
                if x.startswith("PCH1 "):
                    self.p.receive(de, p[2], x)
                else:
                    self.p.chat_in(de, p[2], x)

    def passo(self, us):
        self.t += us / 1e6
        self.relogio()
        if self.pronto:
            self.p.tick()

    def cmd(self, c):
        self.relogio()
        _, v, *a = c.split(" ", 2)
        try:
            {"move": self.p.move, "say": self.p.say, "draw": self.p.draw, "resign": self.p.resign}[v](*a)
        except ValueError:
            return False
        return True

    def fen(self): return self.p.board.fen()
    def lances(self): return " ".join(m.uci() for m in self.p.board.legal_moves)
    def nick(self): return self.apelido
    def partida(self): return self.p.match or ""
    def fase(self): return {"lobby": 0, "offered": 1, "accepted": 2, "playing": 3, "error": 4}[self.p.phase]
    def tela(self): return self.p.snapshot()["status"]
    def vez(self): return self.fase() == 3 and self.p.board.turn == self.p.side and not self.p.pending and not self.p.over()
    def linhas(self): return [t for _, t in self.p.chat]

    def fim(self):
        if o := self.p.board.outcome(claim_draw=True):
            return 3 if o.winner is None else 1 if o.winner else 2
        return 0 if self.p.result is None else 4 if self.p.result == "draw" else 5 if self.p.result else 6


class Conexao:
    def __init__(self, j, vez):
        self.j, self.vez, self.nick, self.usuario, self.dentro = j, vez, None, False, False
        self.vem, self.vai, self.canais, self.saiu, self.muda = b"", [], set(), None, False


class Internet:
    """O servidor e o caminho até ele, com atraso e linhas partidas em qualquer ponto."""
    def __init__(self, semente, *tipos, atraso=(20, 150)):
        self.s = random.Random(semente)
        self.t, self.atraso, self.con, self.fila = 0, atraso, {}, []
        self.j = [t(i, self.s.randrange(1 << 31)) for i, t in enumerate(tipos)]
        self.ligado = [True] * len(tipos)
        self.perder = lambda de, para, x: False
        self.ocupados, self.erro_join, self.mudo, self.linhas = set(), None, False, []

    def passo(self, ms=10):
        self.t += ms
        for i, j in enumerate(self.j):
            if self.ligado[i]:
                if isinstance(j, base.Jogador):
                    if j.zero is None:
                        j.zero = (self.t - ms) * 1000 - j.l.fw_agora()
                    if (falta := self.t * 1000 - j.zero - j.l.fw_agora()) > 0:
                        j.passo(falta)
                else:
                    j.passo(ms * 1000)
            c, vez = self.con.get(j), j.tcp()
            if c and c.vez // 10 != vez // 10 if isinstance(j, base.Jogador) else c and c.vez != vez:
                # O que saiu antes de fechar chega antes do fim da conexão; se já abriu outra, foi por querer
                self.derrubar(c, "Client Quit" if c.saiu or vez or b"QUIT" in j.saiu() else "Remote host closed the connection"); c = None
            if vez and not c and (not isinstance(j, base.Jogador) or vez % 10 == 4):
                c = self.con[j] = Conexao(j, vez)
                c.fila_t = self.t
                self.mandar(c, AVISOS)
            if c and (d := j.saiu()) and not c.muda:
                c.ida_t = max(getattr(c, "ida_t", 0), self.t + self.s.uniform(*self.atraso))
                self.fila.append((c.ida_t, c, d))
        agora = [f for f in self.fila if f[0] <= self.t]
        self.fila = [f for f in self.fila if f[0] > self.t]
        for _, c, d in agora:
            if self.con.get(c.j) is not c:
                continue
            c.vem += d
            while b"\r\n" in c.vem:
                l, c.vem = c.vem.split(b"\r\n", 1)
                conferir(len(l) <= 510, "linha comprida demais")
                self.linhas.append((c.nick, l.decode()))
                if not self.mudo:
                    self.linha(c, l.decode())
        for c in list(self.con.values()):
            while c.vai and c.vai[0][0] <= self.t:
                d = c.vai.pop(0)[1]
                if not c.muda:
                    if isinstance(c.j, base.Jogador):
                        c.j.l.fw_tcp_chegar(d, len(d))
                    else:
                        c.j.chegar_tcp(d)

    def mandar(self, c, d):
        while d:
            k = self.s.randrange(1, 600)
            c.fila_t = max(c.fila_t, self.t + self.s.uniform(*self.atraso))
            c.vai.append((c.fila_t, d[:k])); d = d[k:]

    def num(self, c, n, x):
        self.mandar(c, f":copper.libera.chat {n} {c.nick or '*'} {x}\r\n".encode())

    def de(self, c):
        return f":{c.nick}!~pchess@203.0.113.7"

    def achar(self, nick):
        return next((c for c in self.con.values() if c.dentro and dobrar(c.nick) == dobrar(nick)), None)

    def vizinhos(self, c):
        return [o for o in self.con.values() if o is not c and o.canais & c.canais]

    def derrubar(self, c, motivo):
        if self.con.get(c.j) is c:
            for o in self.vizinhos(c):
                self.mandar(o, f"{self.de(c)} QUIT :{motivo}\r\n".encode())
            del self.con[c.j]
            c.canais, c.dentro = set(), False

    def cair(self, j, motivo="Ping timeout: 260 seconds"):
        """A conexão cai: o servidor avisa os outros, e o módulo vê fechar."""
        self.derrubar(self.con[j], motivo)
        if isinstance(j, base.Jogador):
            j.l.fw_tcp_cair()

    def linha(self, c, l):
        v, _, r = l.partition(" ")
        if v == "NICK":
            conferir(re.fullmatch(r"[A-Za-z][A-Za-z0-9_-]{0,15}", r), "apelido " + r)
            if self.achar(r) or r in self.ocupados or len(self.ocupados) and self.ocupados == {"*"}:
                self.ocupados.discard("*"); self.num(c, 433, f"{r} :Nickname is already in use."); return
            c.nick = r
        elif v == "USER":
            conferir(re.fullmatch(r"\S+ 0 \* :.+", r), "USER " + r); c.usuario = True
        elif v == "PING":
            self.mandar(c, f":copper.libera.chat PONG copper.libera.chat {r}\r\n".encode())
        elif v == "QUIT":
            c.saiu = "Client Quit"; self.mandar(c, b"ERROR :Closing Link: 203.0.113.7 (Client Quit)\r\n")
        elif v == "JOIN":
            if self.erro_join:
                self.num(c, self.erro_join, f"{r} :Cannot join channel"); return
            c.canais.add(r)
            for o in [c, *self.vizinhos(c)]:
                self.mandar(o, f"{self.de(c)} JOIN {r}\r\n".encode())
            self.num(c, 353, f"@ {r} :" + " ".join(o.nick for o in self.con.values() if r in o.canais)); self.num(c, 366, f"{r} :End of /NAMES list.")
        elif v == "PRIVMSG":
            alvo, _, x = r.partition(" :")
            m = f"{self.de(c)} PRIVMSG {alvo} :{x}\r\n".encode()
            if alvo[0] == "#":
                conferir(alvo in c.canais, "fala fora do canal")
                para = [o for o in self.con.values() if o is not c and alvo in o.canais]
            elif not (o := self.achar(alvo)):
                self.num(c, 401, f"{alvo} :No such nick/channel"); return
            else:
                para = [o]
            for o in para:
                if not self.perder(c, o, x):
                    self.mandar(o, m)
        else:
            conferir(v == "PONG", "comando " + l)
        if c.nick and c.usuario and not c.dentro:
            c.dentro = True
            self.num(c, "001", f":Welcome to the Libera.Chat Internet Relay Chat Network {c.nick}")
            self.num(c, "005", "CHANTYPES=# EXCEPTS INVEX CHANMODES=eIbq,k,flj,CFLMPQRSTcgimnprstuz :are supported by this server")
            for i in range(60):
                self.num(c, 372, ":- " + "Welcome to Libera Chat, the IRC network for free software. " * (i % 2 + 1))
            self.num(c, 376, ":End of /MOTD command.")
            self.mandar(c, f":{c.nick} MODE {c.nick} :+iw\r\n".encode())

    def ate(self, cond, s, oque):
        fim = self.t + s * 1000
        while not cond():
            if self.t >= fim:
                raise AssertionError(f"{oque}: não aconteceu em {s} s; " + " | ".join(f"{j.nick()} fase {j.fase()} '{j.tela()}'" for j in self.j)
                                     + f"; {self.linhas[-6:]}")
            self.passo()

    def espera(self, s):
        for _ in range(int(s * 100)):
            self.passo()


def falas(j):
    return [x.split(": ", 1)[1] for x in (j.linhas() if isinstance(j, OriginalPy) else [j.linha(i) for i in range(j.conversa())])]


def par(r, a, b, s=40):
    r.ate(lambda: a.fase() == 3 and b.fase() == 3 and a.partida() == b.partida(), s, "partida começar")


def jogar(r, a, b, maximo, conversa=True):
    n, ditos, antes = 0, [[], []], [len(falas(b)), len(falas(a))]
    while n < maximo and not a.fim():
        r.ate(lambda: a.vez() or b.vez() or a.fim(), 90, "vez de alguém")
        if a.fim():
            break
        q = 0 if a.vez() else 1
        x, y = (a, b) if q == 0 else (b, a)
        conferir(not y.vez(), "os dois na vez")
        if conversa and r.s.random() < 0.1 and len(ditos[0]) + len(ditos[1]) < 12:
            t = f"FALA {n}"
            if x.cmd("pchess say " + t.lower()):
                ditos[q].append(t)
        conferir(x.cmd("pchess move " + r.s.choice(x.lances().split())), "lance recusado: " + x.tela())
        fen = x.fen()
        r.ate(lambda: y.fen() == fen, 200, "lance chegar")
        n += 1
    r.ate(lambda: a.fim() == b.fim() and (a.fim() or a.vez() or b.vez()), 90, "fim igual")
    conferir(a.fen() == b.fen(), "posições diferentes")
    r.espera(1)
    for q, y in ((0, b), (1, a)):
        conferir(falas(y)[antes[q]:] == ditos[q], f"conversa: {falas(y)} != {ditos[q]}")
    return n


def duelo(semente, ta, tb, maximo):
    """Do começo ao fim, com revanche; quem entra primeiro muda com a semente."""
    r = Internet(semente, ta, tb); a, b = r.j
    p, s = (a, b) if semente % 2 else (b, a)
    p.entrar("msx"); r.espera(r.s.uniform(0, 4)); s.entrar("msx"); par(r, a, b)
    brancas = a if a.vez() else b
    conferir(dobrar(brancas.nick()) == min(dobrar(a.nick()), dobrar(b.nick())), "brancas para o apelido errado")
    n = jogar(r, a, b, maximo)
    if not a.fim():
        x, y = (a, b) if a.vez() else (b, a)
        conferir(x.cmd("pchess draw"), "empate"); 
        r.ate(lambda: "OFFERS DRAW" in y.tela() or "CHECK" in y.tela() and type(y) not in (Nosso, Rom), 10, "oferta"); r.espera(1); y.cmd("pchess draw")
        r.ate(lambda: a.fim() == b.fim() == 4, 10, "empate combinado")
    velha = a.partida(); s.entrar("msx"); r.ate(lambda: a.partida() == b.partida() != velha, 20, "revanche"); par(r, a, b)
    jogar(r, a, b, 6)
    if not a.fim():
        b.cmd("pchess resign"); r.ate(lambda: a.fim() == b.fim() > 4, 10, "desistência")
    for quem, x in r.linhas:
        conferir(not x.startswith("PRIVMSG #") or x.split(" :")[1] in ("PCH1 ROOM HELLO", "PCH1 ROOM HERE"), "foi ao canal: " + x)
    return f"{n} lances e revanche"


def junto(semente, ta, tb):
    """Os dois entram no mesmo instante."""
    r = Internet(semente, ta, tb); a, b = r.j
    a.entrar("X1"); b.entrar("x1"); par(r, a, b, 25); jogar(r, a, b, 4)
    return "entrada simultânea"


def terceiro(semente, ta, tb, tc):
    """O terceiro é avisado, não atrapalha, e entra quando um sai."""
    r = Internet(semente, ta, tb, tc); a, b, c = r.j
    a.entrar("eu"); b.entrar("eu"); par(r, a, b); jogar(r, a, b, 4)
    c.entrar("eu"); r.ate(lambda: ("FULL" if tc in (Nosso, Rom) else "BUSY") in c.tela(), 20, "aviso de sala cheia")
    c.cmd("pchess say oi, posso jogar"); r.ate(lambda: all(any("POSSO" in f for f in falas(j)) for j in (a, b)), 10, "conversa do canal")
    jogar(r, a, b, 6)
    a.cmd("pchess new local"); r.ate(lambda: "LEFT" in b.tela() or b.fase() == 3 and b.partida() == c.partida(), 20, "saída")
    par(r, b, c); jogar(r, b, c, 6)
    r.espera(1); conferir(not a.l.fw_tcp(), "conexão ficou aberta")
    return "avisado, conversou e entrou"


def tres(semente, *tipos):
    r = Internet(semente, *tipos)
    for j in r.j:
        j.entrar("tres"); r.espera(r.s.uniform(0, .2))
    r.ate(lambda: sum(j.fase() == 3 for j in r.j) == 2, 60, "dois dos três")
    r.espera(5); conferir(sum(j.fase() == 3 for j in r.j) == 2, "terceiro atrapalhou")
    return "três ao mesmo tempo"


def perdidas(semente, ta, tb):
    """O servidor engole lances e ACKs: a repetição resolve."""
    r = Internet(semente, ta, tb); a, b = r.j; a.entrar("eu"); b.entrar("eu"); par(r, a, b)
    r.perder = lambda c, o, x: x[:9] in ("PCH1 MOVE", "PCH1 ACK ") and r.s.random() < .3
    jogar(r, a, b, 25, False); r.perder = lambda c, o, x: False
    r.espera(20)
    # Convite sem resposta: tenta outra vez
    r = Internet(semente, ta, tb); a, b = r.j
    n = [0]
    def um(c, o, x):
        n[0] += "ACCEPT" in x
        return "ACCEPT" in x and n[0] == 1
    r.perder = um; a.entrar("eu"); b.entrar("eu"); par(r, a, b, 90); jogar(r, a, b, 4)
    return "lances, ACKs e ACCEPT perdidos"


def quedas(semente):
    r = Internet(semente, Nosso, Nosso); a, b = r.j; a.entrar("eu"); b.entrar("eu"); par(r, a, b); jogar(r, a, b, 4)
    # A conexão de um cai: ele vê, e o outro espera por ele; ele entra de novo e recomeçam
    r.cair(a); r.ate(lambda: a.tela() == "CONNECTION LOST", 15, "queda"); r.ate(lambda: "NOT RESPONDING" in b.tela(), 15, "aviso no outro")
    conferir(not a.cmd("pchess move e2e4") and not a.cmd("pchess say oi"), "jogou sem conexão")
    a.entrar("eu"); r.espera(6); b.entrar("eu"); r.espera(1)
    if b.fase() == 3 and a.fase() != 3:         # b ainda espera o que caiu: sai e entra
        b.cmd("pchess new local"); b.entrar("eu")
    par(r, a, b); jogar(r, a, b, 4)
    # Desligado sem avisar: o lance não é confirmado; depois o servidor nota
    x, y = (a, b) if a.vez() else (b, a)
    r.con[y].muda = True; r.ligado[r.j.index(y)] = False
    x.cmd("pchess move " + x.lances().split()[0]); r.ate(lambda: "NOT RESPONDING" in x.tela(), 40, "silêncio"); r.cair(y); r.espera(30)
    conferir("NOT RESPONDING" in x.tela(), "aviso some: " + x.tela())
    # O servidor para de responder: PING, e depois a queda
    r.con[x].muda = True; r.ate(lambda: x.tela() == "CONNECTION LOST", 170, "silêncio do servidor"); conferir(not x.l.fw_tcp(), "não fechou")
    # Calado, mas vivo: o PING mantém
    r = Internet(semente, Nosso, Nosso); a, b = r.j; a.entrar("eu"); r.espera(200); b.entrar("eu"); par(r, a, b); r.espera(400); jogar(r, a, b, 4)
    return "queda, sumiço, servidor mudo e espera longa"


def quedas_rom(semente, tb):
    """O Pico volta sozinho, com o mesmo apelido, e a partida continua."""
    r = Internet(semente, Rom, tb); a, b = r.j; a.entrar("eu"); r.espera(r.s.uniform(0, 20)); b.entrar("eu"); par(r, a, b); jogar(r, a, b, 5)
    fora, volta_ = (lambda j: j.tela() == "CONNECTION LOST - RETRYING"), (lambda j: j.irc() == 3)
    partida, nick = a.partida(), a.nick()
    def mesma(oque):
        conferir(a.partida() == b.partida() == partida and a.nick() == nick, "não é a mesma partida: " + oque)
    # Cai na vez dele ou na do outro; quem está na vez joga antes de voltar
    for _ in range(3):
        r.cair(a); r.ate(lambda: fora(a), 15, "queda"); r.ate(lambda: "NOT RESPONDING" in b.tela(), 15, "aviso no outro")
        x, y = (a, b) if a.vez() else (b, a)
        conferir(x.cmd("pchess move " + x.lances().split()[0]), "lance sem conexão: " + x.status()); fen = x.fen()
        conferir(not a.cmd("pchess say oi") and not a.cmd("pchess resign"), "falou sem conexão")
        r.ate(lambda: volta_(a), 60, "voltar"); r.ate(lambda: y.fen() == fen and y.vez() and "NOT RESP" not in a.tela() + b.tela(), 40, "lance da queda")
        mesma("queda"); jogar(r, a, b, 3)
    # O servidor segura o apelido antigo por um tempo
    r.ocupados = {nick}; r.cair(a); r.ate(lambda: fora(a), 15, "queda"); r.espera(35); conferir(not volta_(a), "entrou com outro apelido"); r.ocupados = set()
    r.ate(lambda: volta_(a), 60, "voltar com o apelido"); r.ate(lambda: a.vez() or b.vez(), 40, "vez"); mesma("apelido preso"); jogar(r, a, b, 3)
    if tb is Rom:
        r.cair(a); r.cair(b); r.ate(lambda: fora(a) and fora(b), 15, "queda dos dois"); r.ate(lambda: volta_(a) and volta_(b), 60, "voltarem"); r.espera(3)
        r.ate(lambda: "NOT RESP" not in a.tela() + b.tela(), 40, "os dois se ouvirem"); mesma("os dois"); jogar(r, a, b, 3)
    # Sem WiFi por 40 s, e um servidor que se cala sem fechar
    r.cair(a); a.l.fw_wifi(0); r.espera(40); conferir(fora(a), "sem WiFi: " + a.tela()); a.l.fw_wifi(1)
    r.ate(lambda: volta_(a), 90, "WiFi voltar"); r.ate(lambda: "NOT RESP" not in a.tela() + b.tela(), 40, "ouvirem"); jogar(r, a, b, 3)
    r.con[a].muda = True; r.ate(lambda: fora(a), 200, "servidor calado"); r.ate(lambda: volta_(a), 60, "voltar"); r.ate(lambda: a.vez() or b.vez(), 40, "vez"); jogar(r, a, b, 3); mesma("calado")
    # O outro desiste, ou aceita o empate, enquanto este está fora
    if semente % 2 or a.fim():
        if not a.fim():
            r.cair(a); r.ate(lambda: fora(a), 15, "queda"); b.cmd("pchess resign"); r.ate(lambda: a.fim() == b.fim() > 0, 60, "desistência durante a queda")
    else:
        if not a.vez():
            b.cmd("pchess move " + b.lances().split()[0]); r.ate(lambda: a.vez() or a.fim(), 20, "vez")
        if not a.fim():
            conferir(a.cmd("pchess draw"), "empate"); r.ate(lambda: "OFFERS DRAW" in b.tela(), 10, "oferta"); r.cair(a); b.cmd("pchess draw")
            r.ate(lambda: a.fim() == b.fim() == 4, 60, "empate durante a queda")
    fim = a.tela(); r.espera(5)
    # Queda depois do fim: o resultado fica, e a revanche só quando alguém pedir
    r.cair(a); r.ate(lambda: a.irc() != 3, 15, "queda"); conferir(a.tela() == fim, "resultado sumiu: " + a.tela()); r.ate(lambda: volta_(a), 60, "voltar"); r.espera(10)
    conferir(a.partida() == b.partida() == partida and a.tela() == fim, "recomeçou sozinho: " + a.tela())
    a.entrar("eu"); r.ate(lambda: a.partida() == b.partida() != partida, 20, "revanche"); par(r, a, b); jogar(r, a, b, 4)
    # O outro vai embora durante a queda: o servidor diz que ele não existe
    if not a.fim():
        r.cair(a); r.ate(lambda: fora(a), 15, "queda"); b.cmd("pchess new local"); r.ate(lambda: volta_(a), 60, "voltar"); r.ate(lambda: a.tela() == "OPPONENT NOT RESPONDING", 10, "par foi embora")
    # Queda sozinho na sala, e no meio do convite
    r = Internet(semente, Rom, tb); a, b = r.j; a.entrar("eu"); r.ate(lambda: a.tela() == "ROOM EU - WAITING", 20, "espera"); r.cair(a)
    r.ate(lambda: a.tela() == "CONNECTION LOST - RETRYING", 15, "queda na espera"); r.ate(lambda: a.tela() == "ROOM EU - WAITING", 60, "voltar à espera")
    b.entrar("eu"); r.ate(lambda: a.fase() in (1, 2) or a.fase() == 3, 30, "convite"); r.cair(a); par(r, a, b, 120); jogar(r, a, b, 4)
    return "partida seguiu depois das quedas"


def erros_rom(semente):
    r = Internet(semente, Rom, Rom); a, b = r.j
    def nova(j):            # a mesma sala não recomeça se já está pronta
        j.cmd("pchess new local"); j.entrar("eu")
    a.l.fw_tcp_modo(0, 1); a.entrar("eu"); r.ate(lambda: a.tela() == "NO CONNECTION TO IRC SERVER - RETRYING", 8, "sem DNS")
    a.l.fw_tcp_modo(1, 0); r.espera(20); conferir(a.tela().startswith("NO CONN"), "recusada: " + a.tela())
    a.l.fw_tcp_modo(19, 0); nova(a); r.ate(lambda: a.tela() == "SSL ERROR - RETRYING", 10, "erro de SSL")
    a.l.fw_tcp_modo(0, 0); r.ate(lambda: a.tela() == "ROOM EU - WAITING", 60, "entrar depois dos erros")
    conferir(a.l.fw_tcp_opcoes() == 669712, f"SSL com certificado conferido: {a.l.fw_tcp_opcoes()}")
    a.l.fw_tcp_modo(11, 0); nova(a); r.ate(lambda: a.tela() == "BAD SERVER CERTIFICATE", 10, "certificado"); r.espera(70); conferir(a.tela() == "BAD SERVER CERTIFICATE" and not a.l.fw_tcp(), "insistiu")
    a.l.fw_tcp_modo(0, 0); r.mudo = True; nova(a); r.ate(lambda: a.tela() == "IRC SERVER NOT ANSWERING - RETRYING", 80, "servidor mudo"); r.mudo = False
    r.erro_join = 477; nova(a); r.ate(lambda: "ACCOUNT" in a.tela(), 20, "477")
    r.erro_join = 473; nova(a); r.ate(lambda: a.tela() == "IRC ERROR 473", 20, "473"); r.erro_join = None
    r.ocupados = {"*"}; nova(a); r.ate(lambda: a.irc() == 3, 20, "apelido em uso"); conferir(r.achar(a.nick()), "apelido errado: " + a.nick())
    a.l.fw_wifi(0); r.cair(a); a.cmd("pchess new local"); r.espera(4); a.entrar("eu"); r.ate(lambda: a.tela() == "WAITING FOR WIFI", 10, "sem WiFi"); a.l.fw_wifi(1); r.ate(lambda: a.irc() == 3, 60, "WiFi voltar")
    # Reiniciado na sala: o Pico continuava nela, com o apelido antigo
    b.entrar("eu"); par(r, a, b); a.recomecar(5); r.ate(lambda: b.fase() != 3, 10, "saída ao reiniciar"); r.espera(1); conferir(not a.l.fw_tcp(), "não saiu ao reiniciar")
    a.entrar("eu"); par(r, a, b); jogar(r, a, b, 4)
    # Da internet para a rede local e de volta
    a.cmd("pchess join eu"); r.espera(3); conferir(not a.l.fw_tcp() and a.l.fw_porta(), "não trocou de rede"); conferir("SEARCHING" in a.tela(), "rede local: " + a.tela())
    a.entrar("eu"); r.espera(1); conferir(not a.l.fw_porta(), "porta ficou aberta"); par(r, a, b); jogar(r, a, b, 4)
    a.entrar("nome-ruim"); conferir("LETTERS" in a.status(), "nome aceito: " + a.status())
    return "DNS, recusa, SSL, certificado, silêncio, 477, 473, apelido, WiFi, reinício e troca de rede"


def volta(semente, ta):
    """O servidor do MSXPi perde a conexão e volta com o mesmo apelido: a partida segue."""
    r = Internet(semente, ta, OriginalPy); a, b = r.j; a.entrar("eu"); b.entrar("eu"); par(r, a, b); jogar(r, a, b, 6)
    r.cair(b); b.pronto = False; b.vez_tcp = 0
    r.ate(lambda: "NOT RESPONDING" in a.tela(), 15, "aviso")
    lance = a.vez() and a.cmd("pchess move " + a.lances().split()[0])
    r.espera(60 if lance else 5); b.vez_tcp = 1 if lance else 2; b.ligar()
    r.ate(lambda: a.fen() == b.fen() and "NOT RESPONDING" not in a.tela() and (a.vez() or b.vez()), 40, "voltar"); jogar(r, a, b, 6)
    return "voltou depois da queda" + ", com lance pendente" * bool(lance)


def erros(semente):
    r = Internet(semente, Nosso, Nosso); a, b = r.j
    a.l.fw_tcp_modo(0, 1); a.entrar("eu"); r.ate(lambda: a.tela() == "NO CONNECTION TO IRC SERVER", 5, "sem DNS")
    a.l.fw_tcp_modo(1, 0); a.entrar("eu"); r.ate(lambda: a.tela() == "NO CONNECTION TO IRC SERVER", 5, "recusada")
    a.l.fw_tcp_modo(0, 0); r.mudo = True; a.entrar("eu"); r.ate(lambda: a.tela() == "IRC SERVER NOT ANSWERING", 70, "servidor mudo")
    r.mudo = False; conferir(not a.l.fw_tcp(), "não fechou")
    r.erro_join = 477; a.entrar("eu"); r.ate(lambda: "ACCOUNT" in a.tela(), 20, "477")
    r.erro_join = 473; a.entrar("eu"); r.ate(lambda: a.tela() == "IRC ERROR 473", 20, "473"); r.erro_join = None
    r.ocupados = {"*"}; a.entrar("eu"); r.ate(lambda: a.irc() == 3, 20, "apelido em uso")
    conferir(sum(l.startswith("NICK") for _, l in r.linhas[-8:]) >= 2, "não trocou o apelido")
    conferir(a.tela() == "ROOM EU - WAITING", "espera: " + a.tela())
    # Reiniciado com a conexão aberta: o módulo só tem um lugar no ensaio
    a.recomecar(5); conferir(a.l.fw_tcp(), "devia ter ficado aberta"); a.entrar("eu"); b.entrar("eu"); par(r, a, b); jogar(r, a, b, 4)
    # Da internet para a rede local e de volta
    a.cmd("pchess join eu"); conferir(not a.l.fw_tcp() and a.l.fw_porta(), "não trocou de rede"); r.espera(2)
    conferir("SEARCHING" in a.tela(), "rede local: " + a.tela())
    a.entrar("eu"); conferir(not a.l.fw_porta(), "porta ficou aberta"); par(r, a, b); jogar(r, a, b, 4)
    a.entrar("nome-ruim"); conferir("LETTERS" in a.status(), "nome aceito: " + a.status())
    return "DNS, recusa, silêncio, 477, 473, apelido em uso, reinício e troca de rede"


def lixo(semente, ta, tb):
    """Linhas sem sentido e gente de fora, sem atrapalhar a partida."""
    r = Internet(semente, ta, tb); a, b = r.j; a.entrar("eu"); r.espera(5)
    def sujar(n):
        for _ in range(n):
            c = r.con[r.s.choice(r.j)]
            de, eu, m = r.s.choice([":Zed!z@z", ":" + "N" * 30 + "!z@z", ":irc.x", ":"]), c.nick, r.con[r.s.choice(r.j)].j.partida() or "0" * 16
            fora = r.s.choice([f"MOVE {m} 1 e2e4 {m} {m}", f"RESIGN {m}", f"DRAW {m}", f"ACK {m} 1 {m}", "ROOM BUSY" if a.fase() == 3 == b.fase() else "X", "OFFER xyz", "", "ROOM HERE" if a.fase() == 3 == b.fase() else "Y"])
            r.mandar(c, r.s.choice([
                f"{de} PRIVMSG {eu} :PCH1 {fora}\r\n".encode(), f"{de} PRIVMSG {eu} :\x01VERSION\x01\r\n".encode(),
                f"{de} PRIVMSG {eu} :particular de estranho\r\n".encode(), f"{de} PRIVMSG\r\n".encode(), f"{de}\r\n".encode(), b"\r\n", b":\r\n", b"PING\r\n",
                b":x 4\r\n", b":x 401\r\n", b":x 43\r\n", f"{de} QUIT\r\n".encode(), f"{de} JOIN #pchess-eu\r\n".encode(), f"{de} NOTICE {eu} :oi\r\n".encode(),
                b":" + bytes(r.s.choice(range(33, 256)) for _ in range(r.s.randrange(1, 1500))) + b"\r\n", b"PING :" + b"x" * 400 + b"\r\n"]))
            r.espera(.05)
    b.entrar("eu"); par(r, a, b); sujar(150); conferir(a.fase() == b.fase() == 3, f"partida acabou: {a.tela()} / {b.tela()}"); jogar(r, a, b, 20)
    conferir(not any("ESTRANHO" in f for f in falas(a) + falas(b)), "conversa de estranho")
    return "lixo"


def rodar(t):
    global MSXPI
    nome, args, MSXPI = t
    try:
        return True, f"{nome} {args}: {globals()[nome](*args)}"
    except AssertionError as e:
        return False, f"{nome} {args}: {e}"


def compilar_msxpi():
    """O pchess_tcp.c do MSXPi, sem a parte que fala com a UNAPI de verdade."""
    f = MSXPI / "software/Client/src"
    s = (f / "pchess_tcp.c").read_text()
    s = s[s.index("#define TCPIP_DNS_Q"):]
    i, k = s.index("uint8_t rnd_r;"), s.index("static uint8_t rnd(void)")
    d = base._dir / "msxpi"
    d.mkdir()
    s = (s[:i] + s[k:]).replace("(*(volatile uint16_t *)0xFC9E)", "jiffy()")
    s = s[:s.index("static void himem_guard")] + "static void himem_guard(void) {}\n" + s[s.index("/* Called when LINK changes"):]
    (d / "pchess_tcp_pc.c").write_text(s)
    for n in "pchess_rules.c", "pchess_sha.c":
        (d / n).write_bytes((f / n).read_bytes())
    so = base._dir / "original.so"
    subprocess.run(["gcc", "-O2", "-w", "-shared", "-fPIC", "-fvisibility=hidden", "-Wl,-Bsymbolic", f"-I{d}", f"-I{base.JOGO}", f"-I{base.FW}",
                    str(base.AQUI / "firmware.c"), str(base.AQUI / "msxpi.c"), "-o", str(so)], check=True)
    return so


def main():
    global MSXPI
    p = argparse.ArgumentParser(); p.add_argument("--sementes", type=int, default=6); p.add_argument("--msxpi", type=Path)
    p.add_argument("--so", help="só este ensaio"); a = p.parse_args(); n = a.sementes
    MSXPI = a.msxpi and a.msxpi.resolve()
    base.compilar(True); base.compilar(False)
    pares = (Nosso, Nosso), (Rom, Rom), (Rom, Nosso)
    t = [("duelo", (s, *q, 300 if s < 2 else 60)) for s in range(n) for q in pares]
    t += [(c, (s, *q)) for s in range(n) for q in pares for c in ("junto", "perdidas", "lixo")]
    t += [(c, (s, *q, x)) for s in range(n) for q, x in zip(pares, (Nosso, Rom, Rom)) for c in ("tres", "terceiro")]
    t += [(c, (s,)) for s in range(n) for c in ("quedas", "erros", "erros_rom")] + [("quedas_rom", (s, x)) for s in range(n) for x in (Rom, Nosso)]
    if MSXPI:
        compilar_msxpi()
        t += [("duelo", (s, x, o, 300 if s < 2 else 60)) for s in range(n) for x in (Nosso, Rom) for o in (OriginalC, OriginalPy)]
        t += [("terceiro", (s, x, x, o)) for s in range(n) for x in (Nosso, Rom) for o in (OriginalC, OriginalPy)] + [("volta", (s, x)) for s in range(n) for x in (Nosso, Rom)]
    t = [(*x, MSXPI) for x in t if a.so in (None, x[0])]
    with ProcessPoolExecutor(6, get_context("fork")) as ex:
        res = list(ex.map(rodar, t))
    base.limpar()
    for ok, m in res:
        if not ok or n <= 2:
            print("ok   " if ok else "FALHA", m)
    print(f"{sum(o for o, _ in res)} de {len(res)} ensaios ok" + ("" if MSXPI else " (sem o PChess original: --msxpi)"))
    sys.exit(not all(o for o, _ in res))


if __name__ == "__main__":
    main()
