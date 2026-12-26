"""Compila o jogo e o firmware para o PC e carrega cada jogador separado."""
import ctypes as C
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import caminhos  # noqa: E402

AQUI = Path(__file__).resolve().parent
JOGO = AQUI.parent / "fonte"
FW = caminhos.exigir_firmware() / "pico/yamanooto"
_dir = Path(tempfile.mkdtemp(prefix="pchess_"))
_n = 0


def compilar(dos: bool = False) -> Path:
    """dos: o programa de MSX-DOS, que usa a UNAPI em vez das portas do cartucho."""
    so = _dir / f"jogador{int(dos)}.so"
    if not so.exists():
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-fvisibility=hidden", "-Wl,-Bsymbolic",
                        "-fsanitize-undefined-trap-on-error", "-fsanitize=bounds", "-Wall", "-Wno-unused-function", "-Wno-stringop-truncation",
                        *(["-DMSXDOS"] if dos else []), f"-I{JOGO}", f"-I{FW}", str(AQUI / "firmware.c"), str(AQUI / "jogador.c"), "-o", str(so)], check=True)
    return so


def limpar() -> None:
    shutil.rmtree(_dir, ignore_errors=True)


class Jogador:
    original = False    # irc.py: o PChess do MSXPi
    zero = None         # simular.py: quando o relógio deste começou
    def __init__(self, ip: bytes, semente: int, dos: bool = False):
        global _n
        _n += 1
        copia = _dir / f"jogador{os.getpid()}_{_n}.so"            # um arquivo por jogador: variáveis separadas
        shutil.copy(_dir / "original.so" if self.original else compilar(dos), copia)
        self.l = C.CDLL(str(copia))
        copia.unlink()
        for f in ("fen", "lances", "nick", "partida", "linha"):
            getattr(self.l, "jg_" + f).restype = C.c_char_p
        self.l.jg_resposta.restype = C.POINTER(C.c_uint8)
        self.ip = ip
        self.l.fw_ip(ip[3])
        self.l.jg_iniciar(semente)

    def __getattr__(self, nome):
        def chamar(*a):
            r = getattr(self.l, "jg_" + nome)(*a)
            return r.decode() if isinstance(r, bytes) else r
        return chamar

    def cmd(self, texto: str) -> bool:
        return bool(self.l.jg_comando(texto.encode()))

    def tela(self) -> str:
        self.cmd("pchess poll")
        return self.status()

    def status(self) -> str:
        return bytes(self.l.jg_resposta()[72:119]).split(b"\0")[0].decode()

    def saidas(self):
        para, porta, d = C.create_string_buffer(6), C.c_uint16(), C.create_string_buffer(256)
        while n := self.l.fw_saiu(para, C.byref(porta), d):
            yield para.raw, porta.value, d.raw[:n]

    def chegar(self, ip: bytes, porta: int, d: bytes) -> None:
        self.l.fw_chegar(ip + porta.to_bytes(2, "little"), d, len(d))
