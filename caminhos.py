"""Acha o código do firmware yamanooto-rede e o compilador SDCC."""
import os
import shutil
from pathlib import Path

AQUI = Path(__file__).resolve().parent
YAMA = "2350/software/yamanooto"


def firmware() -> Path | None:
    """A pasta yamanooto do firmware: na variável PICOVERSE ou numa pasta vizinha a esta."""
    pastas = [Path(os.environ["PICOVERSE"])] if "PICOVERSE" in os.environ else sorted(AQUI.parent.iterdir())
    return next((p / YAMA for p in pastas if (p / YAMA / "pico/yamanooto/rede.h").exists()), None)


def exigir_firmware() -> Path:
    f = firmware()
    if not f:
        raise SystemExit("Falta o código do firmware, ao lado desta pasta ou na variável PICOVERSE:\n"
                         "  git clone -b yamanooto-rede https://github.com/djogopatrao/msx-picoverse-public.git")
    return f


def sdcc() -> Path | None:
    """A pasta com sdcc e sdasz80: na variável SDCC ou no PATH."""
    if "SDCC" in os.environ:
        return Path(os.environ["SDCC"])
    p = shutil.which("sdcc")
    return Path(p).resolve().parent if p else None
