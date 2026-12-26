#!/usr/bin/env python3
"""O adversario.py contra um jogador simulado, por UDP de verdade no próprio PC."""
import random
import signal
import socket
import subprocess
import sys
import time

import base

p = subprocess.Popen([sys.executable, str(base.AQUI.parent / "adversario.py"), "--sala", "ENSAIO", "--pensar", "0.01"],
                     stdout=subprocess.PIPE, text=True)
j = base.Jogador(b"\x7f\0\0\2", 7)
j.cmd("pchess join ensaio")
s, antes, fim, lances, partidas, ditas = None, time.monotonic(), time.monotonic() + 45, 0, 0, 0
while partidas < 3 and time.monotonic() < fim:
    agora = time.monotonic()
    j.passo(max(1, int((agora - antes) * 1e6)))
    antes = agora
    if not s and j.l.fw_porta():
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("127.0.0.2", j.l.fw_porta()))
        s.settimeout(0.002)
    for para, _, d in j.saidas():
        s.sendto(d, ("127.0.0.1", int.from_bytes(para[4:], "little")))
    if s:
        try:
            d, de = s.recvfrom(300)
            j.chegar(b"\x7f\0\0\1", de[1], d)
        except TimeoutError:
            pass
    if j.vez():
        if lances == 4 and not ditas:
            ditas = j.cmd("pchess say ola")
        j.cmd("pchess move " + random.choice(j.lances().split())); lances += 1
        if lances % 40 == 0:
            j.cmd("pchess resign")
    elif j.fim():
        partidas += 1
        j.cmd("pchess join ensaio")
conversa = [j.linha(i) for i in range(j.conversa())]
p.send_signal(signal.SIGINT)
fim_dele = p.communicate(timeout=10)[0].splitlines()
base.limpar()
ok = partidas == 3 and any("AQUI E O PC" in c for c in conversa) and fim_dele[-1] == "Saí da sala."
print("ok   " if ok else "FALHA", f"adversário no PC: {partidas} partidas, {lances} lances, conversa {conversa}, fim '{fim_dele[-1]}'")
if not ok:
    print("\n".join(fim_dele[:25]))
sys.exit(not ok)
