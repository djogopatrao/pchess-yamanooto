/*
 * O IRC no cartucho: o Pico resolve o nome, abre o SSL, entra no canal, responde ao
 * PING e volta sozinho depois de uma queda, com o mesmo apelido; a partida continua.
 * Aqui só passam mensagens e avisos. Incluído por irc.c. O formato está no
 * README.md do firmware yamanooto-rede, a partir da 1.2.
 */

#define IRC_PORTA 6697
#define IRC_OPCOES 3            /* SSL, recusando certificado inválido */
#define CMD_IRC        12
#define CMD_IRC_ESTADO 13

#define P_PRONTO 3              /* estado */
#define P_ESPERA 4
#define P_ERRO 5
#define P_SEM_IRC 255
#define M_NOME 1                /* motivo */
#define M_CONEXAO 2
#define M_SSL 3
#define M_CERTIFICADO 4
#define M_CAIU 5
#define M_CALADO 6
#define M_RECUSA 7
#define M_EXPULSO 8
#define M_MODULO 9

static struct {
    uint8_t estado,motivo;
    uint16_t numero,t;
    char nick[17];
} pico;

static void pico_estado(void) {
    uint8_t i;
    rede_comando(CMD_IRC_ESTADO);
    pico.estado=rede_ler(); pico.motivo=rede_ler();
    pico.numero=rede_ler(); pico.numero|=(uint16_t)rede_ler()<<8;
    for(i=0;i<17;i++) pico.nick[i]=(char)rede_ler();
    pico.nick[16]=0;
}

static void escrever_texto(const char *s) { while(*s) rede_escrever((uint8_t)*s++); }

static void irc_falar(const char *alvo,const char *text) {
    if(*alvo!='#') escrever_texto(alvo);        /* destino vazio: o canal */
    rede_escrever(0);
    escrever_texto(text);
    rede_comando(CMD_ENVIAR);
}

/* O Pico se despede do servidor sozinho. */
static void irc_fechar(void) {
    if(!irc.net) return;
    rede_comando(CMD_DESCONECTAR); rede_livre();
    irc.net=I_FECHADO; irc.caido=0;
}

static void irc_aviso(const char *s) { if(strcmp(sala.status,s)) set_status(s); }

/* Fora da sala: o que o Pico está fazendo, ou por que desistiu. */
static void irc_fora(uint8_t wifi) {
    if(pico.estado==P_ERRO) {
        if(pico.motivo==M_RECUSA) { char n[6]; put_dec(n,pico.numero); irc_recusou(n); }
        else irc_falhou(pico.motivo==M_CERTIFICADO?"BAD SERVER CERTIFICATE":
                        pico.motivo==M_EXPULSO?"REMOVED FROM THE ROOM":"IRC ERROR");
        return;
    }
    if(irc.net==I_PRONTO) {
        irc.net=I_LIGANDO; irc.caido=1; sala.mudou=1;
        if(sala.phase!=PH_PLAYING) { irc_perdeu(""); sala.announce=0; }
    }
    if(sala.phase==PH_PLAYING) return;          /* build_packet() avisa */
    irc_aviso(!wifi?"WAITING FOR WIFI":
              pico.motivo==M_NOME || pico.motivo==M_CONEXAO?"NO CONNECTION TO IRC SERVER - RETRYING":
              pico.motivo==M_SSL?"SSL ERROR - RETRYING":
              pico.motivo==M_CAIU?"CONNECTION LOST - RETRYING":
              pico.motivo==M_CALADO?"IRC SERVER NOT ANSWERING - RETRYING":
              pico.motivo==M_MODULO?"WIFI MODULE ERROR - RETRYING":"CONNECTING...");
}

/* Entrou na sala, pela primeira vez ou de volta. */
static void irc_dentro(uint16_t t) {
    strcpy(sala.nick,pico.nick);                /* o Pico troca, se estiver em uso */
    irc.net=I_PRONTO; irc.caido=0; sala.mudou=1;
    if(sala.phase!=PH_PLAYING) { sala.phase=PH_LOBBY; announce_room(); return; }
    irc.t_lance=t-SECONDS(15); irc.tentativas=0;        /* repete já o lance sem ACK */
    irc_calado(0);
    irc_repor();
    /* Ninguém liga para um READY a mais; se o par foi embora, o servidor avisa. */
    if(!game_over_now()) say_match("READY");
}

/* Um pacote do Pico, em rx: o tipo e textos com 0 entre eles. */
static void irc_pacote(uint8_t n) {
    char *a=(char *)rx+1,*b,*c;
    rx[n]=0;
    b=a+strlen(a); if((uint8_t *)b<rx+n) b++;
    c=b+strlen(b); if((uint8_t *)c<rx+n) c++;
    if(n<2) return;
    if(rx[0]=='M') irc_ouvir(a,b,c);
    else if(rx[0]=='E') irc_entrou(a);
    else if(rx[0]=='S') irc_saiu(a,0);
    else if(rx[0]=='Q') irc_saiu(a,b);
    else if(rx[0]=='X') irc_ausente(a);
    else if(rx[0]=='N' && !comparar(a,sala.peer) && strlen(b)<=16) strcpy(sala.peer,b);
}

static void irc_poll(void) {
    uint16_t t=JIFFY; uint8_t e,i,n,voltas=0;
    if(!irc.net || t==irc.t_leu) return;
    irc.t_leu=t;
    e=rede_estado();
    if(!(e&REDE_PAR)!=(irc.net!=I_PRONTO) || (uint16_t)(t-pico.t)>=15) {
        pico.t=t;
        pico_estado();
        if(pico.estado!=P_PRONTO) irc_fora(e&REDE_WIFI);
        else if(irc.net!=I_PRONTO) irc_dentro(t);
        if(!irc.net) return;
    }
    while((e&REDE_HA_BYTE) && voltas++<4) {
        n=rede_ler(); i=0;
        while(i<n) rx[i++]=rede_ler();
        irc_pacote(n);
        e=rede_estado();
    }
    if(irc.net==I_PRONTO) irc_regras(t);
    fail=0;             /* o que não deu para responder não é erro de quem joga */
}

static void irc_abrir(void) {
    irc_canal();
    pico_estado();
    if(pico.estado==P_SEM_IRC) { fail="CARTRIDGE FIRMWARE HAS NO INTERNET"; return; }
    set_status("CONNECTING...");
    rede_comando(CMD_LIMPAR);
    if(!rede_livre()) { fail=SEM_PORTA; return; }
    rede_escrever(IRC_OPCOES);
    rede_escrever(IRC_PORTA&255); rede_escrever(IRC_PORTA>>8);
    escrever_texto(IRC_SERVIDOR); rede_escrever(0);
    escrever_texto(sala.nick); rede_escrever(0);
    escrever_texto(irc.canal);
    rede_comando(CMD_IRC);
    if(!rede_livre()) { fail=SEM_PORTA; return; }
    irc.net=I_LIGANDO; pico.t=JIFFY;
}
