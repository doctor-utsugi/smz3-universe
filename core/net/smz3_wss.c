#include "smz3_wss.h"
#include "smz3_ws.h"
#include "../ap/smz3_ap_unpack.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int smz3_wss_split(const char *a, int port, char *host, size_t cap, int *out_port)
{
    int scheme = 0;
    while (*a == ' ') a++;
    if (!strncmp(a, "ws://", 5)) { scheme = 1; a += 5; }
    else if (!strncmp(a, "wss://", 6)) { scheme = 2; a += 6; }
    else if (!strncmp(a, "archipelago://", 14)) a += 14;
    const char *at = strrchr(a, '@');   /* archipelago://name:password@host:port, the link of a room's page */
    if (at) a = at + 1;
    size_t n;
    const char *p;
    if (*a == '[') {
        const char *e = strchr(++a, ']');
        if (!e) return -1;
        n = (size_t)(e - a); p = e + 1;
    } else {
        n = strcspn(a, ":/ "); p = a + n;
    }
    if (!n || n >= cap) return -1;
    memcpy(host, a, n);
    host[n] = 0;
    for (const char *c = host; *c; c++) if ((unsigned char)*c <= ' ' || strchr("\"'\\<>", *c)) return -1;
    *out_port = port;
    if (*p == ':') {
        char *e;
        long v = strtol(p + 1, &e, 10);
        if (e == p + 1 || v < 1 || v > 65535) return -1;
        *out_port = (int)v; p = e;
    }
    return *p && !strchr("/ ", *p) ? -1 : scheme;
}

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#include <emscripten/websocket.h>

typedef struct Msg { struct Msg *next; size_t n; char t[]; } Msg;
struct smz3_wss { EMSCRIPTEN_WEBSOCKET_T s; int open, dead; Msg *first, **last; };

static EM_BOOL on_open(int t, const EmscriptenWebSocketOpenEvent *e, void *u) { (void)t; (void)e; ((smz3_wss *)u)->open = 1; return EM_TRUE; }
static EM_BOOL on_error(int t, const EmscriptenWebSocketErrorEvent *e, void *u) { (void)t; (void)e; ((smz3_wss *)u)->dead = 1; return EM_TRUE; }
static EM_BOOL on_close(int t, const EmscriptenWebSocketCloseEvent *e, void *u) { (void)t; (void)e; ((smz3_wss *)u)->dead = 1; return EM_TRUE; }

static EM_BOOL on_message(int t, const EmscriptenWebSocketMessageEvent *e, void *u)
{
    (void)t;
    smz3_wss *w = u;
    if (!e->isText || !e->numBytes) return EM_TRUE;
    size_t n = strlen((const char *)e->data);   /* numBytes counts the NUL for text */
    Msg *m = malloc(sizeof *m + n + 1);
    if (!m) { w->dead = 1; return EM_TRUE; }
    m->next = NULL; m->n = n;
    memcpy(m->t, e->data, n + 1);
    *w->last = m; w->last = &m->next;
    return EM_TRUE;
}

smz3_wss *smz3_wss_open(const char *address, int port, int timeout_ms, const volatile int *stop, char *err, size_t errlen)
{
    (void)timeout_ms; (void)stop;
    char host[200], url[256];
    int scheme = smz3_wss_split(address, port, host, sizeof host, &port);
    if (scheme < 0) { snprintf(err, errlen, "that is not a room address"); return NULL; }
    int local = !strcmp(host, "localhost") || !strcmp(host, "127.0.0.1");
    int page_tls = EM_ASM_INT({ return location.protocol === 'https:' ? 1 : 0; });
    if (scheme == 1 && page_tls && !local) { snprintf(err, errlen, "the browser only opens secure rooms (wss)"); return NULL; }
    int tls = scheme == 2 || (!scheme && !local && (page_tls || !strcmp(host, "archipelago.gg")));
    snprintf(url, sizeof url, strchr(host, ':') ? "%s://[%s]:%d/" : "%s://%s:%d/", tls ? "wss" : "ws", host, port);
    smz3_wss *w = calloc(1, sizeof *w);
    if (!w) { snprintf(err, errlen, "no memory"); return NULL; }
    w->last = &w->first;
    EmscriptenWebSocketCreateAttributes at = {url, NULL, EM_TRUE};
    w->s = emscripten_websocket_new(&at);
    if (w->s <= 0) { free(w); snprintf(err, errlen, "cannot connect to %s:%d", host, port); return NULL; }
    emscripten_websocket_set_onopen_callback(w->s, w, on_open);
    emscripten_websocket_set_onerror_callback(w->s, w, on_error);
    emscripten_websocket_set_onclose_callback(w->s, w, on_close);
    emscripten_websocket_set_onmessage_callback(w->s, w, on_message);
    return w;
}

int smz3_wss_state(const smz3_wss *w) { return w->dead ? -1 : w->open; }
int smz3_wss_send(smz3_wss *w, const char *text, size_t n)
{
    (void)n;
    return w->dead || !w->open || emscripten_websocket_send_utf8_text(w->s, text) < 0 ? -1 : 0;
}

int smz3_wss_poll(smz3_wss *w, char **text, size_t *n)
{
    Msg *m = w->first;
    if (!m) return w->dead ? -1 : 0;
    if (!(w->first = m->next)) w->last = &w->first;
    *n = m->n;
    *text = (char *)m;
    memmove(m, m->t, m->n + 1);
    return 1;
}

void smz3_wss_close(smz3_wss *w)
{
    if (!w) return;
    emscripten_websocket_close(w->s, 1000, "");
    emscripten_websocket_delete(w->s);
    for (Msg *m = w->first, *x; m; m = x) { x = m->next; free(m); }
    free(w);
}

#else
#include "smz3_sock.h"
#include "../ap/smz3_ap_patch.h"
#include <mbedtls/ssl.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/version.h>
#include <mbedtls/x509_crt.h>
#if MBEDTLS_VERSION_MAJOR >= 3
#include <psa/crypto.h>
#endif

#define WINDOW 32768

typedef struct {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
} Tls;

struct smz3_wss {
    sock_t s;
    Tls *tls;
    ApBuf rx, tx, msg, win;   /* bytes read, bytes to send, the message so far, the inflate window with its last message */
    size_t rx_at, tx_at, held;   /* held: the length of a write to try again, which TLS wants unchanged */
    int op, packed, deflate, fresh, dead;   /* the message's opcode and compression; fresh: the server drops its window */
};

static int raw_read(smz3_wss *w, void *p, size_t n)
{
    if (w->tls) {
        int r = mbedtls_ssl_read(&w->tls->ssl, p, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) return 0;
#endif
        return r > 0 ? r : -1;
    }
    int r = (int)recv(w->s, p, (int)n, 0);
    return r > 0 ? r : r < 0 && WOULD_BLOCK() ? 0 : -1;
}

static int raw_write(smz3_wss *w, const void *p, size_t n)
{
    if (w->tls) {
        int r = mbedtls_ssl_write(&w->tls->ssl, p, n);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return 0;
#ifdef MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET
        if (r == MBEDTLS_ERR_SSL_RECEIVED_NEW_SESSION_TICKET) return 0;
#endif
        return r >= 0 ? r : -1;
    }
    int r = (int)send(w->s, p, (int)n, SEND_FLAGS);
    return r >= 0 ? r : WOULD_BLOCK() ? 0 : -1;
}

static int bio_send(void *u, const unsigned char *p, size_t n)
{
    int r = (int)send(((smz3_wss *)u)->s, (const char *)p, (int)n, SEND_FLAGS);
    return r >= 0 ? r : WOULD_BLOCK() ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int bio_recv(void *u, unsigned char *p, size_t n)
{
    int r = (int)recv(((smz3_wss *)u)->s, (char *)p, (int)n, 0);
    return r >= 0 ? r : WOULD_BLOCK() ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int stopped(const volatile int *stop, uint32_t end) { return (stop && *stop) || (int32_t)(end - smz3_ws_ms()) <= 0; }

static int tls_start(smz3_wss *w, const char *host, uint32_t end, const volatile int *stop, char *err, size_t errlen)
{
    Tls *t = calloc(1, sizeof *t);
    ApBuf pem = {.max = 2u << 20};
    if (!t) { snprintf(err, errlen, "no memory"); return -1; }
    w->tls = t;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_x509_crt_init(&t->ca);
    mbedtls_entropy_init(&t->entropy);
    mbedtls_ctr_drbg_init(&t->rng);
    int bad = mbedtls_ctr_drbg_seed(&t->rng, mbedtls_entropy_func, &t->entropy, (const unsigned char *)"smz3", 4);
#if MBEDTLS_VERSION_MAJOR >= 3
    bad = bad || psa_crypto_init() != PSA_SUCCESS;
#endif
    bad = bad || ap_inflate(ap_ca_pem, ap_ca_pem_len, 0, &pem) || mbedtls_x509_crt_parse(&t->ca, pem.p, pem.n) < 0;
    ap_buf_free(&pem);
    bad = bad || mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (bad) { snprintf(err, errlen, "no secure connection on this device"); return -1; }
    mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(&t->conf, &t->ca, NULL);
    mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->rng);
    if (mbedtls_ssl_setup(&t->ssl, &t->conf) || mbedtls_ssl_set_hostname(&t->ssl, host)) { snprintf(err, errlen, "no memory"); return -1; }
    mbedtls_ssl_set_bio(&t->ssl, w, bio_send, bio_recv, NULL);
    int r;
    while ((r = mbedtls_ssl_handshake(&t->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
        if (stopped(stop, end)) break;
        wait_for(w->s, r == MBEDTLS_ERR_SSL_WANT_WRITE ? POLLOUT : POLLIN, 100);
    }
    if (!r) return 0;
    uint32_t v = mbedtls_ssl_get_verify_result(&t->ssl);
    if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED)
        snprintf(err, errlen, v & MBEDTLS_X509_BADCERT_EXPIRED ? "expired certificate, or this device's clock is wrong"
                              : v & MBEDTLS_X509_BADCERT_FUTURE ? "this device's clock is wrong"
                              : v & MBEDTLS_X509_BADCERT_CN_MISMATCH ? "certificate for another name, not %s" : "the certificate is not trusted: %s", host);
    else snprintf(err, errlen, "no secure connection with %s", host);
    return -1;
}

static int flush_tx(smz3_wss *w)
{
    while (w->tx_at < w->tx.n) {
        size_t n = w->held ? w->held : w->tx.n - w->tx_at;
        int r = raw_write(w, w->tx.p + w->tx_at, n);
        if (r < 0) { w->dead = 1; return -1; }
        w->held = r ? 0 : n;
        if (!r) return 0;
        w->tx_at += (size_t)r;
    }
    w->tx.n = w->tx_at = 0;
    return 0;
}

static int fill_rx(smz3_wss *w)
{
    uint8_t b[4096];
    if (w->rx_at) { memmove(w->rx.p, w->rx.p + w->rx_at, w->rx.n - w->rx_at); w->rx.n -= w->rx_at; w->rx_at = 0; }
    int r = raw_read(w, b, sizeof b);
    if (r < 0 || (r && ap_buf_add(&w->rx, b, (size_t)r))) { w->dead = 1; return -1; }
    return r;
}

static int queue(smz3_wss *w, int op, const void *data, size_t n)
{
    uint8_t h[14];
    size_t k = 2;
    if (w->dead) return -1;
    h[0] = 0x80 | op;
    if (n < 126) h[1] = 0x80 | (uint8_t)n;
    else if (n < 65536) { h[1] = 0x80 | 126; h[2] = (uint8_t)(n >> 8); h[3] = (uint8_t)n; k = 4; }
    else { h[1] = 0x80 | 127; for (int i = 0; i < 8; i++) h[2 + i] = i < 4 ? 0 : (uint8_t)(n >> (56 - 8 * i)); k = 10; }
    for (int i = 0; i < 4; i++) h[k + i] = (uint8_t)(rand() >> 4);
    size_t at = w->tx.n + k + 4;
    if (ap_buf_add(&w->tx, h, k + 4) || ap_buf_add(&w->tx, data, n)) { w->dead = 1; return -1; }
    for (size_t i = 0; i < n; i++) w->tx.p[at + i] ^= h[k + (i & 3)];
    return flush_tx(w);
}

static void drop(smz3_wss *w)
{
    if (w->tls) {
        mbedtls_ssl_free(&w->tls->ssl);
        mbedtls_ssl_config_free(&w->tls->conf);
        mbedtls_x509_crt_free(&w->tls->ca);
        mbedtls_ctr_drbg_free(&w->tls->rng);
        mbedtls_entropy_free(&w->tls->entropy);
        free(w->tls);
    }
    if (w->s != BAD_SOCK) sock_close(w->s);
    ap_buf_free(&w->rx); ap_buf_free(&w->tx); ap_buf_free(&w->msg); ap_buf_free(&w->win);
    free(w);
}

/* The value of a header in the answer, "" when absent; names compare without case */
static void header(const char *h, const char *name, char *out, size_t cap)
{
    size_t n = strlen(name);
    *out = 0;
    for (const char *l = strstr(h, "\r\n"); l; l = strstr(l, "\r\n")) {
        l += 2;
        size_t i = 0;
        while (i < n && (l[i] | 32) == (name[i] | 32)) i++;
        if (i < n || l[n] != ':') continue;
        l += n + 1;
        l += strspn(l, " \t");
        snprintf(out, cap, "%.*s", (int)strcspn(l, "\r"), l);
        return;
    }
}

static smz3_wss *open_one(const char *host, int port, int tls, int timeout_ms, const volatile int *stop, int *reached, char *err, size_t errlen)
{
#if defined(__3DS__)
    sock_t s = dial(host, port, AF_INET, timeout_ms, stop, err, errlen);
#else
    sock_t s = dial(host, port, AF_UNSPEC, timeout_ms, stop, err, errlen);
#endif
    if (s == BAD_SOCK) return NULL;
    *reached = 1;
    uint32_t end = smz3_ws_ms() + (uint32_t)timeout_ms;   /* a name's dead addresses have used their own */
    smz3_wss *w = calloc(1, sizeof *w);
    if (!w) { sock_close(s); snprintf(err, errlen, "no memory"); return NULL; }
    w->s = s;
    w->rx.max = SMZ3_WSS_MAX + 65536; w->tx.max = 4u << 20; w->msg.max = SMZ3_WSS_MAX; w->win.max = SMZ3_WSS_MAX + WINDOW;
#if defined(__3DS__)
    if (tls) end += 25000;   /* its CPU takes seconds over the certificates */
#endif
    if (tls && tls_start(w, host, end, stop, err, errlen)) { drop(w); return NULL; }
    uint8_t raw[16];
    char key[32], req[640], ext[160];
    for (int i = 0; i < 16; i++) raw[i] = (uint8_t)(rand() >> 4);
    base64(raw, 16, key);
    int n = snprintf(req, sizeof req, "GET / HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                     "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Extensions: permessage-deflate; client_max_window_bits\r\n\r\n", host, port, key);
    ap_buf_add(&w->tx, req, (size_t)n);
    char *e = NULL;
    while (!e && !w->dead && !stopped(stop, end) && w->rx.n < 16384) {
        if (flush_tx(w)) break;
        int r = fill_rx(w);
        if (r < 0) break;
        if (!r) { wait_for(w->s, POLLIN, 100); continue; }
        if (ap_buf_add(&w->rx, "", 1)) break;
        w->rx.n--;
        e = strstr((char *)w->rx.p, "\r\n\r\n");
    }
    if (!e || strncmp((char *)w->rx.p, "HTTP/1.1 101", 12)) {
        snprintf(err, errlen, e ? "%s:%d is not an Archipelago room" : "no answer from %s:%d", host, port);
        drop(w);
        return NULL;
    }
    e[2] = 0;
    header((char *)w->rx.p, "Sec-WebSocket-Extensions", ext, sizeof ext);
    w->deflate = strstr(ext, "permessage-deflate") != NULL;
    w->fresh = strstr(ext, "server_no_context_takeover") != NULL;
    w->rx_at = (size_t)(e + 4 - (char *)w->rx.p);
    return w;
}

smz3_wss *smz3_wss_open(const char *address, int port, int timeout_ms, const volatile int *stop, char *err, size_t errlen)
{
    char host[200], second[160] = "";
    int scheme = smz3_wss_split(address, port, host, sizeof host, &port), reached = 0;
    if (scheme < 0) { snprintf(err, errlen, "that is not a room address"); return NULL; }
    sock_start();
    srand(smz3_ws_ms() ^ (uint32_t)(uintptr_t)&host);
    smz3_wss *w = open_one(host, port, scheme == 2, timeout_ms, stop, &reached, err, errlen);
    if (w || scheme || !reached || (stop && *stop)) return w;
    w = open_one(host, port, 1, timeout_ms, stop, &reached, second, sizeof second);
    if (!w && !strstr(second, "no secure connection")) snprintf(err, errlen, "%s", second);   /* else the plain try says more */
    return w;
}

int smz3_wss_state(const smz3_wss *w) { return w->dead ? -1 : 1; }
int smz3_wss_send(smz3_wss *w, const char *text, size_t n) { return queue(w, 1, text, n); }

/* The finished message into *text; an empty one gives 0 */
static int finish(smz3_wss *w, char **text, size_t *n)
{
    const uint8_t *p = w->msg.p;
    size_t len = w->msg.n;
    if (w->packed) {
        static const uint8_t TAIL[4] = {0, 0, 0xff, 0xff};
        if (w->fresh) w->win.n = 0;
        else if (w->win.n > WINDOW) { memmove(w->win.p, w->win.p + w->win.n - WINDOW, WINDOW); w->win.n = WINDOW; }
        size_t was = w->win.n;
        if (ap_buf_add(&w->msg, TAIL, 4) || ap_inflate(w->msg.p, w->msg.n, 1, &w->win)) { w->dead = 1; return -1; }
        p = w->win.p + was; len = w->win.n - was;
    }
    w->msg.n = 0;
    if (w->op != 1 || !len) return 0;
    if (!(*text = malloc(len + 1))) { w->dead = 1; return -1; }
    memcpy(*text, p, len);
    (*text)[len] = 0;
    *n = len;
    return 1;
}

int smz3_wss_poll(smz3_wss *w, char **text, size_t *n)
{
    if (w->dead || flush_tx(w)) return -1;
    for (;;) {
        const uint8_t *p = w->rx.p + w->rx_at;
        size_t have = w->rx.n - w->rx_at, h = 2;
        uint64_t len = have > 1 ? p[1] & 0x7f : 0;
        if (have > 1 && len == 126) { h = 4; if (have >= 4) len = (uint64_t)p[2] << 8 | p[3]; }
        else if (have > 1 && len == 127) { h = 10; if (have >= 10) { len = 0; for (int i = 0; i < 8; i++) len = len << 8 | p[2 + i]; } }
        if (have > 1 && (p[1] & 0x80 || (have >= h && len > SMZ3_WSS_MAX))) { w->dead = 1; return -1; }
        if (have < h || have - h < len) {
            int r = fill_rx(w);
            if (r <= 0) return r;
            continue;
        }
        int fin = p[0] & 0x80, op = p[0] & 0x0f, rsv = p[0] & 0x70;
        const uint8_t *d = p + h;
        w->rx_at += h + (size_t)len;
        if (op >= 8) {
            if (op == 9 && len < 126 && queue(w, 10, d, (size_t)len)) return -1;
            if (op == 8) { queue(w, 8, d, len < 2 ? 0 : 2); w->dead = 1; return -1; }
            continue;
        }
        if (op) { w->op = op; w->packed = rsv == 0x40; w->msg.n = 0; }
        if ((rsv && !(op && w->deflate && rsv == 0x40)) || (!op && !w->op) || ap_buf_add(&w->msg, d, (size_t)len)) { w->dead = 1; return -1; }
        if (!fin) continue;
        int r = finish(w, text, n);
        w->op = 0;
        if (r) return r;
    }
}

void smz3_wss_close(smz3_wss *w)
{
    if (!w) return;
    if (!w->dead) {
        queue(w, 8, "\x03\xe8", 2);
        if (w->tls && !w->dead) mbedtls_ssl_close_notify(&w->tls->ssl);
    }
    drop(w);
}
#endif
