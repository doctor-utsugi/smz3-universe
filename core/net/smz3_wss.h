/* The WebSocket client for Archipelago rooms (docs/PLAN_ARCHIPELAGO.md): text messages of any size, ws:// and wss://,
 * permessage-deflate. The connection to our own server is smz3_ws.h. smz3_wss_open blocks, so it belongs in a thread, and
 * one thread uses the client. In the browser it wraps the page's WebSocket and opens later (smz3_wss_state). */
#ifndef SMZ3_WSS_H
#define SMZ3_WSS_H
#include <stddef.h>

#if defined(__3DS__)
#define SMZ3_WSS_MAX (4u << 20)
#else
#define SMZ3_WSS_MAX (16u << 20)
#endif

typedef struct smz3_wss smz3_wss;

/* address: "host", "host:port", or either behind ws:// or wss://. No port means port; no scheme tries ws:// and then
 * wss://. *stop, when given, ends the wait early once it is set. NULL on failure, with the reason in err. */
smz3_wss *smz3_wss_open(const char *address, int port, int timeout_ms, const volatile int *stop, char *err, size_t errlen);
/* 0 while it opens (browser only), 1 open, -1 gone. */
int smz3_wss_state(const smz3_wss *w);
/* Queues one text message; -1 when the connection is gone. */
int smz3_wss_send(smz3_wss *w, const char *text, size_t n);
/* The next message, NUL-terminated and malloc'd for the caller: 1 with one, 0 when none is waiting, -1 when the connection
 * is gone. Also moves what waits to be sent. */
int smz3_wss_poll(smz3_wss *w, char **text, size_t *n);
void smz3_wss_close(smz3_wss *w);
/* host and port out of an address; returns the scheme: 0 none, 1 ws, 2 wss, -1 not an address. */
int smz3_wss_split(const char *address, int port, char *host, size_t cap, int *out_port);
#endif
