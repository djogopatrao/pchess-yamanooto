"""Acha o código do firmware yamanooto-rede e o compilador SDCC."""
import os
import shutil
from pathlib import Path

AQUI = Path(__file__).resolve().parent
SOFTWARE = "2350/software"
PASTAS = ("yamanooto-rede/pico", "yamanooto/pico/yamanooto")     # a segunda, até 27/12/2026


def firmware() -> Path | None:
    """A pasta do código do firmware: na variável PICOVERSE ou numa pasta vizinha a esta."""
    pastas = [Path(os.environ["PICOVERSE"])] if "PICOVERSE" in os.environ else sorted(AQUI.parent.iterdir())
    return next((p / SOFTWARE / f for f in PASTAS for p in pastas if (p / SOFTWARE / f / "rede.h").exists()), None)


def bios(fw: Path) -> Path:
    """A BIOS do FM-PAC, no mesmo repositório do firmware."""
    return next(p for p in fw.parents if p.name == "software") / "yamanooto/fmpac/FMPCCMFC.BIN"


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
