#!/usr/bin/env python3
"""Partidas entre jogadores simulados, com o código do jogo e o do firmware, numa
rede que perde, repete, atrasa e troca pacotes de ordem.

Uso: python3 simular.py [--sementes 12]
Cada ensaio roda com cartuchos, com cartucho contra MSX-DOS e com MSX-DOS nos dois."""
import argparse
import random
import sys
from multiprocessing import get_context
from concurrent.futures import ProcessPoolExecutor

import base

TODOS = b"\xff" * 4
DOS = 0


class Rede:
    def __init__(self, n, semente, perda=0.0, repete=0.0, atraso=(2, 8)):
        self.s = random.Random(semente)
        # DOS: 0 todos com cartucho, 1 misturados, 2 todos com a UNAPI
        self.j = [base.Jogador(bytes([10, 0, 0, i + 1]), self.s.randrange(1 << 31), DOS == 2 or DOS == 1 and (i + semente) % 2 == 1)
                  for i in range(n)]
        self.perda, self.repete, self.atraso = perda, repete, atraso
        self.ar, self.t, self.cortado, self.surdo = [], 0, False, None
        self.ligado = [True] * n

    def passo(self, ms=5):
        self.t += ms
        for i, j in enumerate(self.j):
            # Um comando gasta tempo do MSX: ele fica adiantado, e os pacotes saem na hora certa
            if not self.ligado[i]:
                j.zero = None
            else:
                if j.zero is None:
                    j.zero = (self.t - ms) * 1000 - j.l.fw_agora()
                if (falta := self.t * 1000 - j.zero - j.l.fw_agora()) > 0:
                    j.passo(falta)
            while True:
                saiu = j.l.fw_saiu_em()
                if (pacote := next(j.saidas(), None)) is None:
                    break
                para, porta, d = pacote
                saiu = (saiu + j.zero) / 1000 if j.zero is not None else self.t
                for _ in range(1 + (self.s.random() < self.repete)):
                    if self.s.random() >= self.perda and not self.cortado:
                        self.ar.append((saiu + self.s.uniform(*self.atraso), i, para, porta, d))
        prontos = sorted(p for p in self.ar if p[0] <= self.t)
        self.ar = [p for p in self.ar if p[0] > self.t]
        for _, i, para, porta, d in prontos:
            for k, j in enumerate(self.j):
                if k != i and k != self.surdo and self.ligado[k] and para[:4] in (TODOS, j.ip) and j.l.fw_porta() == int.from_bytes(para[4:], "little"):
                    j.chegar(self.j[i].ip, porta, d)

    def ate(self, cond, s, oque):
        fim = self.t + s * 1000
        while not cond():
            if self.t >= fim:
                raise AssertionError(f"{oque}: não aconteceu em {s} s; " + " | ".join(
                    f"net {j.net()} fase {j.fase()} '{j.tela()}'" for j in self.j))
            self.passo()

    def espera(self, s):
        for _ in range(int(s * 200)):
            self.passo()


def conferir(c, m):
    if not c:
        raise AssertionError(m)


def jogar(r, a, b, maximo, conversa=True):
    """Lances sorteados até o fim ou o máximo; as posições têm de ser iguais."""
    n, ditos = 0, [[], []]
    while n < maximo and not a.fim():
        r.ate(lambda: a.vez() or b.vez() or a.fim(), 60, "vez de alguém")
        if a.fim():
            break
        q = 0 if a.vez() else 1
        x, y = (a, b) if q == 0 else (b, a)
        conferir(not y.vez(), "os dois na vez")
        conferir(not y.cmd("pchess move e2e4"), "jogou fora da vez")
        if conversa and r.s.random() < 0.15 and len(ditos[0]) + len(ditos[1]) < 16:
            t = f"FALA {n}"
            if x.cmd("pchess say " + t.lower()):
                ditos[q].append(t)
        conferir(x.cmd("pchess move " + r.s.choice(x.lances().split())), "lance recusado: " + x.status())
        fen = x.fen()
        r.ate(lambda: y.fen() == fen, 60, "lance chegar")
        n += 1
    r.ate(lambda: a.fim() == b.fim() and (a.fim() or a.vez() or b.vez()), 60, "fim igual")
    conferir(a.fen() == b.fen(), "posições diferentes")
    r.espera(3)
    for q, y in ((0, b), (1, a)):
        ouvidas = [y.linha(i).split(": ")[1] for i in range(y.conversa())]
        conferir(ouvidas == ditos[q], f"conversa: {ouvidas} != {ditos[q]}")
    return n


def par(r, a, b, s=40):
    r.ate(lambda: a.fase() == 3 and b.fase() == 3 and a.partida() == b.partida(), s, "partida começar")


def partida(semente, perda, repete, atraso, maximo):
    r = Rede(2, semente, perda, repete, atraso)
    a, b = r.j
    a.cmd("pchess join msx"); r.espera(r.s.uniform(0, 3)); b.cmd("pchess join msx")
    par(r, a, b)
    t = r.t
    n = jogar(r, a, b, maximo)
    return f"{n} lances, fim {a.fim()}, partida em {t / 1000:.1f} s"


def casos(semente):
    """Situações especiais, uma atrás da outra."""
    r = Rede(2, semente, 0.05, 0.05, (2, 30)); a, b = r.j
    # Empate, revanche, desistência
    a.cmd("pchess join casa"); b.cmd("pchess join casa"); par(r, a, b)
    x, y = (a, b) if a.vez() else (b, a)
    conferir(x.cmd("pchess draw"), "empate"); r.ate(lambda: "OFFERS DRAW" in y.tela(), 10, "oferta")
    conferir(y.cmd("pchess draw"), "aceite"); r.ate(lambda: a.fim() == b.fim() == 4, 10, "empate combinado")
    velha = a.partida(); y.cmd("pchess join casa"); r.ate(lambda: a.partida() == b.partida() != velha, 20, "revanche"); par(r, a, b)
    a.cmd("pchess resign"); r.ate(lambda: a.fim() == b.fim() > 4, 10, "desistência")
    a.cmd("pchess join casa"); par(r, a, b); r.ate(lambda: a.vez() or b.vez(), 10, "vez")
    # A rede cai por 40 s no meio da partida: continua de onde estava
    r.cortado = True; r.ate(lambda: "NOT RESPONDING" in a.tela() and "NOT RESPONDING" in b.tela(), 12, "aviso de silêncio")
    x, y = (a, b) if a.vez() else (b, a)
    conferir(x.cmd("pchess move " + x.lances().split()[0]), "lance sem rede"); r.espera(30); r.cortado = False
    r.ate(lambda: x.fen() == y.fen() and y.vez(), 20, "lance depois da queda")
    # O WiFi de um cai e volta
    a.l.fw_wifi(0); r.espera(12); conferir("NOT RESPONDING" in a.tela(), "aviso sem WiFi: " + a.tela()); a.l.fw_wifi(1)
    r.ate(lambda: "NOT RESPONDING" not in a.tela() + b.tela(), 20, "WiFi voltar")
    jogar(r, a, b, 6, False)
    # Um sai da sala e volta
    a.cmd("pchess new local"); r.ate(lambda: "LEFT" in b.tela() or "NOT RESPONDING" in b.tela(), 40, "saída"); r.espera(4)
    a.cmd("pchess join casa"); par(r, a, b); jogar(r, a, b, 4, False)
    # Um desliga no meio da partida e liga de novo: outro programa, mesmo IP
    r.ligado[0] = False; r.espera(5); r.j[0] = a = base.Jogador(a.ip, r.s.randrange(1 << 31), DOS == 2); r.ligado[0] = True
    a.cmd("pchess join casa"); par(r, a, b); jogar(r, a, b, 4, False)
    # Um some depois do fim: o outro volta a procurar e acha um terceiro
    b.cmd("pchess resign"); r.ate(lambda: a.fim() and b.fim(), 10, "fim")
    r.ligado[0] = False; r.ate(lambda: b.net() == 1, 40, "voltar a procurar")
    c = base.Jogador(bytes([10, 0, 0, 9]), r.s.randrange(1 << 31), DOS == 2); r.j.append(c); r.ligado.append(True)
    c.cmd("pchess join casa"); par(r, b, c); jogar(r, b, c, 4, False)
    # O primeiro volta: não atrapalha
    r.ligado[0] = True; r.espera(25); conferir(b.fase() == c.fase() == 3, "terceiro atrapalhou"); jogar(r, b, c, 4, False)
    return "empate, revanche, desistência, quedas, saída, religada e terceiro"


def silencio(semente):
    """Fora de partida, a rede cai 60 s: os dois desistem e se acham de novo."""
    r = Rede(2, semente); a, b = r.j
    a.cmd("pchess join x1"); b.cmd("pchess join x1"); par(r, a, b); a.cmd("pchess resign"); r.espera(2)
    r.cortado = True; r.espera(60); conferir(a.net() < 3 and b.net() < 3, "não desistiram"); r.cortado = False
    par(r, a, b); jogar(r, a, b, 4, False)
    a.cmd("pchess resign"); r.espera(2)
    r.surdo = 0; r.ate(lambda: a.net() == 1, 40, "desistir sem ouvir"); r.espera(5); r.surdo = None
    par(r, a, b); jogar(r, a, b, 4, False)
    return "reencontro depois do silêncio, dos dois lados e de um só"


def quatro(semente):
    """Quatro na rede, em duas salas; e três na mesma sala: dois jogam."""
    r = Rede(4, semente, 0.03); a, b, c, d = r.j
    for j, s in zip(r.j, ("um", "dois", "um", "dois")):
        j.cmd("pchess join " + s); r.espera(0.3)
    par(r, a, c); par(r, b, d); jogar(r, a, c, 10); jogar(r, b, d, 10)
    r = Rede(3, semente)
    for j in r.j:
        j.cmd("pchess join tres")
    r.ate(lambda: sum(j.fase() == 3 for j in r.j) == 2, 60, "dois dos três")
    return "duas salas; três na mesma"


def apelidos(semente):
    r = Rede(2, semente); a, b = r.j
    for j in r.j:
        j.cmd("pchess join eu"); j.l.jg_por_nick(b"IGUAL")
    par(r, a, b); conferir(a.nick() != b.nick(), "apelidos iguais"); jogar(r, a, b, 6)
    r = Rede(2, semente); a, b = r.j
    for j in r.j:
        j.cmd("pchess join eu"); j.por_sessao(0x6125)
    par(r, a, b); jogar(r, a, b, 6)
    # O terceiro sorteou a sessão de quem está saindo
    r = Rede(3, semente); a, b, c = r.j
    a.cmd("pchess join eu"); b.cmd("pchess join eu"); par(r, a, b); c.cmd("pchess join eu"); c.por_sessao(a.sessao()); r.espera(3)
    a.cmd("pchess new local"); par(r, b, c, 60); jogar(r, b, c, 4, False)
    return "apelidos iguais; sessões iguais; sessão de quem saiu"


def intruso(semente):
    """Pacotes sem sentido na porta da sala, antes e durante a partida."""
    r = Rede(2, semente); a, b = r.j
    def lixo(n):
        for _ in range(n):
            for j in r.j:
                d = r.s.randbytes(r.s.randrange(1, 250))
                if r.s.random() < .7:
                    d = b"PX\x01" + bytes([r.s.randrange(6)]) + d
                j.chegar(bytes([10, 0, 0, 77]) if r.s.random() < .5 else r.j[1 - r.j.index(j)].ip, j.l.fw_porta(), d[:255])
            r.espera(.05)
    a.cmd("pchess join eu"); lixo(20); b.cmd("pchess join eu"); lixo(20); par(r, a, b, 90)
    lixo(100); jogar(r, a, b, 20, False)
    return "lixo na rede"


def radio(semente):
    """Só na UNAPI: rádio dormindo, porta esquecida aberta, WiFi que chega tarde, módulo mudo."""
    r = Rede(2, semente); a, b = r.j
    for j in r.j:
        j.l.fw_radio(0)
    a.cmd("pchess join eu"); b.cmd("pchess join eu"); par(r, a, b); jogar(r, a, b, 4, False)
    # Reiniciado no meio da sala: o módulo continua com a porta aberta. Outro programa, mesmo módulo
    a.recomecar(r.s.randrange(1 << 31)); conferir(a.l.fw_porta(), "a porta devia ter ficado aberta")
    a.cmd("pchess join eu"); par(r, a, b); jogar(r, a, b, 4, False)
    r.j[0].l.fw_mudo(1); r.espera(10); conferir("NOT RESPONDING" in b.tela(), "silêncio"); r.j[0].l.fw_mudo(0)
    r.ate(lambda: "NOT RESPONDING" not in a.tela() + b.tela(), 20, "módulo voltar"); jogar(r, a, b, 4, False)
    r = Rede(2, semente); a, b = r.j
    a.l.fw_wifi(0); a.cmd("pchess join eu"); b.cmd("pchess join eu"); r.espera(6)
    conferir("WAITING FOR WIFI" in a.tela(), "aviso de WiFi: " + a.tela()); a.l.fw_wifi(1); par(r, a, b); jogar(r, a, b, 4, False)
    return "rádio dormindo, porta esquecida, módulo mudo, WiFi tardio"


def cheia(semente):
    """O terceiro é avisado, a partida segue, e quando um sai ele entra."""
    r = Rede(3, semente, 0.05, 0.05, (2, 30)); a, b, c = r.j
    a.cmd("pchess join eu"); b.cmd("pchess join eu"); par(r, a, b); jogar(r, a, b, 4, False)
    c.cmd("pchess join eu"); r.ate(lambda: "FULL" in c.tela(), 30, "aviso de sala cheia")
    for _ in range(12):
        jogar(r, a, b, 2, False)
        conferir("FULL" in c.tela(), "perdeu o aviso: " + c.tela())
        conferir(a.fase() == b.fase() == 3 and "NOT RESP" not in a.tela() + b.tela(), "atrapalhou a partida")
    a.cmd("pchess new local"); par(r, b, c, 60); jogar(r, b, c, 6, False)
    # Os dois somem sem avisar: a sala deixa de estar cheia
    r = Rede(3, semente); a, b, c = r.j
    a.cmd("pchess join eu"); b.cmd("pchess join eu"); par(r, a, b); c.cmd("pchess join eu")
    r.ate(lambda: "FULL" in c.tela(), 30, "aviso"); r.ligado[0] = r.ligado[1] = False
    r.ate(lambda: "SEARCHING" in c.tela(), 60, "aviso sumir")
    return "avisado; partida seguiu; entrou quando um saiu; aviso some"


def rodar(t):
    global DOS
    DOS, nome, args = t
    try:
        return True, f"{nome}{args} dos={DOS}: {globals()[nome](*args)}"
    except AssertionError as e:
        return False, f"{nome}{args} dos={DOS}: {e}"


if __name__ == "__main__":
    p = argparse.ArgumentParser(); p.add_argument("--sementes", type=int, default=12)
    p.add_argument("--so", help="só este ensaio"); a = p.parse_args(); n = a.sementes
    base.compilar(); base.compilar(True)
    t = [("partida", (s, *v)) for s in range(n) for v in ((0, 0, (2, 8), 400), (.1, .1, (2, 60), 120), (.4, .2, (2, 200), 40))]
    t += [(c, (s,)) for s in range(n) for c in ("casos", "silencio", "quatro", "apelidos", "intruso", "cheia")]
    t = [(d, *x) for d in (0, 1, 2) for x in t] + [(2, "radio", (s,)) for s in range(n)]
    t = [x for x in t if a.so in (None, x[1])]
    with ProcessPoolExecutor(6, get_context("fork")) as ex:
        res = list(ex.map(rodar, t))
    base.limpar()
    for ok, m in res:
        if not ok or n <= 2:
            print("ok   " if ok else "FALHA", m)
    print(f"{sum(o for o, _ in res)} de {len(res)} ensaios ok")
    sys.exit(not all(o for o, _ in res))
