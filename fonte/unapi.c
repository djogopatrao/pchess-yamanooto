/*
 * A rede do cartucho (rede_estado() e as outras de sistema.h) feita sobre a
 * UNAPI TCP/IP, para o programa de MSX-DOS: sala.c funciona igual nos dois.
 * Incluído por pchess.c e pelo ensaio no PC.
 *
 * Feito para a BIOS do SM-X, que tem particularidades:
 * - o rádio desliga depois de 30 s sem conexão, e só GET_IPINFO (das funções
 *   usadas aqui) o liga; ela prende o MSX por até 10 s;
 * - no primeiro uso ela reserva 30 bytes abaixo de HIMEM. No MSX-DOS 1 ali está
 *   o próprio DOS. unapi_procurar() empresta uma área do programa, e
 *   unapi_fim() desfaz a reserva;
 * - uma função sem resposta do módulo volta com o erro 15 depois de 3 a 12 s.
 *
 * Busca e chamada (raw_call e vizinhas): do pchess_tcp.c do MSXPi, licença MIT.
 */

#define U_IPINFO    2
#define U_NET_STATE 3
#define U_UDP_OPEN  8
#define U_UDP_CLOSE 9
#define U_UDP_STATE 10
#define U_UDP_SEND  11
#define U_UDP_RCV   12

#define U_DNS_Q     6
#define U_DNS_S     7
#define U_TCP_OPEN  13
#define U_TCP_CLOSE 14
#define U_TCP_STATE 16
#define U_TCP_SEND  17
#define U_TCP_RCV   18

#define E_SEM_DADOS     3
#define E_SEM_CONEXAO   9       /* todas em uso */
#define E_PORTA_EM_USO  10
#define E_SEM_RESPOSTA  15

#define ST_HA_BYTE 0x01
#define ST_PAR     0x04
#define ST_WIFI    0x08

/* Registradores de unapi(): entrada e saída. */
uint8_t ur_a;
uint16_t ur_bc,ur_de,ur_hl,ur_ix;

static uint8_t u_env[256];              /* o que o jogo escreveu */
static uint8_t u_rec[258];              /* o que o jogo vai ler */
static uint16_t u_env_n,u_rec_n,u_rec_pos;
static struct { uint8_t ip[4]; uint16_t porta,tam; } u_par;     /* bloco de UDP_SEND */
static uint8_t u_ip[4];                 /* o meu */
static uint16_t u_porta;                /* a minha */
static uint8_t u_con;                   /* conexão, 0 = nenhuma */
static uint8_t u_quer,u_wifi,u_preso,u_erro;    /* u_preso: já tenho o par */
static uint16_t u_t_rec,u_t_ver;

static uint8_t rnd_r(void);             /* em sala.c */
static uint8_t unapi_procurar(void);
static void ouvir_outro(const uint8_t *d,uint8_t n);
static uint8_t unapi(uint8_t fn);       /* chama a função; devolve o erro */

#ifdef __SDCC
uint16_t un_ix,un_iy;
uint8_t un_jp[3];
static uint8_t un_slot,un_seg;
static uint16_t un_addr,un_helper;

/* Chama un_jp (um JP) com os registradores acima; guarda os da volta. */
static void raw_call(void) __naked {
__asm
    push ix
    push iy
    ld ix,(_un_ix)
    ld iy,(_un_iy)
    ld a,(_ur_a)
    ld bc,(_ur_bc)
    ld de,(_ur_de)
    ld hl,(_ur_hl)
    call _un_jp
    ei
    ld (_ur_bc),bc
    ld (_ur_de),de
    ld (_ur_hl),hl
    ld (_ur_ix),ix
    ld (_ur_a),a
    pop iy
    pop ix
    ret
__endasm;
}

static void jp_to(uint16_t target) {
    un_jp[0]=0xC3; un_jp[1]=(uint8_t)target; un_jp[2]=(uint8_t)(target>>8);
}

static void extbio(uint8_t a) {
    memcpy((char *)0xF847,"TCP/IP",7);  /* ARG */
    jp_to(0xFFCA);
    ur_a=a; ur_bc=0; ur_de=0x2222; ur_hl=0;
    raw_call();
}

static uint8_t unapi(uint8_t fn) {
    if(un_seg!=0xFF) {
        jp_to(un_helper);                   /* num segmento da mapper */
        un_ix=un_addr; un_iy=((uint16_t)un_slot<<8)|un_seg;
    } else if(un_addr>=0xC000) {
        jp_to(un_addr);
    } else {
        jp_to(0x001C);                      /* CALSLT */
        un_ix=un_addr; un_iy=(uint16_t)un_slot<<8;
    }
    ur_a=fn;
    raw_call();
    return ur_a;
}

#define HOKVLD (*(volatile uint8_t *)0xFB20)
#define HIMEM  (*(volatile uint16_t *)0xFC4A)
#define H_TIMI ((uint8_t *)0xFD9F)
static uint8_t area[64],gancho[5],trabalho[8],*trabalho_em,achada;

static uint8_t unapi_procurar(void) {
    uint16_t himem=HIMEM;
    static uint8_t sltwrk[128];
    if(achada) return 1;
    if(!(HOKVLD&1)) return 0;
    extbio(0);
    if(!(ur_bc>>8)) return 0;
    memcpy(gancho,H_TIMI,5);
    memcpy(sltwrk,(uint8_t *)0xFD09,128);
    HIMEM=(uint16_t)(area+sizeof(area));
    extbio(1);
    un_slot=ur_a; un_seg=(uint8_t)(ur_bc>>8); un_addr=ur_hl;
    if(HIMEM!=(uint16_t)(area+sizeof(area))) {
        /* Usou a área: guarda a parte dela em SLTWRK, 8 bytes por página. */
        un_ix=(uint16_t)((un_slot&3)<<5)|((un_slot&0x0C)<<1)|8;
        trabalho_em=(uint8_t *)0xFD09+un_ix-8;
        memcpy(trabalho,sltwrk+un_ix-8,8);
    }
    HIMEM=himem;
    if(un_seg!=0xFF) {
        extbio(0xFF);
        un_helper=ur_hl;
        if(!un_helper) return 0;
    }
    achada=1;
    return 1;
}

/* Antes de voltar ao DOS: a próxima busca fará a reserva de novo. */
static void unapi_fim(void) {
    if(!trabalho_em) return;
    __asm__("di");
    memcpy(H_TIMI,gancho,5);
    memcpy(trabalho_em,trabalho,8);
    __asm__("ei");
    trabalho_em=0; achada=0;
}
#endif

/* Fecha o que ficou aberto nas portas do jogo, de quando o MSX foi reiniciado no
 * meio de uma sala: o módulo não percebe. */
static void fechar_restos(void) {
    uint8_t c;
    for(c=1;c<=4;c++) {
        ur_bc=(uint16_t)c<<8;
        if(unapi(U_UDP_STATE) || ur_hl<45000u || ur_hl>45000u+0x3FFF) continue;
        ur_bc=(uint16_t)c<<8;
        unapi(U_UDP_CLOSE);
    }
}

static uint8_t ver_wifi(void) {
    ur_bc=0; ur_hl=0;
    u_erro=unapi(U_NET_STATE);
    /* 2 = ligada; 255 = a UNAPI não sabe dizer. */
    u_wifi=!u_erro && ((ur_bc>>8)==2 || (ur_bc>>8)==255);
    return u_wifi;
}

static void abrir(void) {
    uint8_t vez;
    for(vez=0;vez<2;vez++) {
        ur_hl=u_porta; ur_bc=0;
        u_erro=unapi(U_UDP_OPEN);
        if(!u_erro) { u_con=(uint8_t)(ur_bc>>8); return; }
        if(u_erro!=E_PORTA_EM_USO && u_erro!=E_SEM_CONEXAO) break;
        fechar_restos();
    }
    if(u_erro!=E_PORTA_EM_USO && u_erro!=E_SEM_CONEXAO) u_wifi=0;
}

static void fechar(void) {
    if(u_con) { ur_bc=(uint16_t)u_con<<8; unapi(U_UDP_CLOSE); }
    u_con=0; u_quer=0; u_preso=0;
}

/* Um datagrama por jiffy, no máximo; vai para u_rec com o tamanho na frente. */
static void receber(void) {
    uint8_t ip[4]; uint16_t n;
    ur_bc=(uint16_t)u_con<<8; ur_de=255;
#ifdef __SDCC
    ur_hl=(uint16_t)(u_rec+1);
#endif
    n=unapi(U_UDP_RCV);
    u_erro=0;
    if(n==E_SEM_DADOS) return;
    if(n) { u_con=0; u_wifi=0; u_erro=(uint8_t)n; return; }     /* perdida: abre de novo */
    n=ur_bc;
    if(!n || n>255) return;
    ip[0]=(uint8_t)ur_hl; ip[1]=(uint8_t)(ur_hl>>8); ip[2]=(uint8_t)ur_de; ip[3]=(uint8_t)(ur_de>>8);
    u_t_ver=JIFFY;                      /* chegou: a rede está ligada */
    if(!memcmp(ip,u_ip,4)) return;      /* o meu próprio anúncio */
    if(!u_preso) {
        /* Como o firmware: fica com o primeiro que ouvir. */
        memcpy(u_par.ip,ip,4); u_par.porta=ur_ix; u_preso=1;
    } else if(memcmp(ip,u_par.ip,4) || ur_ix!=u_par.porta) {
        /* De outro: a sala pode responder; nesse meio tempo o destino é ele. */
        uint8_t par[4]; uint16_t porta=u_par.porta;
        memcpy(par,u_par.ip,4);
        memcpy(u_par.ip,ip,4); u_par.porta=ur_ix;
        ouvir_outro(u_rec+1,(uint8_t)n);
        memcpy(u_par.ip,par,4); u_par.porta=porta;
        return;
    }
    u_rec[0]=(uint8_t)n; u_rec_n=n+1; u_rec_pos=0;
}

uint8_t rede_estado(void) {
    uint16_t t=JIFFY;
    if(u_rec_pos==u_rec_n && u_quer && t!=u_t_rec) {
        u_t_rec=t;
        if(u_con) receber();
        if(u_rec_pos==u_rec_n && (uint16_t)(t-u_t_ver)>=(u_erro==E_SEM_RESPOSTA?180:60)) {
            if(ver_wifi() && !u_con) abrir();
            u_t_ver=JIFFY;              /* a chamada pode ter demorado */
        }
    }
    return (u_rec_pos<u_rec_n?ST_HA_BYTE:0)|(u_con?ST_PAR:0)|(u_wifi?ST_WIFI:0);
}

uint8_t rede_ler(void) {
    return u_rec_pos<u_rec_n?u_rec[u_rec_pos++]:0xFF;
}

void rede_escrever(uint8_t v) {
    if(u_env_n<sizeof(u_env)) u_env[u_env_n++]=v;
}

void rede_comando(uint8_t v) {
    uint16_t t;
    if(v==1) {                          /* identificar; liga o rádio, se preciso */
        u_rec_pos=0; u_rec_n=0;
        if(!unapi_procurar()) return;
        ur_bc=0x0100;
        if(!unapi(U_IPINFO)) {
            u_ip[0]=(uint8_t)ur_hl; u_ip[1]=(uint8_t)(ur_hl>>8);
            u_ip[2]=(uint8_t)ur_de; u_ip[3]=(uint8_t)(ur_de>>8);
        }
        memcpy(u_rec,"PVN\002",4); u_rec_n=4;
    } else if(v==2) {                   /* limpar */
        u_rec_pos=u_rec_n=0; u_env_n=0;
    } else if(v==9) {                   /* relógio: serve de sorteio */
        t=JIFFY;
        u_rec[0]=(uint8_t)t; u_rec[1]=(uint8_t)(t>>8); u_rec[2]=rnd_r(); u_rec[3]=u_ip[3];
        u_rec_pos=0; u_rec_n=4;
    } else if(v==4) {                   /* conectar: IP, porta do par, a minha */
        fechar();
        memcpy(u_par.ip,u_env,4);
        u_par.porta=u_env[4]|((uint16_t)u_env[5]<<8);
        u_porta=u_env[6]|((uint16_t)u_env[7]<<8);
        u_env_n=0; u_rec_pos=u_rec_n=0; u_quer=1;
        if(ver_wifi()) abrir();
        u_t_ver=JIFFY;
    } else if(v==5) {                   /* enviar */
        u_par.tam=u_env_n; u_env_n=0;
        if(!u_con || !u_par.tam) return;
        ur_bc=(uint16_t)u_con<<8;
#ifdef __SDCC
        ur_hl=(uint16_t)u_env; ur_de=(uint16_t)&u_par;
#endif
        /* Um erro aqui é tratado na próxima verificação; a sala repete o envio. */
        if(unapi(U_UDP_SEND)==E_SEM_RESPOSTA) { u_con=0; u_wifi=0; u_erro=E_SEM_RESPOSTA; u_t_ver=JIFFY; }
    } else if(v==6) {                   /* desconectar */
        fechar(); u_rec_pos=u_rec_n=0; u_env_n=0;
    }
}

/* ------------------------------------------- uma conexão TCP, para irc.c */
/* No SM-X, achar o nome e conectar prendem o MSX até o módulo responder. Em outras
 * UNAPI, tcp_estado() acompanha. O que a UNAPI lê ou escreve fica nas variáveis: o
 * código pode estar na página 1, trocada durante a chamada. */

#define TCP_FALHOU 0
#define TCP_NOME   1
#define TCP_ABRINDO 2
#define TCP_ABERTA 3

static uint8_t tcp_fase,tcp_con,tcp_mudo;
static uint8_t tcp_par[13];             /* bloco de TCP_OPEN: IP, porta, porta local, espera, opções */
static char tcp_servidor[32];
#ifndef __SDCC
static void *u_dados;                   /* no PC, um endereço não cabe em ur_de */
#endif

static void tcp_conectar(void) {
    tcp_par[0]=(uint8_t)ur_hl; tcp_par[1]=(uint8_t)(ur_hl>>8);
    tcp_par[2]=(uint8_t)ur_de; tcp_par[3]=(uint8_t)(ur_de>>8);
    tcp_par[6]=tcp_par[7]=0xFF;         /* porta local qualquer; o resto é 0 */
#ifdef __SDCC
    ur_hl=(uint16_t)tcp_par;
#endif
    tcp_fase=unapi(U_TCP_OPEN)?TCP_FALHOU:TCP_ABRINDO;
    tcp_con=(uint8_t)(ur_bc>>8);
}

static void tcp_abrir(const char *servidor,uint16_t porta) {
    ur_bc=0; unapi(U_TCP_CLOSE);        /* as que um reset do MSX deixou abertas */
    strcpy(tcp_servidor,servidor);
    tcp_par[4]=(uint8_t)porta; tcp_par[5]=(uint8_t)(porta>>8);
    tcp_mudo=0; ur_bc=0;
#ifdef __SDCC
    ur_hl=(uint16_t)tcp_servidor;
#endif
    if(unapi(U_DNS_Q)) tcp_fase=TCP_FALHOU;
    else if(ur_bc>>8) tcp_conectar();
    else tcp_fase=TCP_NOME;
}

static uint8_t tcp_estado(void) {
    uint8_t e;
    if(tcp_fase==TCP_NOME) {
        ur_bc=0; e=unapi(U_DNS_S);
        if(e || !(ur_bc>>8)) tcp_fase=TCP_FALHOU;
        else if((ur_bc>>8)==2) tcp_conectar();
    } else if(tcp_fase) {
        ur_bc=(uint16_t)tcp_con<<8; ur_hl=0;
        e=unapi(U_TCP_STATE);
        if(e==E_SEM_RESPOSTA && ++tcp_mudo<3) return tcp_fase;
        tcp_mudo=0;
        if(!e && (ur_bc>>8)==4) tcp_fase=TCP_ABERTA;
        else if(e || tcp_fase==TCP_ABERTA || (ur_bc>>8)>4) tcp_fase=TCP_FALHOU;
    }
    return tcp_fase;
}

/* Um erro aqui aparece em tcp_estado(). */
static uint16_t tcp_ler(uint8_t *para,uint16_t n) {
    ur_bc=(uint16_t)tcp_con<<8; ur_hl=n;
#ifdef __SDCC
    ur_de=(uint16_t)para;
#else
    u_dados=para;
#endif
    return unapi(U_TCP_RCV)?0:ur_bc;
}

static void tcp_escrever(char *de,uint16_t n) {
    ur_bc=((uint16_t)tcp_con<<8)|1; ur_hl=n;
#ifdef __SDCC
    ur_de=(uint16_t)de;
#else
    u_dados=de;
#endif
    unapi(U_TCP_SEND);
}

static void tcp_fechar(void) {
    if(tcp_con) { ur_bc=(uint16_t)tcp_con<<8; unapi(U_TCP_CLOSE); }
    tcp_con=0; tcp_fase=TCP_FALHOU;
}
