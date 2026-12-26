; Partida em MSX-DOS 1 ou 2 e chamadas à BIOS (ver sistema.h e inicio.s).
; Código a partir de 0x0100; variáveis na página 2, longe da página 1, onde a
; UNAPI põe a ROM dela.
        .module inicio
        .globl  _main
        .globl  s__DATA, l__DATA, s__INITIALIZED, s__INITIALIZER, l__INITIALIZER

        .area   _HOME
        .area   _CODE
inicio: ld      a, (0x0007)             ; topo da memória livre, parte alta
        ld      de, #pouca
        cp      #0xB0
        jr      c, avisar
        ld      a, (0xFCC1)             ; slot da BIOS
        ld      hl, #0x002D             ; versão do MSX
        call    0x000C                  ; RDSLT
        ei
        ld      de, #msx1
        or      a
        jr      nz, msx2
avisar: ld      c, #9                   ; escreve até o "$" e volta ao DOS
        jp      0x0005
msx1:   .ascii  "PCHESS NEEDS AN MSX2"
        .db     13, 10, 0x24
pouca:  .ascii  "NOT ENOUGH MEMORY"
        .db     13, 10, 0x24

msx2:   ld      sp, (0x0006)
        ld      hl, #s__DATA
        ld      de, #s__DATA + 1
        ld      bc, #l__DATA - 1
        ld      (hl), #0
        ldir
        ld      hl, #s__INITIALIZER
        ld      de, #s__INITIALIZED
        ld      bc, #l__INITIALIZER
        ldir
        ld      hl, (0xF3E9)            ; FORCLR e BAKCLR
        ld      (cores), hl
        ld      a, (0xF3EB)             ; BDRCLR
        ld      (cores + 2), a
        ld      a, (0xFCAF)             ; SCRMOD
        ld      (modo), a
        call    _main

        ; Devolve a tela como estava e sai
        ld      hl, (cores)
        ld      (0xF3E9), hl
        ld      a, (cores + 2)
        ld      (0xF3EB), a
        ld      hl, #paleta_msx
        call    _paleta
        ld      a, (0xFFE8)             ; RG9SAV: 192 linhas
        and     #0x7F
        ld      b, a
        ld      c, #9
        ld      ix, #0x0047             ; WRTVDP
        call    bios
        ld      a, (modo)
        cp      #2                      ; o DOS só usa SCREEN 0 ou 1
        jr      c, 1$
        xor     a
1$:     ld      ix, #0x005F             ; CHGMOD
        call    bios
        ld      ix, #0x0156             ; KILBUF
        call    bios
        ld      c, #0                   ; fim do programa
        jp      0x0005

paleta_msx:                             ; vermelho << 4 | azul, verde
        .db     0x00,0, 0x00,0, 0x11,6, 0x33,7, 0x17,1, 0x27,3, 0x51,1, 0x27,6
        .db     0x71,1, 0x73,3, 0x61,6, 0x64,6, 0x11,4, 0x65,2, 0x55,5, 0x77,7

; ---------------------------------------------------------------- BIOS
; Chama a rotina da BIOS em IX, com os registradores como estão. CALSLT volta
; com as interrupções desligadas em algumas máquinas.
bios:   ld      iy, (0xFCC0)            ; IYH = slot da BIOS
        call    0x001C                  ; CALSLT
        ei
        ret
_Inkey::
        push    ix
        push    iy
        ld      ix, #0x009C             ; CHSNS
        call    bios
        ld      a, #0
        jr      z, sai
        ld      ix, #0x009F             ; CHGET
chama:  call    bios
sai:    pop     iy
        pop     ix
        ret
_JoystickRead::
        push    ix
        push    iy
        ld      ix, #0x00D5             ; GTSTCK
        jr      chama
_TriggerRead::
        push    ix
        push    iy
        ld      ix, #0x00D8             ; GTTRIG
        jr      chama
_ShowDisplay::
        push    ix
        push    iy
        ld      ix, #0x0044             ; ENASCR
        jr      chama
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
        ld      ix, #0x005F             ; CHGMOD
        call    bios
        ld      ix, #0x0041             ; DISSCR
        call    bios
        ld      a, (0xFFE8)             ; RG9SAV: 212 linhas
        or      #0x80
        ld      b, a
        ld      c, #9
        ld      ix, #0x0047             ; WRTVDP
        jr      chama

; ----------------------------------------------------------------- VDP
        .include "video.s"

        .area   _GSINIT
        .area   _GSFINAL
        .area   _INITIALIZER
        .area   _DATA
cores:          .ds     3
modo:           .ds     1
_vram_n::       .ds     1               ; o ensaio no openMSX conta com esta no fim
        .area   _INITIALIZED
        .area   _BSEG
        .area   _BSS
        .area   _HEAP
