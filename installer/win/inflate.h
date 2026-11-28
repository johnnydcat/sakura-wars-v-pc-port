// inflate_raw(in, inlen, out, outlen): decodes one raw deflate stream (RFC 1951) of known output size into memory.
// 0 on success (the whole output written), -1 on any error. Ours, in the manner of zlib's puff.c; portable C, used
// by the Windows setup program (setup_launcher.c) and tested on Linux by installer/tests/selftest.py.
#ifndef SWV_INFLATE_H
#define SWV_INFLATE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
  const uint8_t* in;
  size_t inlen, inpos;
  uint64_t buf;
  int cnt;
  uint8_t* out;
  size_t outlen, outpos;
  int err;
} inf;

static inline int need(inf* s, int n) {
  while (s->cnt < n) {
    if (s->inpos >= s->inlen) { s->err = 1; return 0; }
    s->buf |= (uint64_t)s->in[s->inpos++] << s->cnt;
    s->cnt += 8;
  }
  return 1;
}
static inline int bits(inf* s, int n) {
  if (!need(s, n)) return 0;
  int v = (int)(s->buf & ((1u << n) - 1));
  s->buf >>= n;
  s->cnt -= n;
  return v;
}
typedef struct { short count[16]; short symbol[288]; } huff;

static int decode(inf* s, const huff* h) {
  int code = 0, first = 0, index = 0;
  for (int len = 1; len < 16; len++) {
    if (s->cnt == 0 && !need(s, 1)) return -1;
    code |= (int)(s->buf & 1);
    s->buf >>= 1;
    s->cnt--;
    int count = h->count[len];
    if (code - count < first) return h->symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -1;
}
static int construct(huff* h, const short* length, int n) {
  short offs[16];
  for (int len = 0; len < 16; len++) h->count[len] = 0;
  for (int i = 0; i < n; i++) h->count[length[i]]++;
  if (h->count[0] == n) return 0;
  int left = 1;
  for (int len = 1; len < 16; len++) {
    left <<= 1;
    left -= h->count[len];
    if (left < 0) return -1;
  }
  offs[1] = 0;
  for (int len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h->count[len]);
  for (int i = 0; i < n; i++)
    if (length[i]) h->symbol[offs[length[i]]++] = (short)i;
  return left;
}
static const short k_lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
static const short k_lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
static const short k_dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
static const short k_dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

static int codes(inf* s, const huff* lc, const huff* dc) {
  for (;;) {
    int sym = decode(s, lc);
    if (sym < 0) return -1;
    if (sym < 256) {
      if (s->outpos >= s->outlen) return -1;
      s->out[s->outpos++] = (uint8_t)sym;
    } else if (sym == 256) {
      return 0;
    } else {
      sym -= 257;
      if (sym >= 29) return -1;
      int len = k_lbase[sym] + bits(s, k_lext[sym]);
      int ds = decode(s, dc);
      if (ds < 0 || ds >= 30) return -1;
      size_t dist = (size_t)(k_dbase[ds] + bits(s, k_dext[ds]));
      if (s->err || dist > s->outpos || s->outpos + (size_t)len > s->outlen) return -1;
      uint8_t* o = s->out + s->outpos;
      const uint8_t* from = o - dist;
      for (int i = 0; i < len; i++) o[i] = from[i];
      s->outpos += (size_t)len;
    }
  }
}
static int block_stored(inf* s) {
  // to a byte boundary: the bits left of the current byte are padding; whole bytes already in buf go back
  s->inpos -= (size_t)(s->cnt / 8);
  s->buf = 0;
  s->cnt = 0;
  if (s->inpos + 4 > s->inlen) return -1;
  unsigned len = s->in[s->inpos] | (unsigned)s->in[s->inpos + 1] << 8;
  unsigned nlen = s->in[s->inpos + 2] | (unsigned)s->in[s->inpos + 3] << 8;
  s->inpos += 4;
  if (len != (~nlen & 0xffff) || s->inpos + len > s->inlen || s->outpos + len > s->outlen) return -1;
  memcpy(s->out + s->outpos, s->in + s->inpos, len);
  s->inpos += len;
  s->outpos += len;
  return 0;
}
static int block_fixed(inf* s) {
  static huff lc, dc;
  static int built;
  if (!built) {
    short l[288];
    int i = 0;
    for (; i < 144; i++) l[i] = 8;
    for (; i < 256; i++) l[i] = 9;
    for (; i < 280; i++) l[i] = 7;
    for (; i < 288; i++) l[i] = 8;
    construct(&lc, l, 288);
    for (i = 0; i < 30; i++) l[i] = 5;
    construct(&dc, l, 30);
    built = 1;
  }
  return codes(s, &lc, &dc);
}
static int block_dynamic(inf* s) {
  static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  short lengths[320];
  huff lc, dc;
  int nlen = bits(s, 5) + 257, ndist = bits(s, 5) + 1, ncode = bits(s, 4) + 4;
  if (s->err || nlen > 286 || ndist > 30) return -1;
  int i = 0;
  for (; i < ncode; i++) lengths[order[i]] = (short)bits(s, 3);
  for (; i < 19; i++) lengths[order[i]] = 0;
  if (s->err || construct(&lc, lengths, 19) != 0) return -1;
  i = 0;
  while (i < nlen + ndist) {
    int sym = decode(s, &lc);
    if (sym < 0) return -1;
    if (sym < 16) lengths[i++] = (short)sym;
    else {
      int len = 0, rep;
      if (sym == 16) {
        if (i == 0) return -1;
        len = lengths[i - 1];
        rep = 3 + bits(s, 2);
      } else if (sym == 17) rep = 3 + bits(s, 3);
      else rep = 11 + bits(s, 7);
      if (s->err || i + rep > nlen + ndist) return -1;
      while (rep--) lengths[i++] = (short)len;
    }
  }
  if (lengths[256] == 0) return -1;
  int e = construct(&lc, lengths, nlen);
  if (e < 0 || (e > 0 && nlen - lc.count[0] != 1)) return -1;
  e = construct(&dc, lengths + nlen, ndist);
  if (e < 0 || (e > 0 && ndist - dc.count[0] != 1)) return -1;
  return codes(s, &lc, &dc);
}
static int inflate_raw(const uint8_t* in, size_t inlen, uint8_t* out, size_t outlen) {
  inf s;
  memset(&s, 0, sizeof s);
  s.in = in;
  s.inlen = inlen;
  s.out = out;
  s.outlen = outlen;
  int last;
  do {
    last = bits(&s, 1);
    int type = bits(&s, 2);
    if (s.err) return -1;
    int r = type == 0 ? block_stored(&s) : type == 1 ? block_fixed(&s) : type == 2 ? block_dynamic(&s) : -1;
    if (r != 0 || s.err) return -1;
  } while (!last);
  return s.outpos == outlen ? 0 : -1;
}

#endif
