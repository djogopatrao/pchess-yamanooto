#!/usr/bin/env python3
"""Adversário no PC para o PChess do MSX: entra na sala e joga sozinho.

Usa as regras e a rede do próprio jogo. Joga mal de propósito: dá mate se puder,
come a peça mais valiosa ou sorteia um lance.

Uso: python3 adversario.py [--sala MSX] [--pensar 1.5]
Precisa do gcc. Ctrl+C sai da sala."""
import argparse
import random
import socket
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "testes"))
import base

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


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--sala", default="MSX")
    p.add_argument("--pensar", type=float, default=1.5, help="segundos antes de cada lance")
    a = p.parse_args()
    j = base.Jogador(b"\0\0\0\0", random.randrange(1 << 31))
    if not j.cmd("pchess join " + a.sala):
        raise SystemExit(j.status())
    s, porta, meu, ouviu = None, 0, b"", None
    antes, status, conversa, vez_em = time.monotonic(), "", 0, None
    try:
        while True:
            agora = time.monotonic()
            j.passo(max(1, int((agora - antes) * 1e6)))
            antes = agora
            if (n := j.l.fw_porta()) and n != porta:
                if s:
                    s.close()
                s, porta = socket.socket(socket.AF_INET, socket.SOCK_DGRAM), n
                s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
                s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
                s.bind(("0.0.0.0", porta))
                s.settimeout(0.005)
                print(f"Sala {a.sala.upper()}, porta UDP {porta}. No MSX: tecla 2, o nome da sala e Return.", flush=True)
            for para, _, d in j.saidas():
                if s:
                    if para[:4] == b"\xff" * 4:
                        meu = d                     # o PC ouve o próprio anúncio
                    try:
                        s.sendto(d, (socket.inet_ntoa(para[:4]), int.from_bytes(para[4:], "little")))
                    except OSError as e:
                        print("envio:", e, flush=True)
            if s:
                try:
                    d, de = s.recvfrom(300)
                    if d != meu and len(d) <= 255:
                        if de[0] != ouviu:
                            ouviu = de[0]
                            print("Ouvi", ouviu, flush=True)
                        j.chegar(socket.inet_aton(de[0]), de[1], d)
                except TimeoutError:
                    pass
            else:
                time.sleep(0.005)
            if (t := j.tela()) != status:
                status = t
                print(t, flush=True)
            while conversa < min(j.conversa(), 20):
                print("  " + j.linha(conversa), flush=True)
                conversa += 1
                j.cmd("pchess say oi! aqui e o pc")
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
        for para, _, d in j.saidas():
            if s and para[:4] != b"\xff" * 4:
                s.sendto(d, (socket.inet_ntoa(para[:4]), int.from_bytes(para[4:], "little")))
        print("\nSaí da sala.")
    finally:
        base.limpar()


if __name__ == "__main__":
    main()
