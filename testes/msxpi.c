/* A rede do PChess original do MSXPi (pchess_tcp.c), no PC, para jogar com a nossa: usa o
 * mesmo módulo WiFi simulado. irc.py tira do arquivo a parte em assembly. */
#include <stdint.h>
#include <string.h>

void fw_passo(uint32_t us);
int fw_pedir(const uint8_t *p, int n, uint8_t *resp);
#define EXPORTA __attribute__((visibility("default")))
static uint64_t us;
static uint32_t semente = 1;
static void gastar(uint32_t n) { us += n; fw_passo(n); }
static uint16_t jiffy(void) { gastar(40); return (uint16_t)(us * 60 / 1000000); }

typedef struct { char name[11]; uint16_t record_size; } FCB;
static int fcb_open(FCB *f) { (void)f; return 1; }
static int fcb_close(FCB *f) { (void)f; return 0; }
static int fcb_read(FCB *f, void *d, int n) { (void)f; (void)d; (void)n; return 0; }
static uint16_t heap_top;
static uint8_t reply[256], chat_unread;
static uint8_t ur_a; static uint16_t ur_bc, ur_de, ur_hl;
static uint8_t rnd_r;
static void read_r(void) { semente = semente * 1103515245u + 12345u; rnd_r = (uint8_t)(semente >> 16); }
static uint8_t tcp_find(void) { return 1; }
static uint8_t unapi(uint8_t fn);
#include "conversa.c"
#include "pchess_rules.c"
#include "pchess_sha.c"
#include "pchess_tcp_pc.c"

static uint8_t unapi(uint8_t fn)
{
    uint8_t p[600] = { fn }, r[700];
    int n = 1;
    ur_a = 0;
    if (fn == TCPIP_DNS_S) { ur_bc = 0; return 0; }
    if (fn == TCPIP_DNS_Q) { p[0] = 206; n = 1 + (int)strlen(net->host); memcpy(p + 4, net->host, (size_t)n - 1); }
    else if (fn == TCPIP_TCP_OPEN) { n = 11; memcpy(p + 3, net->open, 11); }
    else p[3] = (uint8_t)(ur_bc >> 8);
    if (fn == TCPIP_TCP_SEND) { p[4] = 1; n = 2 + ur_hl; memcpy(p + 5, net->tx, ur_hl); }
    if (fn == TCPIP_TCP_RCV) { p[4] = (uint8_t)ur_hl; p[5] = (uint8_t)(ur_hl >> 8); n = 3; }
    if (fn == TCPIP_TCP_ABORT) p[0] = TCPIP_TCP_CLOSE;
    p[1] = (uint8_t)(n >> 8); p[2] = (uint8_t)n;
    gastar(1000);
    if (!fw_pedir(p, n + 3, r)) return 15;
    if (r[1]) { ur_bc = 0; return r[1]; }
    n = r[2] * 256 + r[3];
    if (fn == TCPIP_DNS_Q) { ur_bc = 0x200; ur_hl = (uint16_t)(r[4] | r[5] << 8); ur_de = (uint16_t)(r[6] | r[7] << 8); }
    if (fn == TCPIP_TCP_OPEN) ur_bc = (uint16_t)(r[4] << 8);
    if (fn == TCPIP_TCP_STATE) ur_bc = (uint16_t)(r[5] << 8);
    if (fn == TCPIP_TCP_RCV) { ur_bc = (uint16_t)(n ? n - 2 : 0); if (n) memcpy(net->rx + irc.rx_len, r + 6, (size_t)n - 2); }
    return 0;
}

static char lances[4096];
static uint8_t anotar(uint8_t de, uint8_t para, char promo)
{
    char *p = lances + strlen(lances);
    *p++ = (char)('a' + (de & 7)); *p++ = (char)('8' - de / 8); *p++ = (char)('a' + (para & 7)); *p++ = (char)('8' - para / 8);
    if (promo) *p++ = (char)(promo | 32);
    *p++ = ' '; *p = 0;
    return 0;
}

EXPORTA void jg_iniciar(uint32_t s)
{
    char st[48];
    fw_pedir(0, 0, 0);
    semente = s; tcp_init(); net = &net_area; (void)st;
    load_config(); board_reset();
}
EXPORTA void jg_passo(uint32_t n)
{
    uint64_t fim = us + n;
    while (us < fim) { gastar(16000); if (link_mode == MODE_IRC) net_poll(); }
}
EXPORTA int jg_comando(const char *c)
{
    static char copia[128];
    strncpy(copia, c, 120);
    return local_exchange(copia);
}
EXPORTA const uint8_t *jg_resposta(void) { return reply; }
EXPORTA const char *jg_fen(void) { static char f[100]; make_fen(&pos, f); return f; }
EXPORTA const char *jg_lances(void) { lances[0] = 0; generate(&pos, anotar); return lances; }
EXPORTA int jg_fase(void) { return irc.phase; }
EXPORTA int jg_irc(void) { return irc.ready ? 3 : irc.net ? 1 : 0; }
EXPORTA int jg_vez(void) { return irc.phase == PH_PLAYING && pos.white == irc.side && !irc.has_pending && !game_over_now(); }
EXPORTA int jg_fim(void) { return rules_outcome() ? rules_outcome() : irc.result ? 3 + irc.result : 0; }
EXPORTA const char *jg_nick(void) { return irc.nick; }
EXPORTA void jg_por_nick(const char *n) { strcpy(cfg_nick, n); }
EXPORTA const char *jg_partida(void) { return irc.match; }
EXPORTA int jg_conversa(void) { return chat_rows; }
EXPORTA const char *jg_linha(int i) { return chat_log[i]; }
