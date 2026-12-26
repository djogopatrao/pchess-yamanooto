; Cabeçalho da ROM de 32 KB, partida e rotinas de sistema (ver sistema.h).
; Convenção do SDCC 4: o 1º parâmetro vem em A ou HL, o 2º em DE; 8 bits voltam em A.
        .module inicio
        .globl  _main
        .globl  s__DATA, l__DATA, s__INITIALIZED, s__INITIALIZER, l__INITIALIZER

        .area   _HEADER (ABS)
        .org    0x4000
        .db     0x41, 0x42              ; "AB"
        .dw     inicio
        .dw     0, 0, 0, 0, 0, 0

        .area   _HOME
        .area   _CODE
inicio: ld      a, (0x002D)             ; versão do MSX
        or      a
        jr      nz, msx2
        ld      hl, #aviso              ; MSX1: avisa e devolve o controle
0$:     ld      a, (hl)
        or      a
        ret     z
        call    0x00A2                  ; CHPUT
        inc     hl
        jr      0$
aviso:  .ascii  "PCHESS NEEDS AN MSX2"
        .db     13, 10, 0

msx2:   di
        ld      sp, (0xFC4A)            ; HIMEM: abaixo da área do disco, se houver
        ; Põe este cartucho também na página 2
        call    0x0138                  ; RSLREG
        rrca
        rrca
        and     #3
        ld      c, a
        ld      b, #0
        ld      hl, #0xFCC1             ; EXPTBL
        add     hl, bc
        ld      a, (hl)
        and     #0x80
        or      c
        ld      c, a
        inc     hl
        inc     hl
        inc     hl
        inc     hl                      ; SLTTBL
        ld      a, (hl)
        and     #0x0C
        or      c
        ld      h, #0x80
        call    0x0024                  ; ENASLT

        ; Variáveis: zera e copia os valores iniciais
        ld      hl, #s__DATA
        ld      de, #s__DATA + 1
        ld      bc, #l__DATA - 1
        ld      (hl), #0
        ldir
        ld      hl, #s__INITIALIZER
        ld      de, #s__INITIALIZED
        ld      bc, #l__INITIALIZER
        ldir
        ei
        call    _main
2$:     halt
        jr      2$

; ---------------------------------------------------------------- BIOS
_Inkey::
        push    ix
        push    iy
        call    0x009C                  ; CHSNS
        ld      a, #0
        jr      z, sai
        call    0x009F                  ; CHGET
sai:    pop     iy
        pop     ix
        ret
_JoystickRead::
        push    ix
        push    iy
        call    0x00D5                  ; GTSTCK
        jr      sai
_TriggerRead::
        push    ix
        push    iy
        call    0x00D8                  ; GTTRIG
        jr      sai
_ShowDisplay::
        push    ix
        push    iy
        call    0x0044                  ; ENASCR
        jr      sai
_tela5::
        push    ix
        push    iy
        xor     a
        ld      (0xFAF5), a             ; DPPAGE
        ld      (0xFAF6), a             ; ACPAGE
        ld      hl, #0x010F             ; FORCLR 15, BAKCLR 1
        ld      (0xF3E9), hl
        ld      a, #1
        ld      (0xF3EB), a             ; BDRCLR
        ld      a, #5
        call    0x005F                  ; CHGMOD
        call    0x0041                  ; DISSCR
        ld      a, (0xFFE8)             ; RG9SAV: 212 linhas
        or      #0x80
        ld      b, a
        ld      c, #9
        call    0x0047                  ; WRTVDP
        jr      sai

; ----------------------------------------------------------------- VDP
        .include "video.s"

; ---------------------------------------------------------------- rede
; Os rótulos _lido servem ao ensaio no openMSX, que põe em A o byte da porta.
_rede_estado::
        in      a, (0x5C)
_rede_estado_lido::
        ret
_rede_ler::
        in      a, (0x5D)
_rede_ler_lido::
        ret
_rede_comando::
        out     (0x5C), a
        ret
_rede_escrever::
        out     (0x5D), a
        ret

        .area   _GSINIT
        .area   _GSFINAL
        .area   _INITIALIZER
        .area   _DATA
_vram_n::       .ds     1
        .area   _INITIALIZED
        .area   _BSEG
        .area   _BSS
        .area   _HEAP
