// AES-128-CBC decryption (table based, with an AES-NI path chosen at run time), SHA-1, SHA-256.
#include "crypto.h"

#include <string.h>

#if defined(__i386__) || defined(__x86_64__)
#include <cpuid.h>
#include <immintrin.h>
#define SWV_X86 1
#endif

static uint8_t sbox[256], inv_sbox[256];
static uint32_t Td[4][256];
static int tables_ready, have_aesni;

static uint8_t xtime(uint8_t x) { return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1B)); }
static uint8_t gmul(uint8_t a, uint8_t b) {
  uint8_t r = 0;
  while (b) {
    if (b & 1) r ^= a;
    a = xtime(a);
    b >>= 1;
  }
  return r;
}

static void init_tables(void) {
  if (tables_ready) return;
  // S-box from the multiplicative inverse in GF(2^8) and the affine transform
  uint8_t p = 1, q = 1;
  do {
    p = (uint8_t)(p ^ (p << 1) ^ ((p & 0x80) ? 0x1B : 0));
    q ^= (uint8_t)(q << 1);
    q ^= (uint8_t)(q << 2);
    q ^= (uint8_t)(q << 4);
    if (q & 0x80) q ^= 0x09;
    uint8_t x = (uint8_t)(q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4));
    sbox[p] = (uint8_t)(x ^ 0x63);
  } while (p != 1);
  sbox[0] = 0x63;
  for (int i = 0; i < 256; i++) inv_sbox[sbox[i]] = (uint8_t)i;
  for (int i = 0; i < 256; i++) {
    uint8_t s = inv_sbox[i];
    uint32_t w = (uint32_t)gmul(s, 14) << 24 | (uint32_t)gmul(s, 9) << 16 | (uint32_t)gmul(s, 13) << 8 | gmul(s, 11);
    Td[0][i] = w;
    Td[1][i] = w >> 8 | w << 24;
    Td[2][i] = w >> 16 | w << 16;
    Td[3][i] = w >> 24 | w << 8;
  }
#ifdef SWV_X86
  unsigned a, b, c, d;
  if (__get_cpuid(1, &a, &b, &c, &d)) have_aesni = (c >> 25) & 1;
#endif
  tables_ready = 1;
}

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put_be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

void aes128_set_decrypt_key(aes128_dec_key* k, const uint8_t key[16]) {
  init_tables();
  uint32_t ek[44];
  for (int i = 0; i < 4; i++) ek[i] = be32(key + 4 * i);
  uint8_t rcon = 1;
  for (int i = 4; i < 44; i++) {
    uint32_t t = ek[i - 1];
    if (i % 4 == 0) {
      t = t << 8 | t >> 24;
      t = (uint32_t)sbox[t >> 24] << 24 | (uint32_t)sbox[(t >> 16) & 255] << 16 | (uint32_t)sbox[(t >> 8) & 255] << 8 | sbox[t & 255];
      t ^= (uint32_t)rcon << 24;
      rcon = xtime(rcon);
    }
    ek[i] = ek[i - 4] ^ t;
  }
  for (int i = 0; i < 44; i++) put_be32(k->rk_bytes + 4 * i, ek[i]); // encryption round keys, for the AES-NI path
  // equivalent inverse cipher: reversed round order, InvMixColumns on the middle round keys
  for (int r = 0; r <= 10; r++)
    for (int j = 0; j < 4; j++) {
      uint32_t w = ek[4 * (10 - r) + j];
      if (r != 0 && r != 10)
        w = Td[0][sbox[w >> 24]] ^ Td[1][sbox[(w >> 16) & 255]] ^ Td[2][sbox[(w >> 8) & 255]] ^ Td[3][sbox[w & 255]];
      k->rk[4 * r + j] = w;
    }
}

static void aes_dec_block(const aes128_dec_key* k, const uint8_t in[16], uint8_t out[16]) {
  const uint32_t* rk = k->rk;
  uint32_t s0 = be32(in) ^ rk[0], s1 = be32(in + 4) ^ rk[1], s2 = be32(in + 8) ^ rk[2], s3 = be32(in + 12) ^ rk[3];
  uint32_t t0, t1, t2, t3;
  for (int r = 1; r < 10; r++) {
    rk += 4;
    t0 = Td[0][s0 >> 24] ^ Td[1][(s3 >> 16) & 255] ^ Td[2][(s2 >> 8) & 255] ^ Td[3][s1 & 255] ^ rk[0];
    t1 = Td[0][s1 >> 24] ^ Td[1][(s0 >> 16) & 255] ^ Td[2][(s3 >> 8) & 255] ^ Td[3][s2 & 255] ^ rk[1];
    t2 = Td[0][s2 >> 24] ^ Td[1][(s1 >> 16) & 255] ^ Td[2][(s0 >> 8) & 255] ^ Td[3][s3 & 255] ^ rk[2];
    t3 = Td[0][s3 >> 24] ^ Td[1][(s2 >> 16) & 255] ^ Td[2][(s1 >> 8) & 255] ^ Td[3][s0 & 255] ^ rk[3];
    s0 = t0; s1 = t1; s2 = t2; s3 = t3;
  }
  rk += 4;
  t0 = ((uint32_t)inv_sbox[s0 >> 24] << 24 | (uint32_t)inv_sbox[(s3 >> 16) & 255] << 16 | (uint32_t)inv_sbox[(s2 >> 8) & 255] << 8 | inv_sbox[s1 & 255]) ^ rk[0];
  t1 = ((uint32_t)inv_sbox[s1 >> 24] << 24 | (uint32_t)inv_sbox[(s0 >> 16) & 255] << 16 | (uint32_t)inv_sbox[(s3 >> 8) & 255] << 8 | inv_sbox[s2 & 255]) ^ rk[1];
  t2 = ((uint32_t)inv_sbox[s2 >> 24] << 24 | (uint32_t)inv_sbox[(s1 >> 16) & 255] << 16 | (uint32_t)inv_sbox[(s0 >> 8) & 255] << 8 | inv_sbox[s3 & 255]) ^ rk[2];
  t3 = ((uint32_t)inv_sbox[s3 >> 24] << 24 | (uint32_t)inv_sbox[(s2 >> 16) & 255] << 16 | (uint32_t)inv_sbox[(s1 >> 8) & 255] << 8 | inv_sbox[s0 & 255]) ^ rk[3];
  put_be32(out, t0); put_be32(out + 4, t1); put_be32(out + 8, t2); put_be32(out + 12, t3);
}

#ifdef SWV_X86
__attribute__((target("aes,sse2")))
static void cbc_decrypt_aesni(const aes128_dec_key* k, const uint8_t iv[16], const uint8_t* in, uint8_t* out, size_t len) {
  __m128i dk[11];
  dk[0] = _mm_loadu_si128((const __m128i*)(k->rk_bytes + 160));
  for (int i = 1; i < 10; i++) dk[i] = _mm_aesimc_si128(_mm_loadu_si128((const __m128i*)(k->rk_bytes + 16 * (10 - i))));
  dk[10] = _mm_loadu_si128((const __m128i*)k->rk_bytes);
  __m128i prev = _mm_loadu_si128((const __m128i*)iv);
  for (size_t off = 0; off < len; off += 16) {
    __m128i c = _mm_loadu_si128((const __m128i*)(in + off));
    __m128i x = _mm_xor_si128(c, dk[0]);
    for (int i = 1; i < 10; i++) x = _mm_aesdec_si128(x, dk[i]);
    x = _mm_aesdeclast_si128(x, dk[10]);
    _mm_storeu_si128((__m128i*)(out + off), _mm_xor_si128(x, prev));
    prev = c;
  }
}
#endif

void aes128_cbc_decrypt(const aes128_dec_key* k, const uint8_t iv[16], const uint8_t* in, uint8_t* out, size_t len) {
#ifdef SWV_X86
  if (have_aesni) {
    cbc_decrypt_aesni(k, iv, in, out, len);
    return;
  }
#endif
  uint8_t prev[16], cur[16];
  memcpy(prev, iv, 16);
  for (size_t off = 0; off < len; off += 16) {
    memcpy(cur, in + off, 16);
    aes_dec_block(k, cur, out + off);
    for (int i = 0; i < 16; i++) out[off + i] ^= prev[i];
    memcpy(prev, cur, 16);
  }
}

// ---------------------------------------------------------------- SHA-1
static uint32_t rol(uint32_t v, int n) { return v << n | v >> (32 - n); }
static uint32_t ror(uint32_t v, int n) { return v >> n | v << (32 - n); }

static void sha1_block(sha1_ctx* c, const uint8_t* p) {
  uint32_t w[80], a = c->h[0], b = c->h[1], cc = c->h[2], d = c->h[3], e = c->h[4];
  for (int i = 0; i < 16; i++) w[i] = be32(p + 4 * i);
  for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
  for (int i = 0; i < 80; i++) {
    uint32_t f, kk;
    if (i < 20) { f = (b & cc) | (~b & d); kk = 0x5A827999; }
    else if (i < 40) { f = b ^ cc ^ d; kk = 0x6ED9EBA1; }
    else if (i < 60) { f = (b & cc) | (b & d) | (cc & d); kk = 0x8F1BBCDC; }
    else { f = b ^ cc ^ d; kk = 0xCA62C1D6; }
    uint32_t t = rol(a, 5) + f + e + kk + w[i];
    e = d; d = cc; cc = rol(b, 30); b = a; a = t;
  }
  c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e;
}
void sha1_init(sha1_ctx* c) {
  c->h[0] = 0x67452301; c->h[1] = 0xEFCDAB89; c->h[2] = 0x98BADCFE; c->h[3] = 0x10325476; c->h[4] = 0xC3D2E1F0;
  c->len = 0; c->n = 0;
}
void sha1_update(sha1_ctx* c, const void* data, size_t len) {
  const uint8_t* p = (const uint8_t*)data;
  c->len += len;
  while (len) {
    if (c->n == 0 && len >= 64) { sha1_block(c, p); p += 64; len -= 64; continue; }
    size_t take = 64 - c->n < len ? 64 - c->n : len;
    memcpy(c->buf + c->n, p, take);
    c->n += take; p += take; len -= take;
    if (c->n == 64) { sha1_block(c, c->buf); c->n = 0; }
  }
}
void sha1_final(sha1_ctx* c, uint8_t out[20]) {
  uint64_t bits = c->len * 8;
  uint8_t pad[72] = {0x80};
  size_t padlen = (c->n < 56 ? 56 : 120) - c->n;
  uint8_t lenb[8];
  for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
  sha1_update(c, pad, padlen);
  sha1_update(c, lenb, 8);
  for (int i = 0; i < 5; i++) put_be32(out + 4 * i, c->h[i]);
}

// ---------------------------------------------------------------- SHA-256
static const uint32_t K256[64] = {
  0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
  0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
  0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
  0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
  0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
static void sha256_block(sha256_ctx* c, const uint8_t* p) {
  uint32_t w[64], s[8];
  for (int i = 0; i < 16; i++) w[i] = be32(p + 4 * i);
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  memcpy(s, c->h, sizeof s);
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = ror(s[4], 6) ^ ror(s[4], 11) ^ ror(s[4], 25);
    uint32_t ch = (s[4] & s[5]) ^ (~s[4] & s[6]);
    uint32_t t1 = s[7] + S1 + ch + K256[i] + w[i];
    uint32_t S0 = ror(s[0], 2) ^ ror(s[0], 13) ^ ror(s[0], 22);
    uint32_t mj = (s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]);
    uint32_t t2 = S0 + mj;
    s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + t1; s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = t1 + t2;
  }
  for (int i = 0; i < 8; i++) c->h[i] += s[i];
}
void sha256_init(sha256_ctx* c) {
  static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  memcpy(c->h, iv, sizeof iv);
  c->len = 0; c->n = 0;
}
void sha256_update(sha256_ctx* c, const void* data, size_t len) {
  const uint8_t* p = (const uint8_t*)data;
  c->len += len;
  while (len) {
    if (c->n == 0 && len >= 64) { sha256_block(c, p); p += 64; len -= 64; continue; }
    size_t take = 64 - c->n < len ? 64 - c->n : len;
    memcpy(c->buf + c->n, p, take);
    c->n += take; p += take; len -= take;
    if (c->n == 64) { sha256_block(c, c->buf); c->n = 0; }
  }
}
void sha256_final(sha256_ctx* c, uint8_t out[32]) {
  uint64_t bits = c->len * 8;
  uint8_t pad[72] = {0x80};
  size_t padlen = (c->n < 56 ? 56 : 120) - c->n;
  uint8_t lenb[8];
  for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
  sha256_update(c, pad, padlen);
  sha256_update(c, lenb, 8);
  for (int i = 0; i < 8; i++) put_be32(out + 4 * i, c->h[i]);
}

void hex_string(const uint8_t* in, size_t n, char* out) {
  static const char d[] = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[2 * i] = d[in[i] >> 4]; out[2 * i + 1] = d[in[i] & 15]; }
  out[2 * n] = 0;
}
