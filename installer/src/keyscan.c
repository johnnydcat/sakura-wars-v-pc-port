// keyscan: proves that files do not contain the Wii common key, without knowing the key.
//
//   keyscan FILE...            scan the named files
//   keyscan -0 < list          scan the files of a NUL-separated list on stdin
//
// The key is not in this program either. What it has is the key's fingerprint (key_fingerprint.h: SHA-256 of
// the 16 bytes). Every candidate that a file could spell the key with is hashed and compared:
//
//   raw      every 16-byte window of the file
//   hex      every 32 consecutive hex digits, at every digit offset, ignoring what usually stands between
//            them in text and source: blanks, line ends, , : ; - _ quotes, braces, backslashes, "0x" / "\x"
//            prefixes, NUL bytes (UTF-16 text)
//   decimal  every 16 consecutive decimal numbers 0..255 separated by blanks, commas or semicolons
//   base64   every 22 to 24 base64 characters that hold 16 bytes (at each of the three positions a byte can
//            have in a base64 group), standard and URL alphabet
//
// A hit prints "PATH: FORM at offset N" (never the bytes) and the exit code is 1; 0 means no file contains the
// key in any of these forms; 2 is a usage or read error. It cannot see into compressed or encrypted data: scan
// the unpacked tree, not only the archive.
//
// KEYSCAN_TEST_SHA256=<64 hex digits> replaces the fingerprint: installer/keyscan.py uses that with a random
// 16-byte value to prove on every run that each form is actually detected.
#include "crypto.h"
#include "key_fingerprint.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SEG (4u << 20)
#define OVERLAP 1024u // a text form of the key that starts in a segment may end this far into the next

static uint8_t g_want[32];
static pthread_mutex_t g_out = PTHREAD_MUTEX_INITIALIZER;
static atomic_int g_hits, g_errors;
static atomic_ullong g_bytes;

typedef struct { const char* path; uint64_t off; } task;
static task* g_tasks;
static size_t g_ntasks, g_captasks;
static atomic_size_t g_next;

static int is_key(const uint8_t k[16]) {
  sha256_ctx c;
  uint8_t h[32];
  sha256_init(&c);
  sha256_update(&c, k, 16);
  sha256_final(&c, h);
  return !memcmp(h, g_want, 32);
}

static void hit(const char* path, const char* form, uint64_t off) {
  pthread_mutex_lock(&g_out);
  printf("%s: the key as %s at offset %llu\n", path, form, (unsigned long long)off);
  pthread_mutex_unlock(&g_out);
  atomic_fetch_add(&g_hits, 1);
}

static int hexval(unsigned char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}
static int b64val(unsigned char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

// buf holds file bytes [base, base+len); candidates that START before `own` bytes are this segment's.
static void scan_segment(const char* path, const uint8_t* buf, size_t len, size_t own, uint64_t base) {
  // raw
  for (size_t i = 0; i + 16 <= len && i < own; i++)
    if (is_key(buf + i)) hit(path, "raw bytes", base + i);

  // hex text
  {
    uint8_t nib[64];
    size_t pos[64]; // file position of each digit
    int n = 0;
    size_t last_digit = (size_t)-1;
    for (size_t i = 0; i < len; i++) {
      unsigned char c = buf[i];
      int v = hexval(c);
      if (v >= 0) {
        if (n == 64) { memmove(nib, nib + 32, 32); memmove(pos, pos + 32, 32 * sizeof pos[0]); n = 32; }
        nib[n] = (uint8_t)v; pos[n] = i; n++;
        last_digit = i;
        if (n >= 32) {
          uint8_t k[16];
          const uint8_t* s = nib + n - 32;
          for (int j = 0; j < 16; j++) k[j] = (uint8_t)(s[2 * j] << 4 | s[2 * j + 1]);
          if (pos[n - 32] < own && is_key(k)) hit(path, "hex text", base + pos[n - 32]);
        }
      } else if (c == 'x' || c == 'X') {
        if (n && last_digit == i - 1 && nib[n - 1] == 0) n--; // the 0 of a 0x prefix
      } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ':' || c == ';' || c == '-' || c == '_' ||
                 c == '"' || c == '\'' || c == '\\' || c == '{' || c == '}' || c == '(' || c == ')' || c == '[' || c == ']' || c == 0) {
        // between digits
      } else {
        if (i >= own) break;
        n = 0;
      }
    }
  }

  // decimal byte list
  {
    uint8_t val[32];
    size_t pos[32];
    int n = 0;
    size_t i = 0;
    while (i < len) {
      unsigned char c = buf[i];
      if (c >= '0' && c <= '9') {
        size_t st = i;
        unsigned v = 0;
        int digits = 0;
        while (i < len && buf[i] >= '0' && buf[i] <= '9' && digits < 4) { v = v * 10 + (buf[i] - '0'); i++; digits++; }
        if (digits > 3 || v > 255 || (i < len && buf[i] >= '0' && buf[i] <= '9')) {
          while (i < len && buf[i] >= '0' && buf[i] <= '9') i++;
          n = 0;
          continue;
        }
        if (n == 32) { memmove(val, val + 16, 16); memmove(pos, pos + 16, 16 * sizeof pos[0]); n = 16; }
        val[n] = (uint8_t)v; pos[n] = st; n++;
        if (n >= 16 && pos[n - 16] < own && is_key(val + n - 16)) hit(path, "a decimal byte list", base + pos[n - 16]);
      } else {
        if (!(c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';' || c == 0)) {
          if (i >= own) break;
          n = 0;
        }
        i++;
      }
    }
  }

  // base64
  {
    uint8_t v[24];
    int n = 0;
    for (size_t i = 0; i < len; i++) {
      int x = b64val(buf[i]);
      if (x < 0) {
        if (i >= own) break;
        n = 0;
        continue;
      }
      if (n == 24) { memmove(v, v + 1, 23); n = 23; }
      v[n++] = (uint8_t)x;
      // the last 22 / 23 / 24 characters hold 16 bytes that start at bit 0 / byte 1 / byte 2 of a 3-byte group
      for (int m = 22; m <= n && m <= 24; m++) {
        if (i + 1 - (size_t)m >= own) continue;
        const uint8_t* s = v + n - m;
        uint8_t b[18];
        uint32_t acc = 0;
        int bits = 0, nb = 0;
        for (int j = 0; j < m; j++) {
          acc = acc << 6 | s[j];
          bits += 6;
          if (bits >= 8) { bits -= 8; b[nb++] = (uint8_t)(acc >> bits); }
        }
        if (is_key(b + (m - 22))) hit(path, "base64 text", base + i + 1 - (size_t)m);
      }
    }
  }
}

static void* worker(void* arg) {
  (void)arg;
  uint8_t* buf = (uint8_t*)malloc(SEG + OVERLAP);
  for (;;) {
    size_t t = atomic_fetch_add(&g_next, 1);
    if (t >= g_ntasks) break;
    FILE* f = fopen(g_tasks[t].path, "rb");
    if (!f || fseeko(f, (off_t)g_tasks[t].off, SEEK_SET) != 0) {
      if (f) fclose(f);
      pthread_mutex_lock(&g_out);
      fprintf(stderr, "keyscan: cannot read %s\n", g_tasks[t].path);
      pthread_mutex_unlock(&g_out);
      atomic_fetch_add(&g_errors, 1);
      continue;
    }
    size_t len = fread(buf, 1, SEG + OVERLAP, f);
    fclose(f);
    scan_segment(g_tasks[t].path, buf, len, len < SEG ? len : SEG, g_tasks[t].off);
    atomic_fetch_add(&g_bytes, len < SEG ? len : SEG);
  }
  free(buf);
  return NULL;
}

static void add_file(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "keyscan: cannot open %s\n", path);
    atomic_fetch_add(&g_errors, 1);
    return;
  }
  fseeko(f, 0, SEEK_END);
  uint64_t size = (uint64_t)ftello(f);
  fclose(f);
  for (uint64_t off = 0; off == 0 || off < size; off += SEG) {
    if (g_ntasks == g_captasks) {
      g_captasks = g_captasks ? g_captasks * 2 : 1024;
      g_tasks = (task*)realloc(g_tasks, g_captasks * sizeof(task));
    }
    g_tasks[g_ntasks].path = path;
    g_tasks[g_ntasks].off = off;
    g_ntasks++;
  }
}

int main(int argc, char** argv) {
  memcpy(g_want, k_common_key_sha256, 32);
  const char* test = getenv("KEYSCAN_TEST_SHA256");
  if (test && *test) {
    if (strlen(test) != 64) { fprintf(stderr, "keyscan: KEYSCAN_TEST_SHA256 must be 64 hex digits\n"); return 2; }
    for (int i = 0; i < 32; i++) {
      int a = hexval((unsigned char)test[2 * i]), b = hexval((unsigned char)test[2 * i + 1]);
      if (a < 0 || b < 0) { fprintf(stderr, "keyscan: KEYSCAN_TEST_SHA256 must be 64 hex digits\n"); return 2; }
      g_want[i] = (uint8_t)(a << 4 | b);
    }
  }
  int nfiles = 0;
  if (argc == 2 && !strcmp(argv[1], "-0")) {
    size_t cap = 1 << 16, n = 0, r;
    char* list = (char*)malloc(cap);
    while ((r = fread(list + n, 1, cap - n - 1, stdin)) > 0) {
      n += r;
      if (n + 1 >= cap) { cap *= 2; list = (char*)realloc(list, cap); }
    }
    list[n] = 0;
    for (char* p = list; p < list + n; p += strlen(p) + 1)
      if (*p) { add_file(p); nfiles++; }
  } else if (argc >= 2 && argv[1][0] != '-') {
    for (int i = 1; i < argc; i++) { add_file(argv[i]); nfiles++; }
  } else {
    fprintf(stderr, "usage: keyscan FILE...   |   keyscan -0 < NUL-separated-list\n");
    return 2;
  }
  long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
  int nthreads = ncpu > 64 ? 64 : ncpu < 1 ? 1 : (int)ncpu;
  pthread_t th[64];
  for (int i = 0; i < nthreads; i++) pthread_create(&th[i], NULL, worker, NULL);
  for (int i = 0; i < nthreads; i++) pthread_join(th[i], NULL);
  int hits = atomic_load(&g_hits), errors = atomic_load(&g_errors);
  fprintf(stderr, "keyscan: %d file(s), %llu bytes, %d hit(s)%s\n", nfiles, (unsigned long long)atomic_load(&g_bytes), hits,
          errors ? ", READ ERRORS" : "");
  return errors ? 2 : hits ? 1 : 0;
}
