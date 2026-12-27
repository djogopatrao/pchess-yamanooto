/*
 * Sala pela internet: um canal de IRC, com o protocolo do PChess do MSXPi
 * (documents/PCHESS-IRC.md do MSXPi), que assim joga com este. Incluído por
 * sala.c, que tem as regras da partida. Aqui fica o que é igual nas duas versões;
 * a conexão é de irc_tcp.c, em MSX-DOS, ou do Pico, por irc_cartucho.c.
 *
 * No canal #pchess-<sala> passam o PCH1 ROOM HELLO e HERE e a conversa de antes
 * da partida; convite, lances e o resto vão em particular ao par. O IRC entrega em
 * ordem, mas não avisa se o outro não recebeu: o lance é repetido até o ACK.
 */

#define IRC_SERVIDOR "irc.libera.chat"

#define I_FECHADO 0
#define I_LIGANDO 1             /* nome do servidor e conexão; no cartucho, até entrar */
#define I_REGISTRO 2            /* apelido e entrada no canal */
#define I_PRONTO 3

#define I_CONVITE  SECONDS(30)  /* convite sem resposta */

static struct {
    uint8_t net,fase,tentativas;
    uint8_t caido;              /* cartucho: já esteve na sala e o Pico está voltando */
    uint16_t t_leu,t_fase,t_lance;
    char canal[25];             /* #pchess- e a sala */
} irc;

static void irc_falar(const char *alvo,const char *text);
static void irc_fechar(void);

static uint8_t dobrar(char c) {
    if(c>='A' && c<=']') return (uint8_t)c+32;     /* no IRC, [ \ ] são { | } maiúsculos */
    return c=='^'?'~':(uint8_t)c;
}
/* Compara apelidos ou canais como o servidor: sem diferença de maiúsculas. */
static int8_t comparar(const char *a,const char *b) {
    uint8_t x,y;
    do { x=dobrar(*a++); y=dobrar(*b++); } while(x==y && x);
    return x<y?-1:x>y;
}

static uint8_t irc_say(char destino,const char *text) {
    if(!strncmp(text,"PCH1 MOVE",9)) {
        strcpy(sala.fila[0],text);      /* a fila não é usada aqui: guarda o lance */
        irc.t_lance=JIFFY; irc.tentativas=0;
        if(irc.caido) return 1;         /* vai quando a conexão voltar */
    }
    if(irc.net!=I_PRONTO) { fail="NOT CONNECTED"; return 0; }
    irc_falar(destino=='P'?sala.peer:irc.canal,text);
    return 1;
}

static void irc_falhou(const char *motivo) {
    irc_fechar();
    sala.calado=0; sala.has_pending=0; sala.phase=PH_ERROR;
    set_status(motivo);
}

/* O par saiu ou não respondeu; procura outro na sala, sem mudar o aviso. */
static void irc_perdeu(const char *motivo) {
    perder_par(motivo);
    sala.net=NET_OFF; sala.announce=1;
}

static void irc_calado(uint8_t sim) {
    if(sala.calado!=sim) { sala.calado=sim; sala.mudou=1; }
}

/* Um de nós voltou de uma queda: o fim da partida pode ter se perdido. */
static void irc_repor(void) {
    if(sala.phase!=PH_PLAYING) return;
    if(sala.result==1 && sala.draw_offer==2) say_match("DRAW");
    else if(sala.result==(sala.side?2:3)) say_match("RESIGN");
}

static void irc_entrou(const char *quem) {
    if(comparar(quem,sala.peer)) return;
    irc_calado(0);
    irc_repor();
}

/* motivo: o do servidor, se a pessoa saiu dele; 0, se só do canal. */
static void irc_saiu(const char *quem,const char *motivo) {
    if(comparar(quem,sala.peer) || sala.phase==PH_LOBBY) return;
    /* Se a conexão dele caiu, pode voltar: o cartucho e o servidor do MSXPi tentam. */
    if(motivo && strncmp(motivo,"Quit",4) && strncmp(motivo,"Client Quit",11) &&
       sala.phase==PH_PLAYING) { if(!game_over_now()) irc_calado(1); }
    else irc_perdeu("OPPONENT LEFT THE ROOM");
}

/* O destino de uma mensagem não existe. */
static void irc_ausente(const char *quem) {
    if(comparar(quem,sala.peer)) return;
    if(sala.phase==PH_PLAYING) { if(!game_over_now()) irc_calado(1); }
    else if(!is_free()) irc_perdeu("OPPONENT LEFT THE ROOM");
}

/* O servidor recusou a entrada; numero é a resposta dele, com 3 algarismos. */
static void irc_recusou(const char *numero) {
    if(!strcmp(numero,"477")) { irc_falhou("SERVER REQUIRES AN IRC ACCOUNT"); return; }
    strcpy(msg,"IRC ERROR "); strcat(msg,numero); msg[13]=0;
    irc_falhou(msg);
}

static void irc_ouvir(const char *quem,const char *alvo,char *text) {
    uint8_t particular=!comparar(alvo,sala.nick),par=!comparar(quem,sala.peer);
    if((!particular && comparar(alvo,irc.canal)) || *text==1 || !*quem || strlen(quem)>16 || !comparar(quem,sala.nick)) return;
    if(par) irc_calado(0);
    if(strncmp(text,"PCH1 ",5)) {
        if(!particular || par) chat_in(quem,text,particular);
        return;
    }
    if(!particular) {
        uint8_t ola=!strcmp(text+5,"ROOM HELLO");
        if(!ola && strcmp(text+5,"ROOM HERE")) return;
        /* Quem está numa partida não diz HELLO: o par recomeçou. */
        if(ola && par && sala.phase==PH_PLAYING && !game_over_now()) irc_perdeu("OPPONENT RESTARTED");
        if(!is_free()) {
            if(ola && !par) irc_falar(quem,"PCH1 ROOM BUSY");
            return;
        }
        if(ola) irc_say('S',"PCH1 ROOM HERE");
        if(comparar(sala.nick,quem)<0) { strcpy(sala.peer,quem); convidar(); }
    } else if(!strcmp(text+5,"ROOM BUSY")) {
        if(!is_free() && !(par && sala.phase==PH_OFFERED)) return;
        sala.phase=PH_LOBBY;
        sala_status(" IS FULL - WAITING");
    } else if(!strncmp(text+5,"OFFER ",6)) {
        if(is_free()) { strcpy(sala.peer,quem); peer_receive('P',text); }
        else if(!par) irc_falar(quem,"PCH1 ROOM BUSY");
    } else if(par) peer_receive('P',text);
}

/* Prazos e repetições, com a conexão pronta. */
static void irc_regras(uint16_t t) {
    if(sala.phase!=irc.fase) { irc.fase=sala.phase; irc.t_fase=t; }
    if((sala.phase==PH_OFFERED || sala.phase==PH_ACCEPTED) && (uint16_t)(t-irc.t_fase)>=I_CONVITE)
        irc_perdeu("OPPONENT DID NOT ANSWER");
    if(sala.result) sala.has_pending=0;
    if(sala.has_pending && (uint16_t)(t-irc.t_lance)>=(irc.tentativas<3?SECONDS(5):SECONDS(15))) {
        irc.t_lance=t;
        if(irc.tentativas<3) irc.tentativas++; else irc_calado(1);
        irc_falar(sala.peer,sala.fila[0]);
    }
    if(sala.announce) { sala.announce=0; if(is_free()) irc_say('S',"PCH1 ROOM HELLO"); }
}

static void irc_canal(void) {
    char *c; const char *s;
    memset(&irc,0,sizeof(irc));
    strcpy(irc.canal,"#pchess-");
    for(c=irc.canal+8,s=sala.room;*s;) *c++=(char)dobrar(*s++);
}

#ifdef MSXDOS
#include "irc_tcp.c"
#else
#include "irc_cartucho.c"
#endif
