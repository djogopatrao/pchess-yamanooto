/* As regras, a conversa e a sala do jogo, compiladas para o PC. O tempo do MSX
 * anda com o do firmware simulado. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void fw_passo(uint32_t us);
uint8_t fw_ler(int dado);
void fw_escrever(int dado, uint8_t v);
#define EXPORTA __attribute__((visibility("default")))

static uint64_t us;
static uint32_t semente = 1;
static void gastar(uint32_t n) { us += n; fw_passo(n); }
static uint16_t jiffy(void) { gastar(40); return (uint16_t)(us * 60 / 1000000); }
#define JIFFY jiffy()
static uint8_t rnd_r(void) { semente = semente * 1103515245u + 12345u; return (uint8_t)(semente >> 16); }
#ifndef MSXDOS
static uint8_t rede_estado(void) { gastar(40); return fw_ler(0); }
static uint8_t rede_ler(void) { return fw_ler(1); }
static void rede_comando(uint8_t v) { gastar(40); fw_escrever(0, v); }
static void rede_escrever(uint8_t v) { fw_escrever(1, v); }
#endif

static uint8_t reply[256], chat_unread;
#include "conversa.c"
#include "pchess_rules.c"
#include "pchess_sha.c"
#ifdef MSXDOS
int fw_pedir(const uint8_t *p, int n, uint8_t *resp);
#include "unapi.c"
static uint8_t unapi_procurar(void) { return 1; }
/* TCP e DNS, como a BIOS do SM-X. */
static uint8_t unapi_tcp(uint8_t fn)
{
    uint8_t p[600] = { fn }, r[700];
    int n = 1;
    if (fn == U_DNS_S) { ur_bc = 0; return 0; }
    if (fn == U_DNS_Q) { p[0] = 206; n = 1 + (int)strlen(tcp_servidor); memcpy(p + 4, tcp_servidor, (size_t)n - 1); }
    else if (fn == U_TCP_OPEN) { n = 11; memcpy(p + 3, tcp_par, 11); }
    else p[3] = (uint8_t)(ur_bc >> 8);
    if (fn == U_TCP_SEND) { p[4] = (uint8_t)ur_bc; n = 2 + ur_hl; memcpy(p + 5, u_dados, ur_hl); }
    if (fn == U_TCP_RCV) { p[4] = (uint8_t)ur_hl; p[5] = (uint8_t)(ur_hl >> 8); n = 3; }
    p[1] = (uint8_t)(n >> 8); p[2] = (uint8_t)n;
    gastar(1000);
    if (!fw_pedir(p, n + 3, r)) { gastar(3000000); return E_SEM_RESPOSTA; }
    if (r[1]) { ur_bc = 0; return r[1]; }
    n = r[2] * 256 + r[3];
    if (fn == U_DNS_Q) { ur_bc = 0x200; ur_hl = (uint16_t)(r[4] | r[5] << 8); ur_de = (uint16_t)(r[6] | r[7] << 8); }
    if (fn == U_TCP_OPEN) ur_bc = (uint16_t)(r[4] << 8);
    if (fn == U_TCP_STATE) ur_bc = (uint16_t)(r[5] << 8);
    if (fn == U_TCP_RCV) { ur_bc = (uint16_t)(n ? n - 2 : 0); if (n) memcpy(u_dados, r + 6, (size_t)n - 2); }
    return 0;
}
/* O que a BIOS do SM-X faz: manda o pedido ao módulo e espera. */
static uint8_t unapi(uint8_t fn)
{
    uint8_t p[300] = { fn, 0, 0, (uint8_t)(ur_bc >> 8) }, r[600];
    int n = 1;
    if (fn == U_DNS_Q || fn == U_DNS_S || fn >= U_TCP_OPEN) return unapi_tcp(fn);
    if (fn == U_NET_STATE) n = 0;
    else if (fn == U_UDP_OPEN) { p[3] = (uint8_t)ur_hl; p[4] = (uint8_t)(ur_hl >> 8); p[5] = 0; n = 3; }
    else if (fn == U_UDP_RCV) { p[4] = (uint8_t)ur_de; p[5] = (uint8_t)(ur_de >> 8); n = 3; }
    else if (fn == U_UDP_SEND)
    {
        memcpy(p + 4, u_par.ip, 4); p[8] = (uint8_t)u_par.porta; p[9] = (uint8_t)(u_par.porta >> 8);
        memcpy(p + 10, u_env, u_par.tam); n = 7 + u_par.tam;
    }
    p[1] = (uint8_t)(n >> 8); p[2] = (uint8_t)n;
    gastar(1000);
    if (!fw_pedir(p, n + 3, r)) { gastar(3000000); return E_SEM_RESPOSTA; }
    if (r[1]) return r[1];
    n = r[2] * 256 + r[3];
    if (fn == U_NET_STATE || fn == U_UDP_OPEN) ur_bc = (uint16_t)(r[4] << 8);
    if (fn == U_UDP_STATE) ur_hl = (uint16_t)(r[4] | r[5] << 8);
    if (fn == U_IPINFO || fn == U_UDP_RCV) { ur_hl = (uint16_t)(r[4] | r[5] << 8); ur_de = (uint16_t)(r[6] | r[7] << 8); }
    if (fn == U_UDP_RCV) { ur_ix = (uint16_t)(r[8] | r[9] << 8); ur_bc = (uint16_t)(n - 6); memcpy(u_rec + 1, r + 10, (size_t)(n - 6)); }
    return 0;
}
#endif
#include "sala.c"

static char lances[4096];
static uint8_t anotar(uint8_t de, uint8_t para, char promo)
{
    char *p = lances + strlen(lances);
    p = put_square(put_square(p, de), para);
    if (promo) *p++ = (char)(promo | 32);
    *p++ = ' '; *p = 0;
    return 0;
}

EXPORTA void jg_iniciar(uint32_t s) {
#ifdef MSXDOS
    fw_pedir(0, 0, 0);
#endif
    semente = s; gen_to = 255; board_reset(); }
/* O MSX foi reiniciado: tudo do programa recomeça, o módulo não. */
EXPORTA void jg_recomecar(uint32_t s)
{
#ifdef MSXDOS
    tcp_con = tcp_fase = 0;
    u_con = u_quer = u_wifi = u_preso = u_erro = 0; u_env_n = u_rec_n = u_rec_pos = 0;
#endif
    irc.net = irc.caido = 0;
    memset(&sala, 0, sizeof sala); link_mode = MODE_LOCAL; semente = s; board_reset();
#ifndef MSXDOS
    rede_comando(CMD_DESCONECTAR); rede_livre();        /* como main() */
#endif
}
EXPORTA void jg_passo(uint32_t n)
{
    uint64_t fim = us + n;
    while (us < fim) { gastar(40); net_poll(); }
}
EXPORTA int jg_comando(const char *c)
{
    static char copia[120];
    strncpy(copia, c, 118);
    return local_exchange(copia);
}
EXPORTA const uint8_t *jg_resposta(void) { return reply; }
EXPORTA const char *jg_fen(void) { static char f[100]; make_fen(&pos, f); return f; }
EXPORTA const char *jg_lances(void) { lances[0] = 0; generate(&pos, anotar); return lances; }
EXPORTA int jg_net(void) { return sala.net; }
EXPORTA int jg_irc(void) { return irc.net; }
EXPORTA int jg_fase(void) { return sala.phase; }
EXPORTA int jg_vez(void) { return sala.phase == PH_PLAYING && pos.white == sala.side && !sala.has_pending && !game_over_now(); }
EXPORTA int jg_fim(void) { return rules_outcome() ? rules_outcome() : sala.result ? 3 + sala.result : 0; }
EXPORTA const char *jg_nick(void) { return sala.nick; }
EXPORTA void jg_por_nick(const char *n) { strcpy(sala.nick, n); }
EXPORTA void jg_por_sessao(int n) { sala.sid = (uint16_t)n; }
EXPORTA int jg_sessao(void) { return sala.sid; }
EXPORTA const char *jg_partida(void) { return sala.match; }
EXPORTA int jg_conversa(void) { return chat_rows; }
EXPORTA void jg_limpar_conversa(void) { chat_rows = 0; }
EXPORTA const char *jg_linha(int i) { return chat_log[i]; }
static uint8_t mate_de, mate_para, mate_sim;
static uint8_t ver_mate(uint8_t de, uint8_t para, char promo)
{
    if (de == mate_de && para == mate_para && (!promo || promo == 'q') && in_check(try_pos) && !has_moves(try_pos)) mate_sim = 1;
    return mate_sim;
}
EXPORTA int jg_da_mate(const char *l)
{
    mate_de = (uint8_t)(('8' - l[1]) * 8 + l[0] - 'a'); mate_para = (uint8_t)(('8' - l[3]) * 8 + l[2] - 'a'); mate_sim = 0;
    generate(&pos, ver_mate);
    return mate_sim;
}
