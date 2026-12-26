; Acesso direto ao VDP, comum à ROM e ao programa de MSX-DOS (ver sistema.h).
_paleta::
        di
        xor     a
        out     (0x99), a
        ld      a, #0x90                ; R#16 = 0
        out     (0x99), a
        ei
        ld      bc, #0x209A
1$:     outi
        jr      nz, 1$
        ret

_vdp_comando::
1$:     di
        ld      a, #2
        out     (0x99), a
        ld      a, #0x8F                ; R#15 = 2
        out     (0x99), a
        nop
        in      a, (0x99)
        ld      b, a
        xor     a                       ; a BIOS conta com R#15 = 0
        out     (0x99), a
        ld      a, #0x8F
        out     (0x99), a
        ei
        bit     0, b                    ; CE: comando em andamento
        jr      nz, 1$
        di
        ld      a, #32
        out     (0x99), a
        ld      a, #0x91                ; R#17 = 32, com avanço
        out     (0x99), a
        ld      bc, #0x0F9B
2$:     outi
        jr      nz, 2$
        ei
        ret

_vram_escrever::
        ld      a, d
        rlca
        rlca
        and     #3
        di
        out     (0x99), a
        ld      a, #0x8E                ; R#14: bits 14 a 16
        out     (0x99), a
        ld      a, e
        out     (0x99), a
        ld      a, d
        and     #0x3F
        or      #0x40
        out     (0x99), a
        ld      a, (_vram_n)
        ld      b, a
        ld      c, #0x98
1$:     outi
        jr      nz, 1$
        xor     a
        out     (0x99), a
        ld      a, #0x8E
        out     (0x99), a
        ei
        ret

