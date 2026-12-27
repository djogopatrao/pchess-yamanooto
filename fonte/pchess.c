/*
 * PChess para cartucho Yamanooto com rede (firmware yamanooto-rede).
 *
 * Adaptado do PChess do MSXPi (https://github.com/costarc/MSXPi, licença MIT,
 * (c) Ronivon Costa; ver LICENSE). Mudou: ROM de 32 KB em vez de programa
 * de MSX-DOS, sem Fusion-C nem servidor MSXPi (sistema.h, inicio.s), e a rede
 * local pelas portas do cartucho (sala.c) em vez de MSXPi.
 *
 * Com MSXDOS definido vira um programa de MSX-DOS que joga na mesma rede pela
 * UNAPI TCP/IP (unapi.c, inicio_dos.s). Pela internet, joga com o do MSXPi (irc.c).
 */

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "sistema.h"
#include "arrowkeys.h"

#define BOARD_X 8
#define BOARD_Y 12
#define SQUARE 24
#define BOARD_SIZE (SQUARE * 8)
#define PANEL_X 204
#define SCREEN_BOTTOM 211

/* SCREEN 5 (16 colours, 4 bits per pixel) so PChess also runs on MSX2
 * machines with 64 KB VRAM, such as the Canon V-25: SCREEN 7/8 need 128 KB.
 * Page 0 (VRAM 0x0000-0x7FFF) is displayed; page 1 (lines 256-511) holds
 * the tile and glyph caches. Palette indices, set in main(). */
#define C_BLACK 1
#define C_GREEN 2
#define C_BLUE 13
#define C_YELLOW 11
#define C_LIGHT 14
#define C_WHITE 15
#define PAIR(c) ((uint8_t)((c)*17))
static const uint8_t palette[32]={      /* vermelho << 4 | azul, verde */
    0x00,0, 0x00,0, 0x00,6, 0x23,7, 0x17,1, 0x27,3, 0x51,1, 0x27,6,
    0x71,1, 0x73,3, 0x61,6, 0x70,7, 0x11,4, 0x21,2, 0x53,5, 0x77,7
};
/* Comandos do VDP. Em SCREEN 5, HMMM e HMMV andam de 2 em 2 pontos. */
static uint8_t vdp[15];
static void HMMM(uint8_t sx,uint16_t sy,uint8_t dx,uint8_t dy,uint8_t w,uint8_t h) {
    vdp[0]=sx; vdp[1]=0; vdp[2]=(uint8_t)sy; vdp[3]=(uint8_t)(sy>>8);
    vdp[4]=dx; vdp[5]=0; vdp[6]=dy; vdp[7]=0;
    vdp[8]=w; vdp[9]=0; vdp[10]=h; vdp[11]=0; vdp[13]=0; vdp[14]=0xD0;
    vdp_comando(vdp);
}
static void preencher(uint8_t cmd,uint8_t x,uint16_t y,uint16_t w,uint8_t h,uint8_t cor) {
    vdp[4]=x; vdp[5]=0; vdp[6]=(uint8_t)y; vdp[7]=(uint8_t)(y>>8);
    vdp[8]=(uint8_t)w; vdp[9]=(uint8_t)(w>>8); vdp[10]=h; vdp[11]=0;
    vdp[12]=cor; vdp[13]=0; vdp[14]=cmd;
    vdp_comando(vdp);
}
#define HMMV(x,y,w,h,cor) preencher(0xC0,x,y,w,h,cor)
/* VRAM address of pixel (x,y), x even; y may be on page 1 (256-511). */
#define VADDR(x,y) ((uint16_t)((uint16_t)(y)*128+((x)>>1)))

/* Bold 5x7 font in 6x7 cells, one byte per row (bit 4 is the left column),
 * indexed by glyph(). Vertical strokes are two pixels wide wherever the
 * letter allows: a single SCREEN 8 pixel is narrower than composite video
 * can resolve, so thin strokes smear into the background on a real MSX. */
#define FONT_W 6
#define FONT_H 7
#define FONT_Y 336
#define GLYPHS 50
static const uint8_t font[GLYPHS][FONT_H] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /*   */
    {0x0E,0x1B,0x1B,0x1B,0x1B,0x1B,0x0E}, /* 0 */
    {0x0C,0x1C,0x0C,0x0C,0x0C,0x0C,0x1E}, /* 1 */
    {0x1E,0x03,0x03,0x0E,0x18,0x18,0x1F}, /* 2 */
    {0x1E,0x03,0x03,0x0E,0x03,0x03,0x1E}, /* 3 */
    {0x1B,0x1B,0x1B,0x1F,0x03,0x03,0x03}, /* 4 */
    {0x1F,0x18,0x18,0x1E,0x03,0x03,0x1E}, /* 5 */
    {0x0E,0x18,0x18,0x1E,0x1B,0x1B,0x0E}, /* 6 */
    {0x1F,0x03,0x06,0x06,0x0C,0x0C,0x0C}, /* 7 */
    {0x0E,0x1B,0x1B,0x0E,0x1B,0x1B,0x0E}, /* 8 */
    {0x0E,0x1B,0x1B,0x0F,0x03,0x03,0x0E}, /* 9 */
    {0x0E,0x1B,0x1B,0x1F,0x1B,0x1B,0x1B}, /* A */
    {0x1E,0x1B,0x1B,0x1E,0x1B,0x1B,0x1E}, /* B */
    {0x0F,0x18,0x18,0x18,0x18,0x18,0x0F}, /* C */
    {0x1E,0x1B,0x1B,0x1B,0x1B,0x1B,0x1E}, /* D */
    {0x1F,0x18,0x18,0x1E,0x18,0x18,0x1F}, /* E */
    {0x1F,0x18,0x18,0x1E,0x18,0x18,0x18}, /* F */
    {0x0F,0x18,0x18,0x1B,0x1B,0x1B,0x0F}, /* G */
    {0x1B,0x1B,0x1B,0x1F,0x1B,0x1B,0x1B}, /* H */
    {0x1E,0x0C,0x0C,0x0C,0x0C,0x0C,0x1E}, /* I */
    {0x03,0x03,0x03,0x03,0x03,0x1B,0x0E}, /* J */
    {0x1B,0x1B,0x1E,0x1C,0x1E,0x1B,0x1B}, /* K */
    {0x18,0x18,0x18,0x18,0x18,0x18,0x1F}, /* L */
    {0x11,0x1B,0x1F,0x15,0x11,0x11,0x11}, /* M */
    {0x11,0x19,0x1D,0x17,0x13,0x11,0x11}, /* N */
    {0x0E,0x1B,0x1B,0x1B,0x1B,0x1B,0x0E}, /* O */
    {0x1E,0x1B,0x1B,0x1E,0x18,0x18,0x18}, /* P */
    {0x0E,0x1B,0x1B,0x1B,0x1B,0x1A,0x0D}, /* Q */
    {0x1E,0x1B,0x1B,0x1E,0x1E,0x1B,0x1B}, /* R */
    {0x0F,0x18,0x18,0x0E,0x03,0x03,0x1E}, /* S */
    {0x1F,0x0C,0x0C,0x0C,0x0C,0x0C,0x0C}, /* T */
    {0x1B,0x1B,0x1B,0x1B,0x1B,0x1B,0x0E}, /* U */
    {0x1B,0x1B,0x1B,0x1B,0x1B,0x0E,0x04}, /* V */
    {0x11,0x11,0x11,0x15,0x15,0x1F,0x1B}, /* W */
    {0x1B,0x1B,0x0E,0x04,0x0E,0x1B,0x1B}, /* X */
    {0x1B,0x1B,0x1B,0x0E,0x0C,0x0C,0x0C}, /* Y */
    {0x1F,0x03,0x06,0x0C,0x18,0x18,0x1F}, /* Z */
    {0x00,0x00,0x00,0x1E,0x00,0x00,0x00}, /* - */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, /* : */
    {0x00,0x0C,0x0C,0x1F,0x0C,0x0C,0x00}, /* + */
    {0x00,0x0A,0x1F,0x0A,0x1F,0x0A,0x00}, /* # */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* = */
    {0x06,0x0C,0x18,0x18,0x18,0x0C,0x06}, /* ( */
    {0x0C,0x06,0x03,0x03,0x03,0x06,0x0C}, /* ) */
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}, /* . */
    {0x0E,0x1B,0x03,0x06,0x0C,0x00,0x0C}, /* ? */
    {0x0C,0x0C,0x0C,0x0C,0x0C,0x00,0x0C}, /* ! */
    {0x00,0x00,0x00,0x00,0x0C,0x0C,0x18}, /* , */
    {0x0C,0x0C,0x18,0x00,0x00,0x00,0x00}, /* ' */
    {0x03,0x06,0x06,0x0C,0x0C,0x18,0x18}, /* / */
};
/* 42 glyphs fit on one 252-pixel cache row; the rest go on the next. */
#define GLYPH_X(g) (((g)%42)*FONT_W)
#define GLYPH_Y(g) (FONT_Y+((g)/42)*(FONT_H+1))
/* A yellow copy of the font (private chat rows) sits 16 lines further down. */
#define PRIVATE_FONT 16
static uint8_t field_x[32],field_y[32],field_count;
/* The longest line is the 47-character status at (8,205), which has its own
 * buffer; every other line (the longest are the credits) is at most 28
 * characters. PChess is close to the MSX-DOS memory limit, so the fields are
 * not 48 bytes each. */
#define FIELD_TEXT 29
#define STATUS_X 8
#define STATUS_Y 205
static char field_text[32][FIELD_TEXT];
static char status_text[48];
static uint8_t chat_unread,chat_seen;
#include "conversa.c"

static void text_at(uint8_t x,uint8_t y,const char *s) {
    uint8_t f,n=0,oldlen,newlen,cap,g; char ch,*ft;
    for(f=0;f<field_count;f++) if(field_x[f]==x && field_y[f]==y) break;
    if(x==STATUS_X && y==STATUS_Y) {ft=status_text; cap=47;}
    else {ft=field_text[f<32?f:31]; cap=FIELD_TEXT-1;}
    if(f==field_count) {
        if(field_count==32) return;
        field_count++; field_x[f]=x; field_y[f]=y; ft[0]=0;
    }
    oldlen=strlen(ft); newlen=strlen(s);
    if(newlen>cap) newlen=cap;
    while(n<oldlen || n<newlen) {
        if((uint16_t)x+n*FONT_W+5>255) break;
        ch=n<newlen?s[n]:' ';
        if(n>=oldlen || ft[n]!=ch) {
            g=glyph(ch);
            HMMM(GLYPH_X(g),GLYPH_Y(g),x+n*FONT_W,y,FONT_W,FONT_H);
        }
        ft[n]=ch;
        n++;
    }
    ft[newlen<n?newlen:n]=0;
}

static char board[8][8] = {
    { 'r','n','b','q','k','b','n','r' },
    { 'p','p','p','p','p','p','p','p' },
    {  0,  0,  0,  0,  0,  0,  0,  0 },
    {  0,  0,  0,  0,  0,  0,  0,  0 },
    {  0,  0,  0,  0,  0,  0,  0,  0 },
    {  0,  0,  0,  0,  0,  0,  0,  0 },
    { 'P','P','P','P','P','P','P','P' },
    { 'R','N','B','Q','K','B','N','R' }
};

static uint8_t cursor_x = 4;
static uint8_t cursor_y = 6;
static uint8_t selected_x = 255;
static uint8_t selected_y = 255;
static uint8_t white_turn = 1;
static uint8_t move_count = 0;
static char moves[8][8];
static uint8_t reply[256];
static char status[48]="1 LOCAL - 2 NETWORK - 3 INTERNET ROOM";
static char entry[24];
/* room_entry: 1 = nome da sala na rede local, 2 = na internet. */
/* "pchess say " plus up to 100 characters of chat. */
static char command[120];
static uint8_t entry_len,room_entry,online,game_over;
/* Set by the server once this player's colour is settled (AI, room or
 * lobby match): my_side 0 = white, 1 = black. */
static uint8_t matched,my_side;
static char opponent[13];
/* Black players see the board rotated 180 degrees. cursor_* and selected_*
 * are screen squares; SQ() and FILE_OF()/RANK_OF() map them to the board. */
static uint8_t flip,user_rotate;
#define BX(x) (flip?7-(x):(x))
#define BY(y) (flip?7-(y):(y))
#define SQ(y,x) board[BY(y)][BX(x)]
static char painted[8][8];
static uint8_t markers[8][8];

/* Rotated when playing black, toggled by ROTATE BOARD in the ESC menu.
 * Cursor and selection are mirrored so they stay on the same squares. */
static void set_flip(void) {
    uint8_t want=(matched && my_side)^user_rotate;
    if(flip==want) return;
    flip=want;
    memset(painted,255,sizeof(painted));
    cursor_x=7-cursor_x; cursor_y=7-cursor_y;
    if(selected_x!=255) {selected_x=7-selected_x; selected_y=7-selected_y;}
}

/* PSG channel A jingles, played after the board is redrawn. Periods are
 * 111861/Hz; each note is (period, jiffies), ending with 0,0. Register
 * 7 keeps port A input / port B output (bits 6-7) for the joystick. */
__sfr __at 0xA0 psg_reg;
__sfr __at 0xA1 psg_val;
static void psg(uint8_t r,uint8_t v) {psg_reg=r; psg_val=v;}
static const uint16_t tune_offer[]={127,6, 0,4, 127,6, 0,0};
static const uint16_t tune_win[]={214,8, 170,8, 143,8, 107,24, 0,0};
static const uint16_t tune_lose[]={285,16, 302,16, 320,16, 339,40, 0,0};
/* A short high blip for new chat. */
static const uint16_t tune_chat[]={95,4, 0,0};
static const uint16_t *pending_tune;
static void play_pending(void) {
    const uint16_t *t=pending_tune;
    uint16_t start;
    if(!t) return;
    pending_tune=0;
    psg(7,0xBE);
    for(;t[0] || t[1];t+=2) {
        psg(0,t[0]&255); psg(1,t[0]>>8);
        psg(8,t[0]?12:0);
        start=*(volatile uint16_t *)0xFC9E;
        while((uint16_t)(*(volatile uint16_t *)0xFC9E-start)<t[1]);
        psg(8,0);
    }
}
/* Called with every state packet: a new draw offer beeps; a game that has
 * just ended plays the win or lose tune (any win in local two-player). */
static uint8_t offer_seen;
static void queue_sounds(uint8_t was_over) {
    uint8_t offer=!memcmp(status,"OPPONENT OFFERS",15), winner;
    if(offer && !offer_seen) pending_tune=tune_offer;
    offer_seen=offer;
    if(was_over || !game_over) return;
    winner=strstr(status,"WHITE WINS")?1:strstr(status,"BLACK WINS")?2:0;
    if(winner) pending_tune=(!matched || (winner==1)==(my_side==0))?tune_win:tune_lose;
}

#include "pchess_rules.c"
#include "pchess_sha.c"
#ifdef MSXDOS
#include "unapi.c"
#endif
#include "sala.c"

static uint8_t exchange(const char *cmd) {
    uint8_t i,j,was_over=game_over;
    local_exchange(cmd);
    memcpy(status,reply+72,47); status[47]=0;
    if(!reply[4]) {queue_sounds(1); return 0;}
    for(i=0;i<8;i++) for(j=0;j<8;j++)
        board[i][j]=reply[8+i*8+j]=='.'?0:reply[8+i*8+j];
    white_turn=reply[5]; my_side=reply[6]; game_over=reply[7];
    matched=reply[242]==1;
    chat_unread=reply[255];
    if(chat_unread>chat_seen) pending_tune=tune_chat;
    chat_seen=chat_unread;
    queue_sounds(was_over);
    memcpy(opponent,reply+243,12); opponent[12]=0;
    set_flip();
    move_count=reply[240]>8?8:reply[240];
    for(i=0;i<move_count;i++) {
        memcpy(moves[i],reply+120+(reply[240]-move_count+i)*10,7);
        moves[i][7]=0;
    }
    return 1;
}

/* Lê o teclado sem parar de atender a rede. */
static uint8_t tecla(void) {
    net_poll();
    return Inkey();
}

static uint8_t is_white(char piece) { return piece >= 'A' && piece <= 'Z'; }

/* 24x24 piece bitmaps, one bit per pixel for tile rows 1-20 (MSB is the
 * left column), in P N B R Q K order. The fill mask is the silhouette; the
 * detail mask marks collar and base bands drawn in the contrast colour. The
 * black outline is derived at build time from the 8 neighbours of the fill. */
static const uint32_t piece_fill[6][20]={
    { /* P */ 0x000000,0x000000,0x003C00,0x007E00,0x00FF00,0x00FF00,0x007E00,0x00FF00,0x003C00,0x003C00,0x007E00,0x007E00,0x00FF00,0x01FF80,0x03FFC0,0x03FFC0,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
    { /* N */ 0x000000,0x002800,0x007C00,0x00FE00,0x01FE00,0x03FF80,0x07FF80,0x0FFFC0,0x0FFFC0,0x0E7FC0,0x047FC0,0x00FFC0,0x01FFC0,0x01FFC0,0x03FFC0,0x03FFC0,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
    { /* B */ 0x001800,0x003C00,0x001800,0x003C00,0x007E00,0x00FF00,0x01FF80,0x01FF80,0x01FF80,0x01FF80,0x00FF00,0x007E00,0x00FF00,0x003C00,0x003C00,0x007E00,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
    { /* R */ 0x000000,0x000000,0x067E60,0x067E60,0x07FFE0,0x07FFE0,0x03FFC0,0x01FF80,0x01FF80,0x01FF80,0x01FF80,0x01FF80,0x01FF80,0x01FF80,0x03FFC0,0x03FFC0,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
    { /* Q */ 0x000000,0x111888,0x3BBDDC,0x111888,0x19BD98,0x09FF90,0x0FFFF0,0x07FFE0,0x07FFE0,0x03FFC0,0x03FFC0,0x01FF80,0x03FFC0,0x03FFC0,0x01FF80,0x03FFC0,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
    { /* K */ 0x001800,0x001800,0x007E00,0x001800,0x001800,0x003C00,0x0E7E70,0x1FFFF8,0x1FFFF8,0x1FFFF8,0x0FFFF0,0x07FFE0,0x03FFC0,0x03FFC0,0x01FF80,0x03FFC0,0x07FFE0,0x0FFFF0,0x0FFFF0,0x0FFFF0 },
};
static const uint32_t piece_detail[6][20]={
    { /* P */ 0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
    { /* N */ 0x000000,0x000000,0x000000,0x000000,0x002000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
    { /* B */ 0x000000,0x000000,0x000000,0x000000,0x000000,0x000800,0x001000,0x002000,0x004000,0x000000,0x000000,0x000000,0x003C00,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
    { /* R */ 0x000000,0x000000,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
    { /* Q */ 0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x00FF00,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
    { /* K */ 0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x000000,0x00FF00,0x000000,0x000000,0x000000,0x01FF80,0x000000,0x000000,0x000000 },
};

static uint32_t piece_mask(uint8_t p,int8_t r) {
    return r>=1 && r<=20 ? piece_fill[p][r-1] : 0;
}
static void piece_row(uint8_t *px,uint8_t p,int8_t r,uint8_t bg,uint8_t white) {
    uint32_t fill=piece_mask(p,r),detail=0,edge,bit=0x800000;
    uint8_t c;
    if(r>=1 && r<=20) detail=piece_detail[p][r-1];
    edge=piece_mask(p,r-1)|fill|piece_mask(p,r+1);
    edge|=(edge<<1)|(edge>>1);
    for(c=0;c<24;c++,bit>>=1) {
        if(fill&bit) px[c]=(detail&bit)?(white?C_BLACK:C_LIGHT):(white?C_WHITE:C_BLACK);
        else px[c]=(edge&bit)?C_BLACK:bg;
    }
}

/* Glyph cache on page 1, written once at startup. */
static void cache_font(void) {
    uint8_t i,r,c,bits,pixels[FONT_W/2],set,fg;
    vram_n=FONT_W/2;
    for(set=0;set<2;set++) {
        fg=set?C_YELLOW:C_WHITE;
        for(i=0;i<GLYPHS;i++)
            for(r=0;r<FONT_H;r++) {
                bits=font[i][r];
                for(c=0;c<FONT_W/2;c++) {
                    pixels[c]=((bits&0x10)?fg<<4:C_BLACK<<4)|((bits&0x08)?fg:C_BLACK);
                    bits<<=2;
                }
                vram_escrever(pixels,VADDR(GLYPH_X(i),GLYPH_Y(i)+r+set*PRIVATE_FONT));
            }
    }
}

/* Build tiles once on the hidden VRAM page. HMMM is a VDP command: subsequent refreshes never redraw piece primitives.
 * HMMM works on whole bytes (2 pixels) in SCREEN 5, so every HMMM x and
 * width here is even. */
static const char tile_pieces[]=" PNBRQKpnbrqk";
static void cache_graphics(void) {
    uint8_t i,j,r,c,bg,pixels[24]; int x,y;
    for(i=0;i<26;i++) {
        x=(i%10)*24; y=256+(i/10)*24;
        bg=i>=13?C_BLUE:C_LIGHT;
        j=i%13;
        if(!j) { HMMV(x,y,24,24,PAIR(bg)); continue; }
        /* Page 1 is never displayed, so rows go straight into VRAM. */
        for(r=0;r<24;r++) {
            piece_row(pixels,j<7?j-1:j-7,r,bg,j<7);
            for(c=0;c<12;c++) pixels[c]=(pixels[c*2]<<4)|pixels[c*2+1];
            vram_n=12; vram_escrever(pixels,VADDR(x,y+r));
        }
    }
    cache_font();
}

/* The panel is 51 pixels wide: at most 8 characters per line. */
static void draw_panel(void) {
    int i;
    text_at(206,2,!matched?"PCHESS":my_side?"AS BLACK":"AS WHITE");
    text_at(206,12,white_turn ? "WHITE" : "BLACK");
    text_at(206,21,game_over?"GAMEOVER":"TURN");
    text_at(206,32,"MOVES");
    for (i = 0; i < 8; i++) {
        text_at(206,41+i*9,i<move_count?moves[i]:"");
    }
    text_at(206,113,"1 LOCAL");
    text_at(206,121,"2 ROOM");
    text_at(206,129,"3 INTNET");
    text_at(206,165,room_entry?"ROOM":game_over?"ESC: NEW":"MOVE");
    text_at(206,174,entry_len>8?entry+entry_len-8:entry);
    if(chat_unread) {
        char note[8]="CHAT ";
        uint8_t n=chat_unread>99?99:chat_unread;
        if(n>9) {note[5]='0'+n/10; note[6]='0'+n%10; note[7]=0;}
        else {note[5]='0'+n; note[6]=0;}
        text_at(206,190,note);
    } else text_at(206,190,"ESC MENU");
    text_at(8,205,status);
}

/* Pixel-exact fill (LMMV): outlines start at odd x, which HMMV cannot do. */
static void solid(uint8_t x,uint8_t y,uint16_t w,uint8_t h,uint8_t color) {
    preencher(0x80,x,y,w,h,color);
}
static void frame(uint8_t x,uint8_t y,uint8_t w,uint8_t h,uint8_t color) {
    solid(x,y,w,1,color);
    solid(x,y+h-1,w,1,color);
    solid(x,y,1,h,color);
    solid(x+w-1,y,1,h,color);
}

/* Coordinates: files A-H in the 12-pixel strip above the board, ranks
 * in the 8-pixel strip to its left. Redrawn only when the board turns. */
static uint8_t coords_flip=255;
static void draw_coords(void) {
    uint8_t i,g;
    if(coords_flip==flip) return;
    coords_flip=flip;
    for(i=0;i<8;i++) {
        g=glyph('A'+BX(i));
        HMMM(GLYPH_X(g),GLYPH_Y(g),BOARD_X+i*SQUARE+8,3,FONT_W,FONT_H);
        g=glyph('8'-BY(i));
        HMMM(GLYPH_X(g),GLYPH_Y(g),0,BOARD_Y+i*SQUARE+8,FONT_W,FONT_H);
    }
}

static void draw_board(void) {
    uint8_t x, y;
    draw_coords();
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            uint8_t mark=(x==cursor_x && y==cursor_y ? 1 : 0) |
                         (x==selected_x && y==selected_y ? 2 : 0);
            uint8_t tile=0;
            int left = BOARD_X + x * SQUARE;
            int top = BOARD_Y + y * SQUARE;
            if(painted[y][x]==SQ(y,x) && markers[y][x]==mark) continue;
            painted[y][x]=SQ(y,x); markers[y][x]=mark;
            if(SQ(y,x)) {
                for(tile=1;tile<13;tile++) if(tile_pieces[tile]==SQ(y,x)) break;
                if(tile==13) tile=0;
            }
            if((x+y)&1) tile+=13;
            HMMM((tile%10)*24,256+(tile/10)*24,left,top,24,24);
            if (x == cursor_x && y == cursor_y)
                frame(left + 1, top + 1, 22, 22, C_YELLOW);
            if (x == selected_x && y == selected_y)
                frame(left + 3, top + 3, 18, 18, C_GREEN);
        }
    }
    draw_panel();
    play_pending();
}

static void make_move(void) {
    if(selected_x==255) return;
    strcpy(command,"pchess move ");
    command[12]='a'+BX(selected_x); command[13]='8'-BY(selected_y);
    command[14]='a'+BX(cursor_x); command[15]='8'-BY(cursor_y);
    command[16]=0;
    if((SQ(selected_y,selected_x)=='P' && BY(cursor_y)==0) ||
       (SQ(selected_y,selected_x)=='p' && BY(cursor_y)==7)) {
        command[16]='q'; command[17]=0;
    }
    if(exchange(command)) {selected_x=255; selected_y=255;}
}

/* Credits box over the board; any key closes it and resumes the game. */
#define CREDITS_X 12
#define CREDITS_W 184
static void credits_line(uint8_t y,const char *s) {
    text_at((CREDITS_X+(CREDITS_W-strlen(s)*FONT_W)/2)&0xFE,y,s);
}
static void credits(void) {
    /* The panel and menu already fill all 32 text fields, so text_at()
     * would drop these lines. popup_close() repaints them afterwards. */
    field_count=0;
    solid(CREDITS_X,72,CREDITS_W,69,C_BLACK);
    frame(CREDITS_X,72,CREDITS_W,69,C_YELLOW);
    credits_line(82,"PCHESS V1.1.1 (C) RCC 2026");
    credits_line(98,"DESIGN: RCC (ARCHITECT)");
    credits_line(110,"PROGRAMMING: CLAUDE (INTERN)");
#ifdef MSXDOS
    credits_line(126,"TCP/IP UNAPI PORT V0.4");
#else
    credits_line(126,"YAMANOOTO WIFI PORT V0.4");
#endif
    while(!tecla());
}

/* ESC pop-up: new game or rematch, offer (or accept) a draw and resign, each after a Y/N, rotate
 * the board, chat (also the TAB key; menu() returns 2 and main() opens it)
 * and credits. ESC resumes the game. */
#define MENU_X 44
#define MENU_Y 72
/* Repaint the whole panel and status line from scratch, so closing a
 * pop-up also clears anything stray drawn over the text. */
static void popup_close(void) {
    field_count=0;
    solid(PANEL_X,0,256-PANEL_X,SCREEN_BOTTOM-7,C_BLACK);
    solid(0,SCREEN_BOTTOM-6,256,7,C_BLACK);
    memset(painted,255,sizeof(painted));
    memset(markers,255,sizeof(markers));
}
#ifdef MSXDOS
static const char * const menu_rows[]={"NEW GAME","OFFER DRAW","RESIGN","ROTATE BOARD","CHAT","CREDITS","EXIT TO DOS"};
#define MENU_ROWS 7
#define MENU_H 93
#else
static const char * const menu_rows[]={"NEW GAME","OFFER DRAW","RESIGN","ROTATE BOARD","CHAT","CREDITS"};
#define MENU_ROWS 6
#define MENU_H 84
#endif
/* Partida local nova ou, na sala, revanche. */
static void novo_jogo(void) {
    entry_len=0; entry[0]=0; selected_x=255;
    if(!online) {exchange("pchess new local"); return;}
    strcpy(command,link_mode==MODE_IRC?"pchess irc ":"pchess join ");
    strcat(command,sala.room);
    if(!exchange(command)) online=link_mode;
}
static uint8_t menu(void) {
    uint8_t key,row=0,i,quit=0;
    char line[20];
    draw_panel();
    /* The panel fills most of the 32 text fields; the menu needs 11. With
     * the fields forgotten, text_at() no longer erases a longer earlier
     * status, so blank that line and draw the status again. */
    field_count=0;
    solid(0,SCREEN_BOTTOM-6,256,7,C_BLACK);
    text_at(8,205,status);
    solid(MENU_X,MENU_Y,120,MENU_H,C_BLACK);
    frame(MENU_X,MENU_Y,120,MENU_H,C_YELLOW);
    text_at(MENU_X+40,MENU_Y+5,"M E N U");
    text_at(MENU_X+30,(uint8_t)(MENU_Y+MENU_H-10),"ESC RESUME");
    while(1) {
        for(i=0;i<MENU_ROWS;i++) {
            strcpy(line,i==row?"= ":"  ");
            strcpy(line+2,menu_rows[i]);
            text_at(MENU_X+8,MENU_Y+16+i*9,line);
        }
        do key=tecla(); while(!key);
        if(key==27) break;
        if(key==0x1e && row) row--;
        else if(key==0x1f && row<MENU_ROWS-1) row++;
        else if(key==13 || key==' ') {
            /* Na sala, jogo novo é revanche: só depois do fim. */
            if(!row && online && matched && !game_over) {
                strcpy(status,"FINISH OR RESIGN THIS GAME FIRST"); break;
            }
            if(!row && (online || game_over || !move_count)) {novo_jogo(); break;}
            if(row<3) {
                strcpy(status,!row?"START A NEW GAME? Y/N":row==1?"OFFER DRAW? Y/N":"RESIGN? Y/N");
                text_at(8,205,status);
                do key=tecla(); while(!key);
                if(key=='y' || key=='Y') {
                    if(!row) novo_jogo();
                    else exchange(row==1?"pchess draw":"pchess resign");
                }
                else strcpy(status,"GAME GOES ON");
                break;
            }
            if(row==3) {user_rotate^=1; set_flip(); break;}
            if(row==4) {quit=2; break;}
#ifdef MSXDOS
            if(row==6) {quit=1; break;}
#endif
            credits(); break;
        }
    }
    popup_close();
    return quit;
}

/* Keys 1 to 3 while online would drop the game in progress, so they need a Y
 * to go ahead. */
static uint8_t confirm_leave(void) {
    uint8_t key;
    strcpy(status,"LEAVE ONLINE GAME? Y/N");
    text_at(8,205,status);
    do key=tecla(); while(!key);
    if(key=='y' || key=='Y') return 1;
    strcpy(status,"STILL ONLINE");
    return 0;
}

/* Chat: a full-screen text window over the board (TAB or ESC menu, while in a
 * room). sala.c puts what the opponent says in the scrollback. Closing repaints
 * the board from scratch. The scrollback starts empty in a new room. */
#define CHAT_TOP 12
#define CHAT_INPUT_Y 199
#define CHAT_MAX_INPUT 100

/* One line of text at y, replacing whatever the row held; priv draws it in
 * the yellow font. */
static void chat_line(uint8_t y,const char *s,uint8_t priv) {
    uint8_t n,g;
    solid(0,y,256,FONT_H+1,C_BLACK);
    for(n=0;s[n] && n<CHAT_COLS;n++) {
        g=glyph(s[n]);
        HMMM(GLYPH_X(g),GLYPH_Y(g)+(priv?PRIVATE_FONT:0),2+n*FONT_W,y,FONT_W,FONT_H);
    }
}

static void chat_draw_log(void) {
    uint8_t i;
    for(i=0;i<CHAT_LINES;i++) chat_line(CHAT_TOP+i*9,i<chat_rows?chat_log[i]:"",i<chat_rows && chat_private[i]);
}

static void chat_draw_input(const char *input,uint8_t len) {
    char line[CHAT_COLS+1];
    uint8_t shown=len>CHAT_COLS-4?CHAT_COLS-4:len;
    strcpy(line,": ");
    memcpy(line+2,input+len-shown,shown);
    line[2+shown]='-'; line[3+shown]=0;
    chat_line(CHAT_INPUT_Y,line,0);
}

/* Leave the board repainted by the next draw_board(). */
static void chat_close(void) {
    HMMV(0,0,256,212,PAIR(C_BLACK));
    field_count=0;
    memset(painted,255,sizeof(painted));
    memset(markers,255,sizeof(markers));
    coords_flip=255;
    chat_unread=0; chat_seen=0;
    if(pending_tune==tune_chat) pending_tune=0;
}

static void chat_window(void) {
    char input[CHAT_MAX_INPUT+1];
    uint8_t key,len=0;
    if(!online) {strcpy(status,"CHAT NEEDS A ROOM - PRESS 2"); return;}
    input[0]=0;
    HMMV(0,0,256,212,PAIR(C_BLACK));
    chat_line(1,"CHAT - ESC OR TAB CLOSES",0);
    solid(0,9,256,1,C_YELLOW);
    solid(0,CHAT_INPUT_Y-3,256,1,C_YELLOW);
    chat_new=0;
    chat_draw_log();
    chat_draw_input(input,len);
    while(1) {
        key=tecla();
        if(!key) {
            if(chat_new) {chat_new=0; chat_draw_log();}
            continue;
        }
        if(key==27 || key==9) break;
        if(key==8) {
            if(len) input[--len]=0;
        } else if(key==13) {
            if(len) {
                strcpy(command,"pchess say ");
                strcat(command,input);
                if(exchange(command)) {
                    chat_add("YOU: ",input,matched);
                    len=0; input[0]=0;
                    chat_new=0;
                    chat_draw_log();
                    chat_line(1,"CHAT - ESC OR TAB CLOSES",0);
                } else chat_line(1,status,0);
            }
        } else if(key>=32 && key<=126 && len<CHAT_MAX_INPUT) {
            input[len++]=key; input[len]=0;
        }
        chat_draw_input(input,len);
    }
    chat_close();
    exchange("pchess poll");
}

void main(void) {
    uint8_t key,joy,fire,lastjoy=0,lastfire=0;
    uint16_t lastpoll=0,now;
    uint8_t espera=60;
    /* inicio.s zera as variáveis; aqui, só o que começa com outro valor. */
    gen_to=255;
    board_reset();
#ifndef MSXDOS
    rede_comando(CMD_DESCONECTAR); rede_livre();        /* o Pico não reinicia com o MSX: sai da sala de antes */
#endif
    memset(painted,255,sizeof(painted));
    memset(markers,255,sizeof(markers));
    tela5();
    paleta(palette);
    HMMV(0,0,256,212,PAIR(C_BLACK));
    cache_graphics();
    draw_board();
    ShowDisplay();
    while (1) {
        key = tecla();
        joy=JoystickRead(1); fire=TriggerRead(1);
        if(joy!=lastjoy) {
            if(joy==1) key=30; if(joy==3) key=28;
            if(joy==5) key=31; if(joy==7) key=29;
        }
        if(fire && !lastfire) key=' ';
        lastjoy=joy; lastfire=fire;
        now=*(volatile uint16_t *)0xFC9E;
        key=arrow_gate(key);   /* arrowkeys.h */
        if(!key) {
            if(online && (sala.mudou || (uint16_t)(now-lastpoll)>=espera)) {
                lastpoll=now; espera=60; exchange("pchess poll"); draw_board();
            }
            continue;
        }
        /* A resposta a uma tecla fica 3 s na tela, se nada acontecer na sala. */
        lastpoll=now; espera=180;
        /* ESC in the ROOM prompt cancels it rather than opening the
         * menu, which would leave the prompt taking every key afterwards. */
        if(key==27 && room_entry) {
            room_entry=0; entry_len=0; entry[0]=0; strcpy(status,"CANCELLED");
            draw_board();
            continue;
        }
        if (key == 27) {
#ifdef MSXDOS
            key=menu();
            if(key==1 && (!online || confirm_leave())) {net_close(); unapi_fim(); return;}
            if(key==2) chat_window();
#else
            if(menu()==2) chat_window();
#endif
            draw_board();
            continue;
        }
        if(key==9) {chat_window(); draw_board(); continue;}
        if(key==8 && entry_len) entry[--entry_len]=0;
        else if(key==13 && (entry_len || room_entry)) {
            if(!entry_len) strcpy(entry,"MSX");
            strcpy(command,room_entry?"pchess join ":"pchess move ");
            if(room_entry==2) strcpy(command,"pchess irc ");
            strcat(command,entry);
#ifdef MSXDOS
            /* Se o rádio estava desligado, a UNAPI prende o MSX por até 10 s. */
            if(room_entry) {strcpy(status,"CONNECTING..."); draw_panel();}
#endif
            if(exchange(command)) {
                if(room_entry) {online=1; chat_rows=0;}
                room_entry=0; entry_len=0; entry[0]=0; selected_x=255;
            } else if(room_entry) {
                /* A failed ROOM closes the prompt; the status line
                 * keeps the reason. A refused move stays to be corrected. */
                room_entry=0; entry_len=0; entry[0]=0; online=link_mode;
            }
        }
        else if(!entry_len && !room_entry && online && key>='1' && key<='3' &&
                !confirm_leave()) {}
        else if(!entry_len && !room_entry && key=='1') {
            online=0; selected_x=255;
            exchange("pchess new local");
        }
        else if(!entry_len && !room_entry && key=='2') {
            room_entry=1; strcpy(status,"ROOM NAME (RETURN: MSX)");
        }
        else if(!entry_len && !room_entry && key=='3') {
            room_entry=2; strcpy(status,"INTERNET ROOM NAME (RETURN: MSX)");
        }
        else if(key==0x1e && cursor_y) cursor_y--;
        else if (key == 0x1f && cursor_y < 7) cursor_y++;
        else if (key == 0x1d && cursor_x) cursor_x--;
        else if (key == 0x1c && cursor_x < 7) cursor_x++;
        else if (key == ' ' || key == 13) {
            if (SQ(cursor_y,cursor_x) &&
                is_white(SQ(cursor_y,cursor_x)) == white_turn) {
                selected_x = cursor_x;
                selected_y = cursor_y;
            } else make_move();
        } else if(key>=33 && key<=126 && entry_len<16) {
            entry[entry_len++]=key; entry[entry_len]=0;
        }
        draw_board();
        arrow_done();
    }
}
