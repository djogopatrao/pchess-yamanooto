/*
 * Sala na rede local, pelas portas do firmware yamanooto-rede. Substitui o
 * pchess_tcp.c do MSXPi (UNAPI e IRC); as mensagens PCH1 e as regras de quem
 * joga são as dele. Incluído por pchess.c e pelos ensaios no PC.
 *
 * O firmware dá UDP com um par por vez. Cada sala usa uma porta própria, tirada
 * do nome. Quem entra anuncia na rede local a cada segundo; o firmware fica
 * com o primeiro que ouvir. Sobre isso, um canal que entrega tudo, em ordem:
 * uma mensagem no ar por vez, repetida até a confirmação.
 *
 * Em MSX-DOS há também a sala pela internet, em irc.c, com as mesmas regras.
 *
 * Datagrama: 'P' 'X' versão tipo, sessão de quem envia (2), sessão do par (2,
 * 0 = ainda não sei), número da mensagem, última recebida, conteúdo.
 */

#define REDE_HA_BYTE 0x01
#define REDE_PAR     0x04
#define REDE_WIFI    0x08
#define REDE_OCUPADO 0x20
#define CMD_IDENTIFICAR 1
#define CMD_LIMPAR      2
#define CMD_CONECTAR    4
#define CMD_ENVIAR      5
#define CMD_DESCONECTAR 6
#define CMD_MEDIDAS     8
#define CMD_RELOGIO     9

#ifdef MSXDOS
#define SEM_REDE  "NO TCP/IP UNAPI FOUND"
#define SEM_PORTA "NO FREE UDP CONNECTION"
#else
#define SEM_REDE  "NO NETWORK CARTRIDGE"
#define SEM_PORTA "CARTRIDGE NOT ANSWERING"
#endif

#define SALA_VERSAO 1
#define T_OLA   1       /* conteúdo: nome da sala, 0, apelido, 0 */
#define T_DADO  2       /* conteúdo: 'S' (à sala) ou 'P' (ao par) e o texto */
#define T_SINAL 3       /* só confirma e mostra que continua ligado */
#define T_TCHAU 4
#define T_CHEIA 5       /* a quem procura: a sala já tem dois; conteúdo: nome da sala, 0 */
#define CABECALHO 10

#define SECONDS(n) ((uint16_t)((n)*60u))
#define REPETIR   20            /* jiffies até repetir uma mensagem */
#define CALADO    SECONDS(8)    /* sem ouvir o par: avisa */
#define DESISTIR  SECONDS(20)   /* fora de uma partida: procura outro */
#define AVISAR    SECONDS(10)   /* de quanto em quanto o cartucho avisa que a sala está cheia */
#define CHEIA     SECONDS(45)   /* sem novo aviso: não está mais */
#define CONFIRMAR SECONDS(5)    /* ouviu alguém, mas não fecharam a ligação */

static uint16_t rnd_state;
#ifdef __SDCC
static uint8_t rnd_r(void) __naked {
__asm
    ld a,r
    ret
__endasm;
}
#endif
static uint8_t rnd(void) {
    rnd_state=rnd_state*25173u+13849u+JIFFY+rnd_r();
    return (uint8_t)(rnd_state>>8);
}

static char *put_dec(char *out,uint16_t n) {
    out=put_number(out,n);
    *out=0;
    return out;
}

/* Um erro interrompe o comando com esta mensagem. */
static const char *fail;

/* ------------------------------------------------------------- partida */

#define MODE_LOCAL 0
#define MODE_SALA 1
#define MODE_IRC 2
static uint8_t link_mode;

static char hist[8][10];
static uint8_t hist_n;
static uint16_t ply;
/* LOCAL: 1 empate combinado; 2 brancas desistiram, 3 pretas. */
static uint8_t local_end;

static void history_add(const char *san) {
    if(hist_n==8) { memmove(hist[0],hist[1],sizeof(hist)-10); hist_n--; }
    strncpy(hist[hist_n],san,9); hist[hist_n][9]=0;
    hist_n++;
}

static void board_reset(void) {
    rules_reset();
    hist_n=0; ply=0; local_end=0;
}

/* Lê e joga um lance de quem está na vez; preenche san. */
static uint8_t play_text(const char *text,char *san,char *uci) {
    uint8_t from,to; char promo;
    if(!rules_parse(text,&from,&to,&promo)) { fail="ILLEGAL MOVE"; return 0; }
    make_san(from,to,promo,san);
    if(uci) {
        put_square(put_square(uci,from),to);
        uci[4]=promo?(char)(promo|32):0; uci[5]=0;
    }
    rules_play(from,to,promo);
    history_add(san);
    ply++;
    return 1;
}

/* sha256(FEN)[:16] da posição, calculado uma vez por posição. */
static char digest_cache[17];
static uint8_t digest_gen,digest_ok;
static void position_digest(char *out) {
    if(!digest_ok || digest_gen!=pos_gen) {
        char fen[96];
        make_fen(&pos,fen);
        sha_digest16(fen,digest_cache);
        digest_gen=pos_gen; digest_ok=1;
    }
    strcpy(out,digest_cache);
}

/* ---------------------------------------------------------------- sala */

#define PH_LOBBY 0
#define PH_OFFERED 1
#define PH_ACCEPTED 2
#define PH_PLAYING 3
#define PH_ERROR 4

#define NET_OFF 0
#define NET_PROCURA 1           /* anunciando, sem par */
#define NET_OUVIU 2             /* sei quem é; falta ele saber de mim */
#define NET_LIGADA 3

#define FILA_N 5
#define FILA_TEXTO 104          /* destino, 101 de conversa e o 0 */

static struct {
    uint8_t net,phase,side,draw_offer,result,has_pending,announce,mudou,calado,alheio,cheia,par_avisa,aviso;
    uint16_t sid,par_sid,velho_sid;
    uint16_t t_anuncio,t_envio,t_ouvi,t_dado,t_alheio,t_inicio,t_cheia,t_aviso,t_velho;
    uint8_t tx_seq,rx_seq,enviado,fila_n;
    char nick[17],peer[17],match[17],room[17];
    char status[48],last_move[80];
    char fila[FILA_N][FILA_TEXTO];
} sala;
/* draw_offer: 0 nenhum, 1 eu, 2 o par. result: 0 nenhum, 1 empate, 2 brancas
 * desistiram, 3 pretas desistiram. side: 1 brancas. par_avisa: o par responde
 * sozinho a quem procura. aviso: passo de avisar_cheia(). */

static uint8_t rx[256];
static char msg[80];            /* a mensagem PCH1 em montagem, uma por vez */

static void set_status(const char *s) {
    strncpy(sala.status,s,47); sala.status[47]=0; sala.mudou=1;
}

static void sala_status(const char *fim) {
    strcpy(sala.status,"ROOM "); strcat(sala.status,sala.room); strcat(sala.status,fim);
    sala.mudou=1;
}

#ifdef MSXDOS
static uint8_t irc_say(char destino,const char *text);
#endif
/* Põe uma mensagem na fila; à sala ('S') ou ao par ('P'). */
static uint8_t say(char destino,const char *text) {
    char *f;
#ifdef MSXDOS
    if(link_mode==MODE_IRC) return irc_say(destino,text);
#endif
    if(sala.net!=NET_LIGADA) { fail="NO OPPONENT YET"; return 0; }
    if(sala.fila_n==FILA_N) { fail="NETWORK BUSY - TRY AGAIN"; return 0; }
    f=sala.fila[sala.fila_n++];
    f[0]=destino;
    strncpy(f+1,text,FILA_TEXTO-2); f[FILA_TEXTO-1]=0;
    return 1;
}
static uint8_t say_match(const char *verbo) {
    strcpy(msg,"PCH1 "); strcat(msg,verbo); strcat(msg," "); strcat(msg,sala.match);
    return say('P',msg);
}

/* "pchess say TEXTO". O texto é limpo no lugar; sobra lugar para o espaço que
 * evita confundir a conversa com uma mensagem do jogo. */
static void chat_say(char *text) {
    chat_clean(text);
    if(!*text) { fail="NOTHING TO SAY"; return; }
    if(!strncmp(text,"PCH1",4)) { memmove(text+1,text,strlen(text)+1); text[0]=' '; }
    say(sala.phase==PH_PLAYING?'P':'S',text);
}

static uint8_t game_over_now(void) {
    return sala.result || rules_outcome();
}
static uint8_t is_free(void) {
    return sala.phase==PH_LOBBY || sala.phase==PH_ERROR ||
           (sala.phase==PH_PLAYING && game_over_now());
}

static void new_match(void) {
    board_reset();
    sala.has_pending=0; sala.last_move[0]=0;
    sala.draw_offer=0; sala.result=0; sala.mudou=1;
}

static void turn_status(void) {
    char *s=sala.status;
    strcpy(s,"YOU ARE "); strcat(s,sala.side?"WHITE":"BLACK");
    if(pos.white==sala.side) strcat(s," - YOUR MOVE");
    else { strcat(s," - "); strcat(s,sala.peer); strcat(s," MOVES"); }
    sala.mudou=1;
}

/* Convida o par; quem convida fica com as brancas. */
static void convidar(void) {
    uint8_t i;
    new_match();
    sala.side=1;
    for(i=0;i<16;i++) sala.match[i]="0123456789abcdef"[rnd()&15];
    sala.match[16]=0;
    if(say_match("OFFER")) sala.phase=PH_OFFERED;
}
/* O apelido menor convida. */
static void room_pair(void) {
    if(is_free() && strcmp(sala.nick,sala.peer)<0) convidar();
}

static uint8_t announce_room(void) {
    if(!is_free()) { fail="ALREADY IN A MATCH"; return 0; }
    if(!say('S',"PCH1 ROOM HELLO")) return 0;
    sala_status(" - WAITING");
    return 1;
}

/* PCH1 MOVE <partida> <lance> <uci> <antes> <depois> */
static void peer_move(const char *text) {
    char before[17],after[17],san[12],uci[6];
    if(sala.phase!=PH_PLAYING || sala.has_pending) { fail="WAITING FOR OPPONENT"; return; }
    if(game_over_now()) { fail="GAME OVER"; return; }
    if(pos.white!=sala.side) { fail="OPPONENT'S TURN"; return; }
    if(sala.fila_n==FILA_N) { fail="NETWORK BUSY - TRY AGAIN"; return; }
    position_digest(before);
    if(!play_text(text,san,uci)) return;
    position_digest(after);
    strcpy(msg,"PCH1 MOVE "); strcat(msg,sala.match); strcat(msg," ");
    put_dec(msg+strlen(msg),ply); strcat(msg," "); strcat(msg,uci); strcat(msg," ");
    strcat(msg,before); strcat(msg," "); strcat(msg,after);
    say('P',msg);
    if(sala.draw_offer==2) sala.draw_offer=0;
    sala.has_pending=1;
    set_status("SENDING MOVE");
}

static void peer_draw(void) {
    if(sala.phase!=PH_PLAYING) { fail="NO GAME IN PROGRESS"; return; }
    if(game_over_now()) { fail="GAME OVER"; return; }
    if(sala.draw_offer!=2 && (pos.white!=sala.side || sala.has_pending)) {
        fail="OFFER A DRAW ON YOUR MOVE"; return;
    }
    if(!say_match("DRAW")) return;
    if(sala.draw_offer==2) sala.result=1;
    else { sala.draw_offer=1; set_status("DRAW OFFERED"); }
}

static void peer_resign(void) {
    if(sala.phase!=PH_PLAYING) { fail="NO GAME IN PROGRESS"; return; }
    if(game_over_now()) { fail="GAME OVER"; return; }
    if(!say_match("RESIGN")) return;
    sala.result=sala.side?2:3;
}

static uint8_t is_hex16(const char *s) {
    uint8_t n=0;
    for(;*s;s++,n++) if(!((*s>='0' && *s<='9') || (*s>='a' && *s<='f'))) return 0;
    return n==16;
}

static void chat_in(const char *quem,char *text,uint8_t particular) {
    char prefix[16];
    uint8_t i,before=chat_new;
    chat_clean(text);
    if(!*text) return;
    for(i=0;i<12 && quem[i];i++) prefix[i]=quem[i];
    prefix[i++]=':'; prefix[i++]=' '; prefix[i]=0;
    chat_add(prefix,text,particular);
    i=(uint8_t)(chat_new-before);
    chat_unread=(uint16_t)chat_unread+i>255?255:chat_unread+i;
    sala.mudou=1;
}

static void ack_move(const char *lance,const char *digest) {
    strcpy(msg,"PCH1 ACK "); strcat(msg,sala.match); strcat(msg," "); strcat(msg,lance);
    strcat(msg," "); strcat(msg,digest); say('P',msg);
}

static void sync_error(const char *s) { set_status(s); sala.phase=PH_ERROR; }

/* Uma mensagem PCH1 do par; destino 'S' ou 'P'. */
static void peer_receive(char destino,char *text) {
    char *f[8]; uint8_t n=0; char *p=text;
    static char copy[80];
    strncpy(copy,text,79); copy[79]=0;
    while(n<8) {
        while(*p==' ') p++;
        if(!*p) break;
        f[n++]=p;
        while(*p && *p!=' ') p++;
        if(*p) *p++=0;
    }
    if(n!=3 && n!=5 && n!=7) return;
    if(destino=='S') {
        if(n==3 && !strcmp(f[1],"ROOM")) {
            if(!strcmp(f[2],"HELLO") && is_free()) say('S',"PCH1 ROOM HERE");
            room_pair();
        }
        return;
    }
    if(!strcmp(f[1],"OFFER") && n==3 && is_hex16(f[2])) {
        if(!is_free()) return;
        new_match();
        strcpy(sala.match,f[2]);
        sala.side=0; sala.phase=PH_ACCEPTED;
        say_match("ACCEPT");
        return;
    }
    if(strcmp(f[2],sala.match)) return;
    if(!strcmp(f[1],"ACCEPT") && n==3 && sala.phase==PH_OFFERED) {
        sala.phase=PH_PLAYING; turn_status();
        say_match("READY");
    } else if(!strcmp(f[1],"READY") && n==3 && sala.phase==PH_ACCEPTED) {
        sala.phase=PH_PLAYING; turn_status();
    } else if(!strcmp(f[1],"MOVE") && n==7 && sala.phase==PH_PLAYING) {
        char digest[17],san[12],expect[6];
        if(!strcmp(copy,sala.last_move)) { ack_move(f[3],f[6]); return; }
        if(sala.result || pos.white==sala.side) return;
        put_dec(expect,ply+1);
        position_digest(digest);
        if(strcmp(f[3],expect) || strcmp(f[5],digest)) {
            if(!sala.has_pending) sync_error("OUT OF SYNC");
            return;
        }
        sala.has_pending=0;     /* parte do meu lance: chegou, mesmo sem o ACK */
        n=(uint8_t)strlen(f[4]);
        if(n<4 || n>5 || !play_text(f[4],san,0)) { fail=0; sync_error("BAD MOVE RECEIVED"); return; }
        position_digest(digest);
        if(strcmp(digest,f[6])) { sync_error("BAD POSITION"); return; }
        strcpy(sala.last_move,copy);
        if(sala.draw_offer==1) sala.draw_offer=0;
        ack_move(f[3],f[6]);
        turn_status();
    } else if(!strcmp(f[1],"DRAW") && n==3 && sala.phase==PH_PLAYING && !sala.result) {
        if(sala.draw_offer==1) { sala.result=1; sala.mudou=1; }
        else { sala.draw_offer=2; set_status("OPPONENT OFFERS DRAW - ESC MENU"); }
    } else if(!strcmp(f[1],"RESIGN") && n==3 && sala.phase==PH_PLAYING && !sala.result) {
        sala.result=sala.side?3:2; sala.mudou=1;
    } else if(!strcmp(f[1],"ACK") && n==5 && sala.has_pending) {
        char digest[17],count[6];
        put_dec(count,ply);
        position_digest(digest);
        if(!strcmp(f[3],count) && !strcmp(f[4],digest)) { sala.has_pending=0; turn_status(); }
    }
}

/* --------------------------------------------------------------- canal */

/* Espera o Pico atender o comando; 0 se demorar demais. */
static uint8_t rede_livre(void) {
    uint16_t n=30000;
    while(rede_estado()&REDE_OCUPADO) if(!--n) return 0;
    return 1;
}

static uint8_t rede_existe(void) {
    uint8_t v[4],i;
    rede_comando(CMD_IDENTIFICAR);
    for(i=0;i<4;i++) v[i]=rede_ler();
    return v[0]=='P' && v[1]=='V' && v[2]=='N' && v[3]>=2 && v[3]!=0xFF;
}

/* Abre a porta da sala, só para este IP; 255.255.255.255 = o primeiro que ouvir. */
static uint8_t rede_conectar(const uint8_t *ip) {
    uint16_t porta=5381; uint8_t i; const char *p;
    for(p=sala.room;*p;p++) porta=porta*33+(uint8_t)*p;
    porta=45000u+(porta&0x3FFF);
    rede_comando(CMD_LIMPAR);
    if(!rede_livre()) return 0;
    for(i=0;i<4;i++) rede_escrever(ip[i]);
    for(i=0;i<2;i++) { rede_escrever((uint8_t)porta); rede_escrever((uint8_t)(porta>>8)); }
    rede_comando(CMD_CONECTAR);
#ifdef MSXDOS
    if(u_erro==E_SEM_CONEXAO || u_erro==E_PORTA_EM_USO) return 0;
#endif
    return rede_livre();
}

static const uint8_t TODOS[4]={255,255,255,255};
/* Volta a ouvir qualquer um da rede local. */
static uint8_t rede_abrir(void) {
    uint8_t ok=rede_conectar(TODOS);
    sala.net=NET_PROCURA; sala.alheio=0; sala.aviso=0;
    sala.t_anuncio=JIFFY-SECONDS(1);
    return ok;
}

static void nova_sessao(void) {
    uint16_t velha=sala.sid;
    do sala.sid=((uint16_t)rnd()<<8)|rnd(); while(!sala.sid || sala.sid==velha);
}

static void enviar(uint8_t tipo) {
    const char *p; uint8_t n;
    rede_escrever('P'); rede_escrever('X'); rede_escrever(SALA_VERSAO); rede_escrever(tipo);
    rede_escrever((uint8_t)sala.sid); rede_escrever((uint8_t)(sala.sid>>8));
    n=sala.net>=NET_OUVIU;
    rede_escrever(n?(uint8_t)sala.par_sid:0); rede_escrever(n?(uint8_t)(sala.par_sid>>8):0);
    rede_escrever(sala.tx_seq); rede_escrever(sala.rx_seq);
    if(tipo==T_OLA || tipo==T_CHEIA) {
        p=sala.room; do rede_escrever((uint8_t)*p); while(*p++);
    }
    if(tipo==T_OLA) {
        p=sala.nick; do rede_escrever((uint8_t)*p); while(*p++);
    } else if(tipo==T_DADO)
        for(p=sala.fila[0];*p;p++) rede_escrever((uint8_t)*p);
#ifdef MSXDOS
    else if(tipo==T_SINAL) rede_escrever('R');      /* eu respondo a quem procura */
#endif
    rede_comando(CMD_ENVIAR);
    sala.t_envio=JIFFY;
}

#ifdef MSXDOS
/* unapi.c recebeu um pacote de quem não é o par, e põe o remetente como destino. */
static void ouvir_outro(const uint8_t *d,uint8_t n) {
    uint16_t t=sala.t_envio;
    if(sala.net!=NET_LIGADA || n<=CABECALHO+strlen(sala.room) || d[0]!='P' || d[1]!='X' ||
       d[2]!=SALA_VERSAO || d[3]!=T_OLA || strcmp((const char *)d+CABECALHO,sala.room)) return;
    enviar(T_CHEIA);
    sala.t_envio=t;                     /* não foi ao par, que espera o sinal */
}
static uint8_t avisar_cheia(uint8_t e) { (void)e; return 0; }
#else
/* O cartucho só ouve o par. Entre dois cartuchos, um deles, de vez em quando e com
 * a rede parada, fala com todos e volta ao par: menos de 1 s, e o que se perder é
 * repetido. Devolve 1 enquanto isso. */
static uint8_t avisar_cheia(uint8_t e) {
    static uint8_t ip[4];
    uint8_t i;
    if(!sala.aviso) {
        if(sala.net!=NET_LIGADA || sala.par_avisa || sala.sid>sala.par_sid ||
           sala.fila_n || sala.calado || (uint16_t)(JIFFY-sala.t_aviso)<AVISAR) return 0;
        rede_comando(CMD_MEDIDAS);
        rede_ler();
        for(i=0;i<4;i++) ip[i]=rede_ler();
        for(i=0;i<12;i++) rede_ler();
        sala.t_aviso=JIFFY;
        if(ip[0]==255 || !ip[0]) return 0;
        rede_conectar(TODOS);
        sala.aviso=1;
    } else if(sala.aviso==1) {
        if(e&REDE_PAR) { enviar(T_CHEIA); sala.aviso=2; sala.t_aviso=JIFFY; }
        else if((uint16_t)(JIFFY-sala.t_aviso)>=SECONDS(2)) sala.aviso=2;
    } else if(sala.aviso==2) {
        if((uint16_t)(JIFFY-sala.t_aviso)>=6) { rede_conectar(ip); sala.aviso=3; sala.t_aviso=JIFFY; }
    } else if((e&REDE_PAR) || (uint16_t)(JIFFY-sala.t_aviso)>=SECONDS(2)) {
        sala.aviso=0; sala.t_aviso=JIFFY;
        return 0;
    }
    return 1;
}
#endif

/* Esquece o par. A partida em andamento acaba. */
static void perder_par(const char *motivo) {
    sala.velho_sid=sala.par_sid; sala.t_velho=JIFFY;
    sala.phase=PH_LOBBY; sala.peer[0]=0; sala.match[0]=0;
    sala.fila_n=0; sala.has_pending=0; sala.calado=0; sala.announce=0;
    sala.draw_offer=0; sala.result=0;
    sala.net=NET_PROCURA;
    set_status(motivo);
}

static void novo_apelido(void) {
    uint8_t i;
    strcpy(sala.nick,"MSX");
    for(i=3;i<7;i++) sala.nick[i]="0123456789ABCDEF"[rnd()&15];
}

#ifdef MSXDOS
#include "irc.c"
#endif

/* O par ficou sabendo de mim: a ligação está pronta. */
static void confirmar(void) {
    if(sala.net!=NET_OUVIU) return;
    sala.net=NET_LIGADA; sala.announce=1; sala.t_aviso=JIFFY;
}

/* Apelidos iguais: o de sessão maior ganha um "2" no fim, nos dois lados. */
static void separar_apelidos(void) {
    char *n;
    if(strcmp(sala.nick,sala.peer)) return;
    n=sala.sid>sala.par_sid?sala.nick:sala.peer;
    n[15]=0; strcat(n,"2");
}

static void ouvir_ola(uint16_t sid,uint16_t psid,uint8_t n) {
    char *room=(char *)rx+CABECALHO,*nick; uint8_t i;
    rx[n]=0; nick=room+strlen(room)+1;
    if((uint8_t *)nick>=rx+n || strcmp(room,sala.room)) { sala.alheio=1; return; }
    if(!*nick || strlen(nick)>16) return;
    for(i=0;nick[i];i++) if(!((nick[i]>='A' && nick[i]<='Z') || (nick[i]>='0' && nick[i]<='9'))) return;
    if(!sid || sid==sala.velho_sid) { sala.alheio=1; return; }
    if(sid==sala.sid) {
        /* Eu mesmo, ou alguém que sorteou a mesma sessão: aí sorteio outra. */
        if(sala.net==NET_PROCURA && strcmp(nick,sala.nick)) nova_sessao();
        sala.alheio=1;
        return;
    }
    if(sala.net>=NET_OUVIU && sid!=sala.par_sid) perder_par("OPPONENT RESTARTED");
    if(sala.net==NET_PROCURA) {
        sala.par_sid=sid; strcpy(sala.peer,nick);
        separar_apelidos();
        sala.tx_seq=1; sala.rx_seq=0; sala.enviado=0; sala.fila_n=0;
        sala.cheia=0; sala.par_avisa=0;
        sala.net=NET_OUVIU; sala.t_inicio=JIFFY;
    }
    sala.t_ouvi=JIFFY;
    if(psid==sala.sid) confirmar(); else enviar(T_OLA);
}

static void ouvir(uint8_t n) {
    uint16_t sid,psid;
    if(n<CABECALHO || rx[0]!='P' || rx[1]!='X' || rx[2]!=SALA_VERSAO) { sala.alheio=1; return; }
    sid=rx[4]|((uint16_t)rx[5]<<8); psid=rx[6]|((uint16_t)rx[7]<<8);
    if(rx[3]==T_OLA) { ouvir_ola(sid,psid,n); return; }
    if(sid==sala.sid) {
        /* De alguém da sala que sorteou a mesma sessão. */
        if(sala.net==NET_PROCURA) { nova_sessao(); sala.alheio=1; }
        return;
    }
    if(rx[3]==T_CHEIA && sala.net==NET_PROCURA) {
        rx[n]=0;
        if(!strcmp((char *)rx+CABECALHO,sala.room)) {
            if(!sala.cheia) sala_status(" IS FULL - WAITING");
            sala.cheia=1; sala.t_cheia=JIFFY;
        }
    }
    if(sala.net<NET_OUVIU || sid!=sala.par_sid || psid!=sala.sid) { sala.alheio=1; return; }
    sala.t_ouvi=JIFFY;
    confirmar();
    if(rx[3]==T_SINAL && n>CABECALHO && rx[10]=='R') sala.par_avisa=1;
    if(sala.fila_n && sala.enviado && rx[9]==sala.tx_seq) {
        sala.tx_seq++; sala.enviado=0;
        if(--sala.fila_n) memmove(sala.fila[0],sala.fila[1],(uint16_t)sala.fila_n*FILA_TEXTO);
    }
    if(rx[3]==T_TCHAU) {
        perder_par("OPPONENT LEFT THE ROOM");
        nova_sessao(); rede_abrir();
    } else if(rx[3]==T_DADO && n>CABECALHO+1) {
        uint8_t nova=rx[8]==(uint8_t)(sala.rx_seq+1);
        if(nova) sala.rx_seq=rx[8];
        enviar(T_SINAL);
        if(nova) {
            char *t=(char *)rx+CABECALHO;
            rx[n]=0;
            if(strncmp(t+1,"PCH1 ",5)) chat_in(sala.peer,t+1,sala.phase==PH_PLAYING); else peer_receive(*t,t+1);
        }
    }
}

static void net_close(void) {
#ifdef MSXDOS
    irc_fechar();
#endif
    if(sala.net==NET_OFF) return;
    while(sala.aviso) avisar_cheia(rede_estado());
    /* Repete por 1 s: o par pode estar no meio de avisar_cheia(), sem ouvir. A
     * última pausa é porque o DESCONECTAR joga fora o que ainda não saiu. */
    { uint8_t i; uint16_t t;
      for(i=0;i<4;i++) {
        if(sala.net==NET_LIGADA) enviar(T_TCHAU); else i=3;
        t=JIFFY; while((uint16_t)(JIFFY-t)<(i<3?20:6)) ;
      }
    }
    rede_comando(CMD_DESCONECTAR); rede_livre();
    sala.net=NET_OFF;
}

/* Atende a rede; chamada o tempo todo, inclusive à espera de uma tecla. */
static void net_poll(void) {
    uint8_t e,n,i,voltas=0; uint16_t t;
#ifdef MSXDOS
    if(link_mode==MODE_IRC) { irc_poll(); return; }
#endif
    if(sala.net==NET_OFF) return;
    e=rede_estado();
    while((e&REDE_HA_BYTE) && voltas++<4) {
        n=rede_ler(); i=0;
        while(i<n) rx[i++]=rede_ler();
        if(!sala.aviso) ouvir(n);           /* no aviso, pode ser de qualquer um */
        e=rede_estado();
    }
    if(avisar_cheia(e)) return;
    t=JIFFY;
    /* Os pacotes atrasados de quem saiu já passaram; outro pode ter a mesma sessão. */
    if(sala.velho_sid && (uint16_t)(t-sala.t_velho)>=SECONDS(5)) sala.velho_sid=0;
    if(sala.cheia && sala.net==NET_PROCURA && (uint16_t)(t-sala.t_cheia)>=CHEIA) {
        sala.cheia=0; sala_status(" - SEARCHING");
    }
    if(!(e&REDE_WIFI)) {
        if(sala.net==NET_PROCURA && sala.status[0]!='W') set_status("WAITING FOR WIFI");
    } else if(sala.net==NET_PROCURA && sala.status[0]=='W') sala_status(" - SEARCHING");
    if(sala.net==NET_LIGADA) {
        i=(uint16_t)(t-sala.t_ouvi)>=CALADO;
        if(i!=sala.calado) { sala.calado=i; sala.mudou=1; }
        if((uint16_t)(t-sala.t_ouvi)>=SECONDS(600)) sala.t_ouvi=t-SECONDS(600);
    }
    if(!(e&REDE_PAR)) return;
    if(sala.net<=NET_OUVIU && (uint16_t)(t-sala.t_anuncio)>=SECONDS(1)) {
        sala.t_anuncio=t-(rnd()&15);
        enviar(T_OLA);
    }
    /* O firmware só ouve um: se não era alguém desta sala, procura de novo. */
    if(sala.net==NET_PROCURA) {
        if(!sala.alheio) sala.t_alheio=t;
        else if((uint16_t)(t-sala.t_alheio)>=SECONDS(2)) rede_abrir();
        return;
    }
    if(sala.net==NET_OUVIU) {
        if((uint16_t)(t-sala.t_inicio)>=CONFIRMAR+(sala.sid&127)) { sala.peer[0]=0; rede_abrir(); }
        return;
    }
    if(sala.announce) { sala.announce=0; announce_room(); fail=0; }
    if(sala.fila_n && (!sala.enviado || (uint16_t)(t-sala.t_dado)>=REPETIR)) {
        enviar(T_DADO); sala.enviado=1; sala.t_dado=t;
    } else if((uint16_t)(t-sala.t_envio)>=SECONDS(1)) enviar(T_SINAL);
    if((uint16_t)(t-sala.t_ouvi)>=DESISTIR && is_free()) {
        perder_par("OPPONENT LEFT THE ROOM");
        sala.velho_sid=0;       /* se ele voltar, é com a mesma sessão */
        nova_sessao(); rede_abrir();
    }
}

/* modo: MODE_SALA ou MODE_IRC. */
static void net_start(const char *room,uint8_t modo) {
    uint8_t i;
    net_close();
    memset(&sala,0,sizeof(sala));
    strcpy(sala.room,room);
    if(!rede_existe()) { fail=SEM_REDE; return; }
    /* Dois MSX iguais, ligados juntos, sorteariam o mesmo: usa o relógio do Pico. */
    rede_comando(CMD_RELOGIO);
    for(i=0;i<4;i++) rnd_state=rnd_state*251+rede_ler();
    novo_apelido();
#ifdef MSXDOS
    if(modo==MODE_IRC) { irc_abrir(); return; }
#else
    (void)modo;
#endif
    nova_sessao();
    if(!rede_abrir()) { fail=SEM_PORTA; sala.net=NET_OFF; return; }
    sala_status(" - SEARCHING");
}

/* ------------------------------------------------------------- pacotes */

static void packet_status(const char *s) {
    uint8_t n=(uint8_t)strlen(s);
    if(n>47) n=47;
    memcpy(reply+72,s,n);
}

static void build_packet(void) {
    uint8_t i,outcome=rules_outcome(),over,end;
    const char *s;
    for(i=0;i<64;i++) reply[8+i]=pos.sq[i]?pos.sq[i]:'.';
    end=link_mode==MODE_LOCAL?local_end:sala.result;
    s=link_mode==MODE_LOCAL?(pos.white?"WHITE TURN":"BLACK TURN"):sala.status;
    if(outcome) s=outcome==3?"DRAW":outcome==1?"WHITE WINS":"BLACK WINS";
    else if(end) s=end==1?"DRAW AGREED":end==2?"WHITE RESIGNED - BLACK WINS":"BLACK RESIGNED - WHITE WINS";
    else if(in_check(&pos) && (link_mode==MODE_LOCAL ||
            (sala.phase==PH_PLAYING && !sala.has_pending && sala.draw_offer!=2)))
        s=pos.white?"WHITE CHECK":"BLACK CHECK";
    over=outcome || end;
    if(link_mode) {
        if(sala.phase==PH_ERROR || sala.phase==PH_LOBBY) s=sala.status;
        if(sala.calado) s="OPPONENT NOT RESPONDING";
        reply[242]=sala.phase==PH_PLAYING;
        reply[6]=!sala.side;
        strncpy((char *)reply+243,sala.peer,12);
    }
    reply[4]=1; reply[5]=pos.white; reply[7]=over;
    packet_status(s);
    for(i=0;i<hist_n;i++) memcpy(reply+120+i*10,hist[i],strlen(hist[i]));
    reply[240]=hist_n; reply[241]=ply>255?255:(uint8_t)ply;
    reply[255]=chat_unread;
}

/* cmd é "pchess ...", como no servidor do MSXPi; a resposta fica em reply. */
static uint8_t local_exchange(const char *cmd) {
    static char args[24];
    char *verb,*arg;
    uint8_t modo,ligada;
    memset(reply,0,256);
    memcpy(reply,"PCH1",4);
    fail=0;
    strncpy(args,cmd+7,23); args[23]=0;
    verb=args; arg=strchr(args,' ');
    if(arg) *arg++=0; else arg="";
    net_poll();
    sala.mudou=0;
    /* Só aqui: com modo em uso antes, o SDCC 4.6 troca BC e DE no strncpy() acima. */
    modo=MODE_SALA; ligada=sala.net==NET_LIGADA;
#ifdef MSXDOS
    if(!strcmp(verb,"irc")) { verb="join"; modo=MODE_IRC; ligada=irc.net==I_PRONTO; }
#endif
    if(!strcmp(verb,"new")) {
        net_close(); link_mode=MODE_LOCAL; board_reset();
    } else if(!strcmp(verb,"join")) {
        char *p;
        for(p=arg;*p;p++) {
            if(*p>='a' && *p<='z') *p-=32;
            if(!((*p>='A' && *p<='Z') || (*p>='0' && *p<='9'))) break;
        }
        if(!*arg || *p || p-arg>16) fail="ROOM: 1-16 LETTERS OR DIGITS";
        else if(link_mode==modo && ligada && !strcmp(sala.room,arg)) announce_room();
        else { board_reset(); net_start(arg,modo); link_mode=fail?MODE_LOCAL:modo; }
    } else if(!strcmp(verb,"poll")) {
    } else if(!strcmp(verb,"say")) {
        if(link_mode==MODE_LOCAL) fail="NO ONE TO CHAT WITH"; else chat_say((char *)cmd+11);
    } else if(link_mode) {
        if(!strcmp(verb,"move")) peer_move(arg);
        else if(!strcmp(verb,"draw")) peer_draw();
        else if(!strcmp(verb,"resign")) peer_resign();
    } else if(local_end || rules_outcome()) fail="GAME OVER";
    else if(!strcmp(verb,"move")) { char san[12]; play_text(arg,san,0); }
    else if(!strcmp(verb,"draw")) local_end=1;
    else if(!strcmp(verb,"resign")) local_end=pos.white?2:3;
    if(fail) { packet_status(fail); return 0; }
    build_packet();
    return 1;
}
