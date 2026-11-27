#include "disc.h"

#include "crypto.h"
#include "plat.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define CLUSTER 0x8000u
#define CLUSTER_DATA 0x7C00u
#define MAX_PARTS 10

// The Wii common key is NOT in this program. It is needed to decrypt a partition's title key and has to come
// from the user (disc_unlock); swv_install.c asks for it and checks it against a fingerprint.
enum { FMT_ISO, FMT_WBFS, FMT_CISO };

struct disc {
  int format;
  FILE* parts[MAX_PARTS];
  uint64_t part_size[MAX_PARTS];
  int nparts;
  // WBFS
  uint64_t wbfs_sec_size;
  uint16_t* wlba;
  uint32_t n_wlba;
  // CISO
  uint32_t ciso_block;
  uint32_t* ciso_map; // block -> index in file, 0xFFFFFFFF absent
  uint32_t ciso_nblocks;

  char game_id[7];
  char title[65];
  int disc_no, revision;
  int encrypted;
  int unlocked;
  uint8_t tk_iv[16], tk_enc[16]; // the partition's encrypted title key and its IV (title ID), from the ticket

  uint64_t data_off; // disc offset of the partition's cluster data
  uint64_t data_size;
  aes128_dec_key key;
  uint8_t* cache_raw;
  uint8_t* cache;    // decrypted payload of cluster cache_idx
  uint64_t cache_idx;

  disc_file* files;
  int nfiles, capfiles;
  char (*dirs)[1024];
  int ndirs, capdirs;
  uint64_t total_bytes;
  char err[256];
};

static void set_err(disc* d, const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(d->err, sizeof d->err, fmt, ap);
  va_end(ap);
}
const char* disc_error(const disc* d) { return d->err; }

static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t le32(const uint8_t* p) { return (uint32_t)p[3] << 24 | (uint32_t)p[2] << 16 | (uint32_t)p[1] << 8 | p[0]; }

// read from the (possibly split) container file
static int file_read(disc* d, uint64_t off, void* buf, size_t len) {
  uint8_t* out = (uint8_t*)buf;
  for (int i = 0; i < d->nparts && len; i++) {
    if (off >= d->part_size[i]) { off -= d->part_size[i]; continue; }
    size_t take = d->part_size[i] - off < len ? (size_t)(d->part_size[i] - off) : len;
    if (plat_fseek64(d->parts[i], off) != 0 || fread(out, 1, take, d->parts[i]) != take) {
      set_err(d, "read error in the image file (part %d, offset 0x%llx)", i, (unsigned long long)off);
      return -1;
    }
    out += take; len -= take; off = 0;
  }
  if (len) {
    set_err(d, "the image file is shorter than its contents say (truncated or incomplete copy)");
    return -1;
  }
  return 0;
}

// read from the logical disc
static int raw_read(disc* d, uint64_t off, void* buf, size_t len) {
  uint8_t* out = (uint8_t*)buf;
  if (d->format == FMT_ISO) return file_read(d, off, buf, len);
  while (len) {
    uint64_t bs = d->format == FMT_WBFS ? d->wbfs_sec_size : d->ciso_block;
    uint64_t blk = off / bs, in = off % bs;
    size_t take = bs - in < len ? (size_t)(bs - in) : len;
    uint64_t fo = 0;
    int present = 0;
    if (d->format == FMT_WBFS) {
      if (blk < d->n_wlba && d->wlba[blk]) { present = 1; fo = (uint64_t)d->wlba[blk] * bs + in; }
    } else {
      if (blk < d->ciso_nblocks && d->ciso_map[blk] != 0xFFFFFFFFu) { present = 1; fo = 0x8000 + (uint64_t)d->ciso_map[blk] * bs + in; }
    }
    if (present) {
      if (file_read(d, fo, out, take) != 0) return -1;
    } else {
      memset(out, 0, take);
    }
    out += take; off += take; len -= take;
  }
  return 0;
}

static int load_cluster(disc* d, uint64_t idx) {
  if (d->cache_idx == idx) return 0;
  d->cache_idx = (uint64_t)-1;
  if (raw_read(d, d->data_off + idx * CLUSTER, d->cache_raw, CLUSTER) != 0) return -1;
  if (d->encrypted)
    aes128_cbc_decrypt(&d->key, d->cache_raw + 0x3D0, d->cache_raw + 0x400, d->cache, CLUSTER_DATA);
  else
    memcpy(d->cache, d->cache_raw + 0x400, CLUSTER_DATA);
  d->cache_idx = idx;
  return 0;
}

int disc_part_read(disc* d, uint64_t off, void* buf, size_t len) {
  uint8_t* out = (uint8_t*)buf;
  while (len) {
    uint64_t idx = off / CLUSTER_DATA;
    uint32_t in = (uint32_t)(off % CLUSTER_DATA);
    size_t take = CLUSTER_DATA - in < len ? CLUSTER_DATA - in : len;
    if ((idx + 1) * CLUSTER > d->data_size) {
      set_err(d, "read past the end of the data partition (damaged file table?)");
      return -1;
    }
    if (load_cluster(d, idx) != 0) return -1;
    memcpy(out, d->cache + in, take);
    out += take; off += take; len -= take;
  }
  return 0;
}

static int open_container(disc* d, const char* path) {
  FILE* f = plat_fopen(path, "rb");
  if (!f) { set_err(d, "cannot open %s", path); return -1; }
  setvbuf(f, NULL, _IOFBF, 1 << 20);
  d->parts[0] = f;
  d->part_size[0] = (uint64_t)plat_file_size(path);
  d->nparts = 1;
  uint8_t head[0x8000];
  size_t got = fread(head, 1, sizeof head, f);
  if (got < 0x400) { set_err(d, "the file is too small to be a disc image"); return -1; }

  if (!memcmp(head, "WBFS", 4)) {
    d->format = FMT_WBFS;
    uint32_t hd_sec = 1u << head[8];
    d->wbfs_sec_size = 1ull << head[9];
    if (head[8] < 9 || head[8] > 15 || head[9] < 15 || head[9] > 30) { set_err(d, "unsupported WBFS geometry"); return -1; }
    // one disc per file: the disc info is in header sector 1; the slot table after the WBFS header says so
    if (head[12] == 0) { set_err(d, "the WBFS file contains no disc"); return -1; }
    uint64_t n_wii_sec = 143432ull * 2; // dual layer
    d->n_wlba = (uint32_t)((n_wii_sec * 0x8000 + d->wbfs_sec_size - 1) / d->wbfs_sec_size);
    uint8_t* tab = (uint8_t*)malloc(d->n_wlba * 2);
    d->wlba = (uint16_t*)malloc(d->n_wlba * sizeof(uint16_t));
    // split files: NAME.wbfs, NAME.wbf1, NAME.wbf2, ...
    size_t pl = strlen(path);
    if (pl > 5 && (path[pl - 1] == 's' || path[pl - 1] == 'S')) {
      for (int i = 1; i < MAX_PARTS; i++) {
        char p2[PATH_MAX_LEN];
        snprintf(p2, sizeof p2, "%s", path);
        p2[pl - 1] = (char)('0' + i);
        FILE* f2 = plat_fopen(p2, "rb");
        if (!f2) break;
        setvbuf(f2, NULL, _IOFBF, 1 << 20);
        d->parts[i] = f2;
        d->part_size[i] = (uint64_t)plat_file_size(p2);
        d->nparts = i + 1;
      }
    }
    if (file_read(d, hd_sec + 0x100, tab, d->n_wlba * 2) != 0) { free(tab); return -1; }
    for (uint32_t i = 0; i < d->n_wlba; i++) d->wlba[i] = (uint16_t)(tab[2 * i] << 8 | tab[2 * i + 1]);
    free(tab);
    return 0;
  }
  if (!memcmp(head, "CISO", 4)) {
    d->format = FMT_CISO;
    d->ciso_block = le32(head + 4);
    if (d->ciso_block < 0x8000 || (d->ciso_block & (d->ciso_block - 1))) { set_err(d, "unsupported CISO block size"); return -1; }
    d->ciso_nblocks = 0x8000 - 8;
    d->ciso_map = (uint32_t*)malloc(d->ciso_nblocks * sizeof(uint32_t));
    uint32_t n = 0;
    for (uint32_t i = 0; i < d->ciso_nblocks; i++) d->ciso_map[i] = head[8 + i] ? n++ : 0xFFFFFFFFu;
    return 0;
  }
  static const struct { const char* magic; size_t len; const char* name; } other[] = {
    {"RVZ\x01", 4, "RVZ"}, {"WIA\x01", 4, "WIA"}, {"\x01\xC0\x0B\xB1", 4, "GCZ"}, {"WII5", 4, "NFS"}, {"PK\x03\x04", 4, "ZIP"},
    {"7z\xBC\xAF", 4, "7-Zip"}, {"Rar!", 4, "RAR"}};
  for (size_t i = 0; i < sizeof other / sizeof other[0]; i++)
    if (!memcmp(head, other[i].magic, other[i].len)) {
      set_err(d, "this is a %s file. Supported: .iso, .wbfs, .ciso. %s", other[i].name,
              i < 4 ? "Convert it first: in Dolphin, right-click the game > Convert File... > Format: ISO."
                    : "Unpack the archive first.");
      return -1;
    }
  d->format = FMT_ISO;
  return 0;
}

static void add_file(disc* d, const char* path, uint64_t off, uint64_t size) {
  if (d->nfiles == d->capfiles) {
    d->capfiles = d->capfiles ? d->capfiles * 2 : 1024;
    d->files = (disc_file*)realloc(d->files, (size_t)d->capfiles * sizeof(disc_file));
  }
  disc_file* f = &d->files[d->nfiles++];
  snprintf(f->path, sizeof f->path, "%s", path);
  f->offset = off;
  f->size = size;
  d->total_bytes += size;
}

static int name_ok(const char* s) {
  if (!*s || !strcmp(s, ".") || !strcmp(s, "..")) return 0;
  for (; *s; s++)
    if (*s == '/' || *s == '\\' || *s == ':' || (unsigned char)*s < 0x20) return 0;
  return 1;
}

static int parse_fst(disc* d, const uint8_t* fst, size_t size) {
  if (size < 12) { set_err(d, "the file table is empty"); return -1; }
  uint32_t n = be32(fst + 8);
  if (n == 0 || (uint64_t)n * 12 > size) { set_err(d, "the file table is damaged"); return -1; }
  const char* names = (const char*)fst + (size_t)n * 12;
  size_t names_len = size - (size_t)n * 12;
  // directory stack: each directory entry's "next" index ends it
  uint32_t dir_end[64];
  char dir_path[64][1024];
  int depth = 0;
  dir_end[0] = n;
  dir_path[0][0] = 0;
  for (uint32_t i = 1; i < n; i++) {
    while (depth > 0 && i >= dir_end[depth]) depth--;
    const uint8_t* e = fst + (size_t)i * 12;
    uint32_t name_off = be32(e) & 0xFFFFFF;
    if (name_off >= names_len || !memchr(names + name_off, 0, names_len - name_off)) { set_err(d, "the file table is damaged (name)"); return -1; }
    const char* name = names + name_off;
    if (!name_ok(name)) { set_err(d, "the file table has an unusable file name"); return -1; }
    char path[1024];
    if (snprintf(path, sizeof path, "%s%s%s", dir_path[depth], depth || dir_path[0][0] ? "/" : "", name) >= (int)sizeof path) {
      set_err(d, "path too long in the file table");
      return -1;
    }
    if (e[0]) { // directory
      uint32_t next = be32(e + 8);
      if (next <= i || next > n || depth >= 62) { set_err(d, "the file table is damaged (directory)"); return -1; }
      if (d->ndirs == d->capdirs) {
        d->capdirs = d->capdirs ? d->capdirs * 2 : 256;
        d->dirs = (char (*)[1024])realloc(d->dirs, (size_t)d->capdirs * 1024);
      }
      snprintf(d->dirs[d->ndirs++], 1024, "%s", path);
      depth++;
      dir_end[depth] = next;
      snprintf(dir_path[depth], sizeof dir_path[depth], "%s", path);
    } else {
      add_file(d, path, (uint64_t)be32(e + 4) << 2, be32(e + 8));
    }
  }
  return 0;
}

disc* disc_open(const char* path, char* err, size_t errn) {
  disc* d = (disc*)calloc(1, sizeof(disc));
  d->cache_idx = (uint64_t)-1;
  d->cache_raw = (uint8_t*)malloc(CLUSTER);
  d->cache = (uint8_t*)malloc(CLUSTER_DATA);
  uint8_t h[0x100];
  if (open_container(d, path) != 0) goto fail;
  if (raw_read(d, 0, h, 0x100) != 0) goto fail;
  if (be32(h + 0x18) != 0x5D1C9EA3) {
    if (be32(h + 0x1C) == 0xC2339F3D) set_err(d, "this is a GameCube disc image, not a Wii disc");
    else set_err(d, "this file is not a Wii disc image (no Wii disc header found)");
    goto fail;
  }
  memcpy(d->game_id, h, 6);
  d->disc_no = h[6] + 1;
  d->revision = h[7];
  memcpy(d->title, h + 0x20, 64);
  d->encrypted = h[0x61] == 0;
  if (h[0x60] != 0 && h[0x61] != 0) {
    // hashes and encryption both removed: the partition has no 0x400 hash blocks. Not produced by normal dumps.
    set_err(d, "this image has disc hashing removed (not a normal dump); convert it back to a plain ISO first");
    goto fail;
  }

  // partition tables: 4 groups at 0x40000
  uint8_t pt[32];
  uint64_t part_off = 0;
  if (raw_read(d, 0x40000, pt, 32) != 0) goto fail;
  for (int g = 0; g < 4 && !part_off; g++) {
    uint32_t count = be32(pt + 8 * g);
    uint64_t toff = (uint64_t)be32(pt + 8 * g + 4) << 2;
    for (uint32_t i = 0; i < count && i < 16; i++) {
      uint8_t e[8];
      if (raw_read(d, toff + 8 * i, e, 8) != 0) goto fail;
      if (be32(e + 4) == 0) { part_off = (uint64_t)be32(e) << 2; break; } // type 0: DATA
    }
  }
  if (!part_off) { set_err(d, "the image has no game data partition"); goto fail; }

  uint8_t ph[0x2C0];
  if (raw_read(d, part_off, ph, sizeof ph) != 0) goto fail;
  d->data_off = part_off + ((uint64_t)be32(ph + 0x2B8) << 2);
  d->data_size = (uint64_t)be32(ph + 0x2BC) << 2;
  if (d->encrypted) {
    if (ph[0x1F1] != 0) {
      set_err(d, "the partition uses common key %d (a Korean or vWii disc); only the US retail disc is supported", ph[0x1F1]);
      goto fail;
    }
    memcpy(d->tk_iv, ph + 0x1DC, 8);
    memcpy(d->tk_enc, ph + 0x1BF, 16);
  }
  return d;
fail:
  if (err && errn) snprintf(err, errn, "%s", d->err);
  disc_close(d);
  return NULL;
}

int disc_needs_key(const disc* d) { return d->encrypted; }

int disc_unlock(disc* d, const uint8_t* common_key) {
  uint8_t h[0x440];
  uint8_t* fst = NULL;
  if (d->unlocked) return 0;
  if (d->encrypted) {
    if (!common_key) { set_err(d, "the image is encrypted and no common key was given"); return -1; }
    uint8_t title_key[16];
    aes128_dec_key ck;
    aes128_set_decrypt_key(&ck, common_key);
    aes128_cbc_decrypt(&ck, d->tk_iv, d->tk_enc, title_key, 16);
    aes128_set_decrypt_key(&d->key, title_key);
    memset(&ck, 0, sizeof ck);
    memset(title_key, 0, sizeof title_key);
  }

  d->cache_idx = (uint64_t)-1;
  if (disc_part_read(d, 0, h, 0x440) != 0) goto fail;
  if (be32(h + 0x18) != 0x5D1C9EA3 || memcmp(h, d->game_id, 6) != 0) {
    set_err(d, d->encrypted ? "the data partition does not decrypt (wrong common key, or a damaged image)"
                            : "the data partition is not readable (damaged image)");
    goto fail;
  }
  uint64_t fst_off = (uint64_t)be32(h + 0x424) << 2;
  uint64_t fst_size = (uint64_t)be32(h + 0x428) << 2;
  if (fst_size == 0 || fst_size > (64u << 20)) { set_err(d, "the file table size is implausible"); goto fail; }
  fst = (uint8_t*)malloc((size_t)fst_size);
  if (disc_part_read(d, fst_off, fst, (size_t)fst_size) != 0) goto fail;
  if (parse_fst(d, fst, (size_t)fst_size) != 0) goto fail;
  free(fst);
  d->unlocked = 1;
  return 0;
fail:
  free(fst);
  return -1;
}

void disc_close(disc* d) {
  if (!d) return;
  for (int i = 0; i < d->nparts; i++)
    if (d->parts[i]) fclose(d->parts[i]);
  free(d->wlba); free(d->ciso_map); free(d->cache_raw); free(d->cache); free(d->files); free(d->dirs);
  free(d);
}

const char* disc_format(const disc* d) { return d->format == FMT_WBFS ? "WBFS" : d->format == FMT_CISO ? "CISO" : "ISO"; }
const char* disc_game_id(const disc* d) { return d->game_id; }
const char* disc_title(const disc* d) { return d->title; }
int disc_number(const disc* d) { return d->disc_no; }
int disc_revision(const disc* d) { return d->revision; }
int disc_file_count(const disc* d) { return d->nfiles; }
const disc_file* disc_file_at(const disc* d, int i) { return &d->files[i]; }
uint64_t disc_total_file_bytes(const disc* d) { return d->total_bytes; }
int disc_dir_count(const disc* d) { return d->ndirs; }
const char* disc_dir_at(const disc* d, int i) { return d->dirs[i]; }

int disc_read_dol(disc* d, uint8_t** out, size_t* size) {
  uint8_t boot[0x440], hdr[0x100];
  if (disc_part_read(d, 0, boot, sizeof boot) != 0) return -1;
  uint64_t dol_off = (uint64_t)be32(boot + 0x420) << 2;
  if (disc_part_read(d, dol_off, hdr, sizeof hdr) != 0) return -1;
  uint32_t end = 0x100;
  for (int i = 0; i < 18; i++) {
    uint32_t off = be32(hdr + 4 * i), sz = be32(hdr + 0x90 + 4 * i);
    if (sz && off + sz > end) end = off + sz;
  }
  if (end > (64u << 20)) { set_err(d, "main.dol has an implausible size"); return -1; }
  *out = (uint8_t*)malloc(end);
  *size = end;
  if (disc_part_read(d, dol_off, *out, end) != 0) { free(*out); *out = NULL; return -1; }
  return 0;
}
