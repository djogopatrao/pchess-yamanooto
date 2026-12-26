/* BIOS, VDP e portas de rede para a ROM do PChess: substitui a parte da
 * Fusion-C e do MSXPi que o original usava. As rotinas estão em inicio.s. */
#ifndef SISTEMA_H
#define SISTEMA_H

#define JIFFY (*(volatile uint16_t *)0xFC9E)

uint8_t Inkey(void);                    /* 0 se não há tecla */
uint8_t JoystickRead(uint8_t porta);
uint8_t TriggerRead(uint8_t botao);
void tela5(void);                       /* SCREEN 5, 212 linhas, apagada */
void ShowDisplay(void);
void paleta(const uint8_t *cores);      /* 16 pares: vermelho e azul, verde */

void vdp_comando(const uint8_t *r32);   /* espera o anterior e escreve R#32 a R#46 */
extern uint8_t vram_n;                  /* bytes de vram_escrever() */
void vram_escrever(const uint8_t *de, uint16_t para);

/* Portas 0x5C e 0x5D do firmware yamanooto-rede. */
uint8_t rede_estado(void);
uint8_t rede_ler(void);
void rede_comando(uint8_t v);
void rede_escrever(uint8_t v);

#endif
