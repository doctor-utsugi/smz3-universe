/* The decoders Archipelago files need: raw deflate (zip entries, WebSocket messages), bzip2 (inside bsdiff4) and the zip
 * directory. Input comes from strangers: nothing is read or written outside the buffers and the output is capped. */
#ifndef SMZ3_AP_UNPACK_H
#define SMZ3_AP_UNPACK_H
#include <stddef.h>
#include <stdint.h>

typedef struct { uint8_t *p; size_t n, cap, max; } ApBuf;   /* max: the most bytes it may hold */
int ap_buf_add(ApBuf *b, const void *data, size_t n);        /* 0, -1 when full or out of memory */
void ap_buf_free(ApBuf *b);

/* Appends the inflated data to out; back references may reach what out already holds. With partial, input that ends between
 * blocks is a good end (a WebSocket message has no last block). 0 or -1. */
int ap_inflate(const uint8_t *in, size_t n, int partial, ApBuf *out);
int ap_bunzip2(const uint8_t *in, size_t n, ApBuf *out);
/* The entry called name of the zip at z, into out. 0, -1 not a zip or damaged, -2 no such entry. */
int ap_unzip(const uint8_t *z, size_t n, const char *name, ApBuf *out);
/* Text from a stranger, with its control characters and broken UTF-8 taken out */
void ap_clean(const char *s, char *out, size_t cap);
#endif
