/* The sockets under smz3_ws.c and smz3_wss.c: POSIX, Winsock and the 3DS's soc:u (which the caller brings up first). */
#ifndef SMZ3_SOCK_H
#define SMZ3_SOCK_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#define sock_close closesocket
#define WOULD_BLOCK() (WSAGetLastError() == WSAEWOULDBLOCK)
#define IN_PROGRESS() (WSAGetLastError() == WSAEWOULDBLOCK)
#define poll WSAPoll
#else
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <unistd.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <time.h>
typedef int sock_t;
#define BAD_SOCK (-1)
#define sock_close close
#define WOULD_BLOCK() (errno == EAGAIN || errno == EWOULDBLOCK)
#define IN_PROGRESS() (errno == EINPROGRESS)
#endif
#if defined(__3DS__)
#include <3ds.h>
#endif

#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

static void sock_start(void)
{
#if defined(_WIN32)
    static int started;
    if (!started) { WSADATA d; started = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
#endif
}

static int set_nonblocking(sock_t s)
{
#if defined(_WIN32)
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0 ? 0 : -1;
#else
    int f = fcntl(s, F_GETFL, 0);
    return f < 0 || fcntl(s, F_SETFL, f | O_NONBLOCK) < 0 ? -1 : 0;
#endif
}

static int wait_for(sock_t s, short ev, int ms)
{
    struct pollfd p = {0};
    p.fd = s;
    p.events = ev;
    return poll(&p, 1, ms) > 0 && (p.revents & (ev | POLLERR | POLLHUP)) ? 1 : 0;
}

static void base64(const uint8_t *in, size_t n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = in[i] << 16 | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[v >> 18 & 63];
        out[o++] = t[v >> 12 & 63];
        out[o++] = i + 1 < n ? t[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

/* family: AF_INET for IPv4 only (the 3DS has nothing else), AF_UNSPEC to try every address the name has */
static sock_t dial(const char *host, int port, int family, int timeout_ms, const volatile int *stop, char *err, size_t errlen)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = family;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, service, &hints, &res) || !res) { snprintf(err, errlen, "cannot resolve %s", host); return BAD_SOCK; }
    sock_t s = BAD_SOCK;
    for (struct addrinfo *a = res; a && s == BAD_SOCK; a = a->ai_next) {
        s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s == BAD_SOCK) continue;
#ifdef SO_NOSIGPIPE
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &(int){1}, sizeof(int));   /* macOS: a send to a closed socket is an error, not a signal */
#endif
#if defined(__3DS__)
        /* soc:u's non-blocking connect gives no reliable SO_ERROR: connect blocking, then switch */
        (void)timeout_ms; (void)stop;
        int ok = connect(s, a->ai_addr, a->ai_addrlen) == 0;
#else
        set_nonblocking(s);
        int ok = connect(s, a->ai_addr, (int)a->ai_addrlen) == 0;
        int left = !ok && IN_PROGRESS() ? timeout_ms : 0, up = 0;
        for (; left > 0 && !up && !(stop && *stop); left -= 100) up = wait_for(s, POLLOUT, left < 100 ? left : 100);
        if (up) {
            int e = 0;
            socklen_t el = sizeof e;
            ok = getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&e, &el) == 0 && e == 0;
        }
#endif
        if (!ok) { sock_close(s); s = BAD_SOCK; }
    }
    freeaddrinfo(res);
    if (s == BAD_SOCK) { snprintf(err, errlen, "cannot connect to %s:%d", host, port); return BAD_SOCK; }
    set_nonblocking(s);
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    return s;
}

#endif
