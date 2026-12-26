/*
 * Sala pela internet: um canal de IRC, com o protocolo do PChess do MSXPi
 * (documents/PCHESS-IRC.md do MSXPi), que assim joga com este. Incluído por
 * sala.c, que tem as regras da partida; usa a conexão TCP de unapi.c.
 *
 * No canal #pchess-<sala> passam o PCH1 ROOM HELLO e HERE e a conversa de antes
 * da partida; convite, lances e o resto vão em particular ao par. O IRC entrega em
 * ordem, mas não avisa se o outro não recebeu: o lance é repetido até o ACK.
 */

#define IRC_SERVIDOR "irc.libera.chat"
#define IRC_PORTA 6667

#define I_FECHADO 0
#define I_LIGANDO 1             /* nome do servidor e conexão */
#define I_REGISTRO 2            /* apelido e entrada no canal */
#define I_PRONTO 3

#define I_ESPERA   SECONDS(60)  /* para entrar no canal */
#define I_CONVITE  SECONDS(30)  /* convite sem resposta */
#define I_PERGUNTA SECONDS(90)  /* servidor calado: PING */
#define I_PERDIDO  SECONDS(150)

static struct {
    uint8_t net,perguntei,fase,tentativas;
    uint16_t n,t_inicio,t_ouvi,t_olhei,t_leu,t_fase,t_lance;
    char canal[25];             /* #pchess- e a sala */
    char linha[513],tx[180];
    uint8_t rx[256];
} irc;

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

static void irc_enviar(const char *a,const char *b,const char *c,const char *d) {
    strcpy(irc.tx,a); strcat(irc.tx,b); strcat(irc.tx,c); strcat(irc.tx,d);
    strcat(irc.tx,"\r\n");
    tcp_escrever(irc.tx,strlen(irc.tx));
}
static void irc_falar(const char *alvo,const char *text) { irc_enviar("PRIVMSG ",alvo," :",text); }

static uint8_t irc_say(char destino,const char *text) {
    if(irc.net!=I_PRONTO) { fail="NOT CONNECTED"; return 0; }
    if(!strncmp(text,"PCH1 MOVE",9)) {
        strcpy(sala.fila[0],text);      /* a fila não é usada aqui: guarda o lance */
        irc.t_lance=JIFFY; irc.tentativas=0;
    }
    irc_falar(destino=='P'?sala.peer:irc.canal,text);
    return 1;
}

static void irc_fechar(void) {
    uint16_t t=JIFFY;
    if(!irc.net) return;
    if(irc.net>=I_REGISTRO) {
        irc_enviar("QUIT :BYE","","","");
        while((uint16_t)(JIFFY-t)<20) ;         /* para o QUIT sair antes */
    }
    tcp_fechar();
    irc.net=I_FECHADO;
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

/* Termina a palavra no espaço; devolve o que vem depois. */
static char *cortar(char *p) {
    while(*p && *p!=' ') p++;
    if(*p) *p++=0;
    return p;
}

/* Uma linha do servidor. */
static void irc_linha(char *l) {
    char *cmd,*resto,*p; uint8_t par;
    if(!strncmp(l,"PING ",5)) { l[1]='O'; l[150]=0; irc_enviar(l,"","",""); return; }
    if(!strncmp(l,"ERROR",5)) { irc_falhou(l); return; }
    if(*l!=':') return;
    cmd=cortar(++l); resto=cortar(cmd);
    for(p=l;*p;p++) if(*p=='!') { *p=0; break; }
    par=!comparar(l,sala.peer);
    if(!strcmp(cmd,"PRIVMSG")) {
        p=cortar(resto);
        if(*p==':') p++;
        if(irc.net==I_PRONTO) irc_ouvir(l,resto,p);
    } else if(!strcmp(cmd,"001")) {
        cortar(resto);
        strncpy(sala.nick,resto,16); sala.nick[16]=0;
        irc_enviar("JOIN ",irc.canal,"","");
    } else if(!strcmp(cmd,"JOIN")) {
        if(par) irc_calado(0);
        if(irc.net==I_REGISTRO && !comparar(l,sala.nick)) { irc.net=I_PRONTO; announce_room(); }
    } else if(!strcmp(cmd,"PART") || !strcmp(cmd,"QUIT")) {
        if(!par || sala.phase==PH_LOBBY) return;
        /* Se a conexão dele caiu, pode voltar: o servidor do MSXPi tenta por 5 minutos. */
        if(*cmd=='Q' && strncmp(resto,":Quit",5) && strncmp(resto,":Client Quit",12) &&
           sala.phase==PH_PLAYING && !game_over_now()) irc_calado(1);
        else irc_perdeu("OPPONENT LEFT THE ROOM");
    } else if(*cmd=='4') {
        if(!strcmp(cmd,"401")) {                /* o destino não existe */
            p=cortar(resto); cortar(p);
            if(comparar(p,sala.peer)) return;
            if(sala.phase==PH_PLAYING) irc_calado(1);
            else if(!is_free()) irc_perdeu("OPPONENT LEFT THE ROOM");
        } else if(irc.net==I_REGISTRO && cmd[1]=='3' && cmd[2]!='2') {
            novo_apelido();                     /* 433, 436, 437: em uso */
            irc_enviar("NICK ",sala.nick,"","");
        } else if(!strcmp(cmd,"477")) irc_falhou("SERVER REQUIRES AN IRC ACCOUNT");
        else if(irc.net==I_REGISTRO && strcmp(cmd,"422")) {     /* 422: não há mensagem do dia */
            strcpy(msg,"IRC ERROR "); strcat(msg,cmd); msg[13]=0;
            irc_falhou(msg);
        }
    }
}

static void irc_receber(uint16_t t) {
    uint16_t i,n=tcp_ler(irc.rx,sizeof(irc.rx));
    char c;
    if(!n) {
        if((uint16_t)(t-irc.t_olhei)>=SECONDS(2)) {
            irc.t_olhei=t;
            if(!tcp_estado()) { irc_falhou("CONNECTION LOST"); return; }
        }
        n=(uint16_t)(t-irc.t_ouvi);
        if(n>=I_PERDIDO) irc_falhou("CONNECTION LOST");
        else if(n>=I_PERGUNTA && !irc.perguntei) { irc.perguntei=1; irc_enviar("PING :PCHESS","","",""); }
        return;
    }
    irc.t_ouvi=t; irc.perguntei=0;
    for(i=0;i<n;i++) {
        c=(char)irc.rx[i];
        if(c=='\n') {
            irc.linha[irc.n]=0; irc.n=0;
            irc_linha(irc.linha);
            if(!irc.net) return;
        } else if(c && c!='\r' && irc.n<sizeof(irc.linha)-1) irc.linha[irc.n++]=c;
    }
}

static void irc_poll(void) {
    uint16_t t=JIFFY; uint8_t e;
    if(!irc.net || t==irc.t_leu) return;
    irc.t_leu=t;
    if(irc.net==I_LIGANDO) {
        e=tcp_estado();
        if(!e) { irc_falhou("NO CONNECTION TO IRC SERVER"); return; }
        if(e==TCP_ABERTA) {
            irc.net=I_REGISTRO; irc.t_ouvi=JIFFY;
            irc_enviar("NICK ",sala.nick,"\r\nUSER pchess 0 * :PChess for MSX","");
        }
    } else irc_receber(t);
    if(!irc.net) return;
    if(irc.net!=I_PRONTO) {
        if((uint16_t)(t-irc.t_inicio)>=I_ESPERA) irc_falhou("IRC SERVER NOT ANSWERING");
        return;
    }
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

static void irc_abrir(void) {
    char *c; const char *s;
    memset(&irc,0,sizeof(irc));
    strcpy(irc.canal,"#pchess-");
    for(c=irc.canal+8,s=sala.room;*s;) *c++=(char)dobrar(*s++);
    set_status("CONNECTING...");
    tcp_abrir(IRC_SERVIDOR,IRC_PORTA);
    irc.net=I_LIGANDO;
    irc.t_inicio=JIFFY;         /* tcp_abrir() pode ter demorado */
}
