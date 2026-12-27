/*
 * O IRC em MSX-DOS: linhas do servidor pela conexão TCP de unapi.c. Incluído por
 * irc.c. Sem cifra: a BIOS do SM-X só dá TCP simples.
 */

#define IRC_PORTA 6667
#define I_ESPERA   SECONDS(60)  /* para entrar no canal */
#define I_PERGUNTA SECONDS(90)  /* servidor calado: PING */
#define I_PERDIDO  SECONDS(150)

static struct {
    uint8_t perguntei;
    uint16_t n,t_inicio,t_ouvi,t_olhei;
    char linha[513],tx[180];
    uint8_t rx[256];
} con;

static void irc_enviar(const char *a,const char *b,const char *c,const char *d) {
    strcpy(con.tx,a); strcat(con.tx,b); strcat(con.tx,c); strcat(con.tx,d);
    strcat(con.tx,"\r\n");
    tcp_escrever(con.tx,strlen(con.tx));
}
static void irc_falar(const char *alvo,const char *text) { irc_enviar("PRIVMSG ",alvo," :",text); }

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

/* Termina a palavra no espaço; devolve o que vem depois. */
static char *cortar(char *p) {
    while(*p && *p!=' ') p++;
    if(*p) *p++=0;
    return p;
}

/* Uma linha do servidor. */
static void irc_linha(char *l) {
    char *cmd,*resto,*p;
    if(!strncmp(l,"PING ",5)) { l[1]='O'; l[150]=0; irc_enviar(l,"","",""); return; }
    if(!strncmp(l,"ERROR",5)) { irc_falhou(l); return; }
    if(*l!=':') return;
    cmd=cortar(++l); resto=cortar(cmd);
    for(p=l;*p;p++) if(*p=='!') { *p=0; break; }
    if(!strcmp(cmd,"PRIVMSG")) {
        p=cortar(resto);
        if(*p==':') p++;
        if(irc.net==I_PRONTO) irc_ouvir(l,resto,p);
    } else if(!strcmp(cmd,"001")) {
        cortar(resto);
        strncpy(sala.nick,resto,16); sala.nick[16]=0;
        irc_enviar("JOIN ",irc.canal,"","");
    } else if(!strcmp(cmd,"JOIN")) {
        irc_entrou(l);
        if(irc.net==I_REGISTRO && !comparar(l,sala.nick)) { irc.net=I_PRONTO; announce_room(); }
    } else if(!strcmp(cmd,"PART")) irc_saiu(l,0);
    else if(!strcmp(cmd,"QUIT")) irc_saiu(l,*resto==':'?resto+1:resto);
    else if(*cmd=='4') {
        if(!strcmp(cmd,"401")) {
            p=cortar(resto); cortar(p);
            irc_ausente(p);
        } else if(irc.net==I_REGISTRO && cmd[1]=='3' && cmd[2]!='2') {
            novo_apelido();                     /* 433, 436, 437: em uso */
            irc_enviar("NICK ",sala.nick,"","");
        } else if(!strcmp(cmd,"477") || (irc.net==I_REGISTRO && strcmp(cmd,"422")))
            irc_recusou(cmd);                   /* 422: não há mensagem do dia */
    }
}

static void irc_receber(uint16_t t) {
    uint16_t i,n=tcp_ler(con.rx,sizeof(con.rx));
    char c;
    if(!n) {
        if((uint16_t)(t-con.t_olhei)>=SECONDS(2)) {
            con.t_olhei=t;
            if(!tcp_estado()) { irc_falhou("CONNECTION LOST"); return; }
        }
        n=(uint16_t)(t-con.t_ouvi);
        if(n>=I_PERDIDO) irc_falhou("CONNECTION LOST");
        else if(n>=I_PERGUNTA && !con.perguntei) { con.perguntei=1; irc_enviar("PING :PCHESS","","",""); }
        return;
    }
    con.t_ouvi=t; con.perguntei=0;
    for(i=0;i<n;i++) {
        c=(char)con.rx[i];
        if(c=='\n') {
            con.linha[con.n]=0; con.n=0;
            irc_linha(con.linha);
            if(!irc.net) return;
        } else if(c && c!='\r' && con.n<sizeof(con.linha)-1) con.linha[con.n++]=c;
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
            irc.net=I_REGISTRO; con.t_ouvi=JIFFY;
            irc_enviar("NICK ",sala.nick,"\r\nUSER pchess 0 * :PChess for MSX","");
        }
    } else irc_receber(t);
    if(!irc.net) return;
    if(irc.net!=I_PRONTO) {
        if((uint16_t)(t-con.t_inicio)>=I_ESPERA) irc_falhou("IRC SERVER NOT ANSWERING");
        return;
    }
    irc_regras(t);
}

static void irc_abrir(void) {
    irc_canal();
    memset(&con,0,sizeof(con));
    set_status("CONNECTING...");
    tcp_abrir(IRC_SERVIDOR,IRC_PORTA);
    irc.net=I_LIGANDO;
    con.t_inicio=JIFFY;         /* tcp_abrir() pode ter demorado */
}
