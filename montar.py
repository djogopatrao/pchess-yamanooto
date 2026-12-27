#!/usr/bin/env python3
"""Compila o PChess: ROM de 32 KB, com o UF2 do firmware yamanooto-rede, e programa de MSX-DOS.

Uso: python3 montar.py [--sdcc PASTA] [--firmware yamanooto.bin]
Gera out/pchess.rom, out/yamanooto-pchess.uf2 e out/PCHESSU.COM. Exige o SDCC 4.6.
"""
import argparse
import struct
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import caminhos

AQUI = Path(__file__).resolve().parent
ROM = 0x8000


def compilar(sdcc: Path, out: Path, nome: str, inicio: str, base: int, limite: int, dados: int, *opcoes: str) -> bytes:
    """Compila e devolve o código, de base até o último byte usado."""
    def rodar(*cmd: object) -> None:
        r = subprocess.run([str(c) for c in cmd], cwd=out, capture_output=True, text=True)
        msg = (r.stdout + r.stderr).strip()
        if msg:
            print(msg)
        if r.returncode or "Undefined" in msg:
            raise SystemExit("falha ao compilar")

    f = AQUI / "fonte"
    # Um SDCC desempacotado numa pasta qualquer não acha sozinho as bibliotecas dele
    raiz = sdcc.parent
    solto = (raiz / "lib/z80").is_dir()
    inc, lib = (["-I", raiz / "include"], ["-L", raiz / "lib/z80"]) if solto else ([], [])
    rodar(sdcc / "sdasz80", f"-I{f}", "-o", f"{inicio}.rel", f / f"{inicio}.s")
    rodar(sdcc / "sdcc", "-mz80", "-c", *opcoes, *inc, "--opt-code-size", "--disable-warning", "196",
          "--max-allocs-per-node", 2000, f / "pchess.c", "-o", f"{nome}.rel")
    rodar(sdcc / "sdcc", "-mz80", "--no-std-crt0", "--code-loc", hex(base + (0x10 if base == 0x4000 else 0)), "--data-loc", hex(dados),
          *lib, f"{inicio}.rel", f"{nome}.rel", "-o", f"{nome}.ihx")
    mem, fim = bytearray(b"\xFF" * (limite - base)), 0
    for linha in (out / f"{nome}.ihx").read_text().split():
        r = bytes.fromhex(linha[1:])
        if r[3] == 0:
            a = (r[1] << 8 | r[2]) - base
            if not 0 <= a <= len(mem) - r[0]:
                raise SystemExit(f"{nome}: não cabe, código em {a + base:#06x}")
            mem[a:a + r[0]] = r[4:4 + r[0]]
            fim = max(fim, a + r[0])
    ram = max(int(x.split()[0], 16) + int(x.split()[1], 16) for x in areas(out, nome))
    print(f"{nome}: {fim} bytes, {len(mem) - fim} livres; RAM de {dados:#06x} a {ram:#06x}")
    return bytes(mem[:fim])


def areas(out: Path, nome: str) -> list[str]:
    """Início e tamanho de cada área na RAM, lidos do mapa."""
    achadas = []
    for linha in (out / f"{nome}.map").read_text().splitlines():
        p = linha.split()
        if len(p) >= 3 and p[0] in ("_DATA", "_INITIALIZED", "_BSS"):
            achadas.append(f"{p[1]} {p[2]}") if p[1] != "=" else None
    return achadas


def uf2(fw: bytes, rom: bytes, fmpac: bytes) -> bytes:
    """Como a yamanooto.exe: firmware, registro de configuração, ROM e BIOS do FM-PAC."""
    # Tipo 1 com o bit 0x40, saves pelo nome: o firmware reserva ao ligar uma das duas
    # áreas de saves, mesmo sem uso; assim todos os builds ficam na mesma.
    dados = fw + b"pchess".ljust(50, b"\0") + b"\x41" + struct.pack("<II", len(rom), 0) + rom + fmpac
    n = (len(dados) + 255) // 256
    return b"".join(
        struct.pack("<8I", 0x0A324655, 0x9E5D5157, 0x2000, 0x10000000 + i * 256, 256, i, n, 0xE48BFF59)
        + dados[i * 256:i * 256 + 256].ljust(476, b"\0") + struct.pack("<I", 0x0AB16F30)
        for i in range(n))


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--sdcc", type=Path, default=caminhos.sdcc(), help="pasta com sdcc e sdasz80")
    p.add_argument("--firmware", type=Path, help="yamanooto.bin (padrão: o do código do firmware)")
    a = p.parse_args()
    out = AQUI / "out"
    out.mkdir(exist_ok=True)
    if not a.sdcc or not (a.sdcc / "sdasz80").exists():
        raise SystemExit("SDCC não encontrado: ponha no PATH, na variável SDCC ou em --sdcc")
    with ThreadPoolExecutor() as ex:
        r = ex.submit(compilar, a.sdcc, out, "pchess", "inicio", 0x4000, 0x4000 + ROM, 0xC000)
        # Em DOS as variáveis ficam na página 2 (ver inicio_dos.s), logo depois do código.
        c = ex.submit(compilar, a.sdcc, out, "pchessu", "inicio_dos", 0x100, 0x8800, 0x8800, "-DMSXDOS")
        rom, com = r.result().ljust(ROM, b"\xFF"), c.result()
    (out / "PCHESSU.COM").write_bytes(com)
    (out / "pchess.rom").write_bytes(rom)
    print("prontos: out/pchess.rom e out/PCHESSU.COM")
    yama = caminhos.firmware()
    if not yama:
        print("sem out/yamanooto-pchess.uf2: falta o código do firmware (ver README.md)")
        return
    fw = (a.firmware or yama / "pico/yamanooto/dist/yamanooto.bin").read_bytes()
    if b"yamanooto-rede" not in fw:
        raise SystemExit("este firmware não tem rede: use o yamanooto-rede")
    if b"PRIVMSG " not in fw:
        raise SystemExit("este firmware não tem a sala pela internet: use o yamanooto-rede 1.2 ou mais novo")
    (out / "yamanooto-pchess.uf2").write_bytes(uf2(fw, rom, (yama / "fmpac/FMPCCMFC.BIN").read_bytes()))
    print("pronto: out/yamanooto-pchess.uf2")


if __name__ == "__main__":
    main()
