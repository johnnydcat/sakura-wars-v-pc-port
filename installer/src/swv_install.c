// swv-install: builds the Sakura Wars V PC port from the user's own Wii disc image.
//
//   swv-install --disc IMAGE.(wbfs|iso|ciso) --dest DIR [options]
//
// The installer ships no game code and no game data (docs/installer.md). It reads everything that belongs to
// the game from the disc image: the data tree (files/), and main.dol, from which the asset includes that two
// game translation units need are generated. It then compiles the game sources in payload/src with the C
// compiler named in payload/manifest.txt, links them with the prebuilt platform part and checks the result
// by running it headless.
//
// One thing the user has to bring besides the image: the Wii common key, without which an (encrypted) disc
// image cannot be read. It is not in this program in any form; see "the Wii common key" below.
//
// The payload directory (next to the program, or --payload DIR) describes the target, so the same source
// serves Linux and Windows; a Linux build of the installer can also drive a Windows payload with cross tools
// (--cc/--ld), which is how the Windows link is developed without Windows.
#include "crypto.h"
#include "disc.h"
#include "plat.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#define VERSION "2"

// ---------------------------------------------------------------- output
// Two forms. For a person: text lines and a \r progress line. With --porcelain (for a front end such as the
// installer's GUI, installer/gui): every line on stdout is one JSON object with a type "t" (docs/installer.md,
// section 7, "The protocol"); the text a person would read comes as {"t":"say","text":...}. install.log gets the
// text in both forms.
static FILE* g_log;
static int g_progress_open; // a \r progress line is on screen
static int g_porcelain;
static const char* g_err_code; // the "code" of the next error (porcelain); set with DIE()

// ---- a JSON line: json_begin("type"); json_s("key", "value"); ...; json_end();
static char g_json[16384];
static size_t g_jn;
static void json_raw(const char* s) {
  size_t l = strlen(s);
  if (g_jn + l + 1 < sizeof g_json) { memcpy(g_json + g_jn, s, l); g_jn += l; g_json[g_jn] = 0; }
}
static void json_str(const char* s) {
  json_raw("\"");
  for (const unsigned char* p = (const unsigned char*)s; *p && g_jn + 8 < sizeof g_json; p++) {
    char e[8];
    if (*p == '"' || *p == '\\') { e[0] = '\\'; e[1] = (char)*p; e[2] = 0; }
    else if (*p == '\n') snprintf(e, sizeof e, "\\n");
    else if (*p == '\r') snprintf(e, sizeof e, "\\r");
    else if (*p == '\t') snprintf(e, sizeof e, "\\t");
    else if (*p < 0x20) snprintf(e, sizeof e, "\\u%04x", *p);
    else { e[0] = (char)*p; e[1] = 0; } // UTF-8 passes through (file names)
    json_raw(e);
  }
  json_raw("\"");
}
static void json_begin(const char* type) {
  g_jn = 0;
  g_json[0] = 0;
  json_raw("{\"t\":");
  json_str(type);
}
static void json_key(const char* k) { json_raw(","); json_str(k); json_raw(":"); }
static void json_s(const char* k, const char* v) { json_key(k); json_str(v ? v : ""); }
static void json_i(const char* k, long long v) { char b[32]; snprintf(b, sizeof b, "%lld", v); json_key(k); json_raw(b); }
static void json_f(const char* k, double v) { char b[48]; snprintf(b, sizeof b, "%.3f", v); json_key(k); json_raw(b); }
static void json_b(const char* k, int v) { json_key(k); json_raw(v ? "true" : "false"); }
static void json_end(void) {
  json_raw("}");
  fputs(g_json, stdout);
  fputc('\n', stdout);
  fflush(stdout);
}

static void end_progress(void) {
  if (g_progress_open) { fputc('\n', stdout); g_progress_open = 0; }
}
static void say(const char* fmt, ...) {
  char buf[4096];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (g_porcelain) {
    const char* b = buf;
    while (*b == '\n') b++; // the blank lines that separate steps on a terminal
    json_begin("say");
    json_s("text", b);
    json_end();
  } else {
    end_progress();
    fputs(buf, stdout);
    fputc('\n', stdout);
  }
  if (g_log) { fputs(buf, g_log); fputc('\n', g_log); fflush(g_log); }
}
// for a person only (the porcelain form of progress is prog())
static void progress(const char* fmt, ...) {
  if (g_porcelain) return;
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  printf("\r%-78s", buf);
  g_progress_open = 1;
}
// porcelain progress of phase `id`: done of total (unit "bytes" or "units"), rate per second, seconds left
static void prog(const char* id, double done, double total, const char* unit, double rate, double eta, const char* item) {
  if (!g_porcelain) return;
  json_begin("progress");
  json_s("id", id);
  json_f("done", done);
  json_f("total", total);
  json_s("unit", unit);
  json_f("rate", rate);
  json_f("eta", eta);
  json_s("item", item ? item : "");
  json_end();
}
static int g_pause_at_exit;
static char g_cleanup_dir[PATH_MAX_LEN]; // a temporary folder of a sub-command (--check-tools), removed at the end
static void finish(int code) {
  end_progress();
  if (g_cleanup_dir[0]) plat_remove_tree(g_cleanup_dir);
  if (g_log) { fclose(g_log); g_log = NULL; }
  if (g_pause_at_exit) {
    printf("\nPress Enter to close this window.");
    getchar();
  }
  exit(code);
}
static void die(const char* fmt, ...) {
  char buf[4096];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  if (g_porcelain) {
    json_begin("error");
    json_s("code", g_err_code ? g_err_code : "error");
    json_s("text", buf);
    json_end();
    if (g_log) { fprintf(g_log, "\nERROR: %s\n", buf); fflush(g_log); }
  } else
    say("\nERROR: %s", buf);
  finish(1);
}
// die() with an error code for front ends (docs/installer.md, section 7)
#define DIE(code, ...) (g_err_code = (code), die(__VA_ARGS__))

// ---- cancel: a front end creates the file named by --cancel-file; the run stops at the next safe point.
// Everything written until then is in the resumable state (files as .part and renamed when complete, objects
// as .tmp and renamed), so the next run continues from there.
static const char* g_cancel_file;
static void (*g_on_cancel)(void); // stops running child processes
static int cancel_now(void) { return g_cancel_file && plat_file_size(g_cancel_file) >= 0; }
static void do_cancel(void) {
  if (g_on_cancel) g_on_cancel();
  if (g_log) { fprintf(g_log, "\ncancelled (the next run continues from here)\n"); fflush(g_log); }
  if (g_porcelain) { json_begin("cancelled"); json_end(); }
  else say("\nCancelled. Run the installer again to continue from here.");
  finish(3);
}
static void check_cancel(void) {
  if (cancel_now()) do_cancel();
}

// ---------------------------------------------------------------- small helpers
static char* xstrdup(const char* s) {
  size_t n = strlen(s) + 1;
  char* r = (char*)malloc(n);
  memcpy(r, s, n);
  return r;
}
static void join(char* out, size_t n, const char* a, const char* b) {
  size_t la = strlen(a);
  int sep = la && a[la - 1] != '/' && a[la - 1] != '\\';
  snprintf(out, n, "%s%s%s", a, sep ? (char[]){PATH_SEP, 0} : "", b);
#ifdef _WIN32
  for (char* p = out; *p; p++)
    if (*p == '/') *p = '\\';
#endif
}
static char* read_text(const char* path, size_t* len) {
  FILE* f = plat_fopen(path, "rb");
  if (!f) return NULL;
  size_t cap = 1 << 16, n = 0;
  char* buf = (char*)malloc(cap);
  for (;;) {
    size_t r = fread(buf + n, 1, cap - n - 1, f);
    n += r;
    if (r == 0) break;
    if (n + 1 >= cap) { cap *= 2; buf = (char*)realloc(buf, cap); }
  }
  fclose(f);
  buf[n] = 0;
  if (len) *len = n;
  return buf;
}
// splits text into lines in place (strips \r, skips empty lines and # comments)
static int split_lines(char* text, char*** out) {
  int n = 0, cap = 256;
  char** v = (char**)malloc(sizeof(char*) * (size_t)cap);
  for (char* p = text; *p;) {
    char* e = p + strcspn(p, "\n");
    char* next = *e ? e + 1 : e;
    *e = 0;
    size_t l = strlen(p);
    while (l && (p[l - 1] == '\r' || p[l - 1] == ' ')) p[--l] = 0;
    if (l && p[0] != '#') {
      if (n == cap) { cap *= 2; v = (char**)realloc(v, sizeof(char*) * (size_t)cap); }
      v[n++] = p;
    }
    p = next;
  }
  *out = v;
  return n;
}

// manifest: key=value lines
static char** g_mf;
static int g_mf_n;
static const char* mf(const char* key, const char* def) {
  size_t kl = strlen(key);
  for (int i = 0; i < g_mf_n; i++)
    if (!strncmp(g_mf[i], key, kl) && g_mf[i][kl] == '=') return g_mf[i] + kl + 1;
  return def;
}

// ---------------------------------------------------------------- options
static struct {
  const char *disc, *disc2, *dest, *payload, *data, *cc, *ld, *key_file;
  char key_text[128]; // --common-key (copied, the argument itself is blanked) or --common-key-stdin
  int have_key_text, key_stdin;
  int jobs, force, keep_build, no_verify, check_only, yes;
  // front ends and the version add-ons (docs/installer.md, section 7)
  int header_only, check_key, check_tools, status, remove_version, show_version;
  const char *ps2_disc, *jpn_disc, *python, *start_version, *cancel_file;
} opt;

// Windows: the longest installation folder (UTF-16 units) accepted; see the check at the destination step
#define DEST_MAX_UNITS 150
#define KEY_ENV "WII_COMMON_KEY"
#define KEY_FILE_BIN "common-key.bin"
#define KEY_FILE_TXT "common-key.txt"

static void usage(void) {
  printf(
    "swv-install " VERSION ": builds the Sakura Wars V PC port from your own Wii disc image\n\n"
    "  swv-install --disc IMAGE [--undub-disc IMAGE2] --dest DIR [options]\n\n"
    "  --disc IMAGE     your dump of the US Wii disc \"Sakura Wars: So Long, My Love\" (.wbfs, .iso or .ciso)\n"
    "  --undub-disc IMAGE2  optional second image: the same disc with the fan undub applied (Japanese voices,\n"
    "                   original names, subtitled movies). Its files that differ are installed next to the\n"
    "                   first image's data (about 4.1 GB more), and the game's PC settings then offer both\n"
    "                   versions. The two images may be given in either order, together or in two runs: to\n"
    "                   add the second version to an existing installation, run the installer again with the\n"
    "                   other image and the same --dest. (--disc may also be given twice.)\n"
    "  --dest DIR       folder to install into (created; about 6.5 GB, 10.6 GB with both versions)\n"
    "  --common-key HEX32      the Wii common key as 32 hex digits (see below)\n"
    "  --common-key-file PATH  a file with the key: 16 raw bytes, or 32 hex digits as text\n"
    "  --data DIR       do not extract the disc's files; use this already extracted 'files' folder\n"
    "                   (the one that contains DISK1). The disc image is still needed for main.dol\n"
    "  --check-disc     only identify the image and say whether it is supported\n"
    "  --jobs N         parallel compile jobs (default: number of CPU threads)\n"
    "  --force          redo every step, even if a previous run finished it\n"
    "  --keep-build     keep the build folder (objects, logs) in DEST/.swv-install\n"
    "  --no-verify      skip the test run of the installed game\n"
    "  --yes            do not ask for confirmation\n"
    "  --cc PROGRAM     C/C++ compiler to use instead of the one the payload names\n"
    "  --ld PROGRAM     linker to use instead of the one the payload names\n"
    "  --payload DIR    payload folder (default: 'payload' next to this program)\n\n"
    "The undub made from your PS2 discs instead of an undub image (no 'wit', no ISO is made):\n"
    "  --ps2-disc ISO   the PS2 disc 2 \"Japanese Voice Over\" (SLUS-21930) as an ISO. With --disc (the US image)\n"
    "                   in a new installation, or alone with --dest of an existing US installation: then no Wii\n"
    "                   image and no key are needed, the installed files are the Wii-side inputs\n"
    "  --jpn-disc ISO   optional: the Japanese PS2 release (SLPM-67009), for the Japanese sound of movie mv3320\n\n"
    "An existing installation (--dest DIR):\n"
    "  --status [DIR]   say what it has (versions, whether the second version is complete, who built it)\n"
    "  --remove-version remove the second version (the undub, or the US release of an undub installation)\n"
    "  --start-version us|undub   which version the game starts with (the Game version setting)\n"
    "  Adding the other version later (--undub-disc IMAGE, or --ps2-disc) does not rebuild the game; giving the\n"
    "  base version's image again (repair / update after a new installer) does.\n\n"
    "For front ends (the installer's GUI uses these):\n"
    "  --porcelain      one JSON object per line on stdout instead of text (docs/installer.md, section 7)\n"
    "  --check-disc --header-only   identify an image from its header only (no key needed)\n"
    "  --check-key      only check that the key given is the Wii common key\n"
    "  --check-tools    only check the build tools and libraries (Linux)\n"
    "  --common-key-stdin           read the key (32 hex digits) as the first line of standard input\n"
    "  --cancel-file PATH           stop (resumably) as soon as this file exists; exit code 3\n"
    "  --python PROGRAM the Python for --ps2-disc (default: the one bundled with the installer)\n"
    "  --version        print the installer's release and exit\n\n"
    "Run without --disc to be asked for the image. Re-running continues an interrupted installation.\n"
    "To uninstall, delete the folder; save games are stored elsewhere (see README.txt in the folder).\n"
    "Problems: https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues (attach DEST/install.log).\n\n"
    "The Wii common key: a disc image is encrypted, and reading it needs the 16-byte key that is built into every\n"
    "Wii console. It is NOT included in this installer and the installer cannot supply it; you provide your own\n"
    "(for example from a key dump of your own console). In this order: --common-key, --common-key-file, the\n"
    "environment variable " KEY_ENV " (32 hex digits), a file " KEY_FILE_BIN " (16 bytes) or " KEY_FILE_TXT " (32 hex\n"
    "digits) next to this program (or next to the AppImage);\n"
    "otherwise the installer asks for it. The key is checked against a fingerprint before anything is done, is\n"
    "used to read the image, and is never stored, printed or logged.\n");
}

static void parse_args(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    const char* a = argv[i];
#define VAL() (i + 1 < argc ? argv[++i] : (die("option %s needs a value", a), ""))
    if (!strcmp(a, "--disc")) { const char* v = VAL(); if (!opt.disc) opt.disc = v; else if (!opt.disc2) opt.disc2 = v; else die("more than two disc images were given"); }
    else if (!strcmp(a, "--undub-disc") || !strcmp(a, "--other-disc")) { if (opt.disc2) die("more than two disc images were given"); opt.disc2 = VAL(); }
    else if (!strcmp(a, "--dest")) opt.dest = VAL();
    else if (!strcmp(a, "--data")) opt.data = VAL();
    else if (!strcmp(a, "--common-key")) {
      char* v = (char*)VAL();
      snprintf(opt.key_text, sizeof opt.key_text, "%s", v);
      opt.have_key_text = 1;
      memset(v, ' ', strlen(v)); // not left in the argument vector (on Linux that is what `ps` shows)
    }
    else if (!strcmp(a, "--common-key-file")) opt.key_file = VAL();
    else if (!strcmp(a, "--payload")) opt.payload = VAL();
    else if (!strcmp(a, "--cc")) opt.cc = VAL();
    else if (!strcmp(a, "--ld")) opt.ld = VAL();
    else if (!strcmp(a, "--jobs")) opt.jobs = atoi(VAL());
    else if (!strcmp(a, "--force")) opt.force = 1;
    else if (!strcmp(a, "--keep-build")) opt.keep_build = 1;
    else if (!strcmp(a, "--no-verify")) opt.no_verify = 1;
    else if (!strcmp(a, "--check-disc")) opt.check_only = 1;
    else if (!strcmp(a, "--header-only")) opt.header_only = 1;
    else if (!strcmp(a, "--check-key")) opt.check_key = 1;
    else if (!strcmp(a, "--check-tools")) opt.check_tools = 1;
    else if (!strcmp(a, "--status")) { // also --status DIR
      opt.status = 1;
      if (i + 1 < argc && argv[i + 1][0] != '-' && !opt.dest) opt.dest = argv[++i];
    }
    else if (!strcmp(a, "--remove-version")) opt.remove_version = 1;
    else if (!strcmp(a, "--start-version")) {
      opt.start_version = VAL();
      if (strcmp(opt.start_version, "us") != 0 && strcmp(opt.start_version, "undub") != 0) DIE("usage", "--start-version takes us or undub");
    }
    else if (!strcmp(a, "--ps2-disc")) opt.ps2_disc = VAL();
    else if (!strcmp(a, "--jpn-disc")) opt.jpn_disc = VAL();
    else if (!strcmp(a, "--python")) opt.python = VAL();
    else if (!strcmp(a, "--porcelain")) g_porcelain = 1;
    else if (!strcmp(a, "--cancel-file")) opt.cancel_file = VAL();
    else if (!strcmp(a, "--common-key-stdin")) opt.key_stdin = 1;
    else if (!strcmp(a, "--yes") || !strcmp(a, "-y")) opt.yes = 1;
    else if (!strcmp(a, "--help") || !strcmp(a, "-h") || !strcmp(a, "/?")) { usage(); exit(0); }
    else if (!strcmp(a, "--version")) opt.show_version = 1;
    else if (a[0] != '-' && !opt.disc) opt.disc = a; // an image dropped onto the program
    else { if (!g_porcelain) usage(); DIE("usage", "unknown option %s", a); }
#undef VAL
  }
}

static void prompt_line(const char* question, char* out, size_t n) {
  printf("%s", question);
  fflush(stdout);
  if (!fgets(out, (int)n, stdin)) out[0] = 0;
  out[strcspn(out, "\r\n")] = 0;
  // strip quotes (a path dragged into a terminal)
  size_t l = strlen(out);
  if (l >= 2 && (out[0] == '"' || out[0] == '\'') && out[l - 1] == out[0]) {
    memmove(out, out + 1, l - 2);
    out[l - 2] = 0;
  }
}

// ---------------------------------------------------------------- the Wii common key
// A Wii disc image is encrypted: each partition's title key is stored encrypted with the console family's
// "common key". This program does not contain that key, in any form. The user supplies it (option, file,
// environment or prompt), it is used to decrypt the title key, and it is never written anywhere: not to the
// screen, not to install.log, not to DEST/.swv-install.
//
// So that a typing mistake gives a clear message before any work starts (instead of a partition that does not
// decrypt), the supplied key is compared with this fingerprint: the SHA-256 of the 16 key bytes. A hash of a
// 128-bit secret is not the key and the key cannot be computed from it; it only answers "is this the key?"
// for a candidate somebody already has. The real proof remains the disc itself: the partition header must
// decrypt to the disc's game ID (disc_unlock) and main.dol must have the expected SHA-1.
#include "key_fingerprint.h" // k_common_key_sha256

static const char k_key_explain[] =
  "  This disc image is encrypted. Reading it needs the Wii \"common key\": 16 bytes (32 hex digits) that\n"
  "  every Wii console has and every Wii disc tool uses. The key is NOT part of this installer and the\n"
  "  installer cannot supply or download it: you have to provide it yourself (for example from a key dump\n"
  "  of your own console). It is only used to read the image; it is not stored, shown or logged.";
static const char k_key_ways[] =
  "       Ways to give it:\n"
  "         --common-key HEX32          32 hex digits on the command line\n"
  "         --common-key-file PATH      a file with 16 raw bytes, or with 32 hex digits as text\n"
  "         " KEY_ENV "=HEX32        environment variable\n"
  "         " KEY_FILE_BIN " (16 bytes) or " KEY_FILE_TXT " (32 hex digits) next to the installer program\n"
  "         or start the installer from a terminal / by double-click and type or paste it when asked.";

static int key_matches(const uint8_t key[16]) {
  sha256_ctx c;
  uint8_t h[32];
  sha256_init(&c);
  sha256_update(&c, key, 16);
  sha256_final(&c, h);
  return !memcmp(h, k_common_key_sha256, 32);
}

// 32 hex digits; blanks and , : - ; between them and 0x prefixes are allowed (so "0xAB, 0xCD, ..." works too).
// Returns 1 and fills out, or 0 if the text is anything else.
static int parse_key_text(const char* s, size_t len, uint8_t out[16]) {
  int n = 0;
  uint8_t nib[32];
  for (size_t i = 0; i < len; i++) {
    unsigned char ch = (unsigned char)s[i];
    int v;
    if (ch == '0' && i + 1 < len && (s[i + 1] == 'x' || s[i + 1] == 'X')) { i++; continue; }
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == ',' || ch == ':' || ch == '-' || ch == ';' || ch == '"' || ch == '\'') continue;
    if (ch >= '0' && ch <= '9') v = ch - '0';
    else if (ch >= 'a' && ch <= 'f') v = ch - 'a' + 10;
    else if (ch >= 'A' && ch <= 'F') v = ch - 'A' + 10;
    else return 0;
    if (n == 32) return 0;
    nib[n++] = (uint8_t)v;
  }
  if (n != 32) return 0;
  for (int i = 0; i < 16; i++) out[i] = (uint8_t)(nib[2 * i] << 4 | nib[2 * i + 1]);
  memset(nib, 0, sizeof nib);
  return 1;
}

// A key file: exactly 16 bytes (raw), or text with 32 hex digits. -1: cannot be read, 0: neither form, 1: ok.
static int read_key_file(const char* path, uint8_t out[16]) {
  FILE* f = plat_fopen(path, "rb");
  if (!f) return -1;
  char buf[1024];
  size_t n = fread(buf, 1, sizeof buf, f);
  fclose(f);
  int ok = 0;
  if (n == 16) { memcpy(out, buf, 16); ok = 1; }
  else if (n < sizeof buf) {
    size_t skip = n >= 3 && !memcmp(buf, "\xEF\xBB\xBF", 3) ? 3 : 0; // UTF-8 byte order mark (Notepad)
    ok = parse_key_text(buf + skip, n - skip, out);
  }
  memset(buf, 0, sizeof buf);
  return ok;
}

static void prompt_line(const char* question, char* out, size_t n);

// Fills key from the first source that is given. A source that is given but wrong ends the program with a
// message naming the source (never the value). Returns a description of the source for the log.
static const char* get_common_key_once(uint8_t key[16]);
// The key is asked for once per run and kept in memory for a second image (never written anywhere).
static const char* get_common_key(uint8_t key[16]) {
  static uint8_t kept[16];
  static const char* from;
  if (!from) from = get_common_key_once(kept);
  memcpy(key, kept, 16);
  return from;
}
static const char* get_common_key_once(uint8_t key[16]) {
  static char src[PATH_MAX_LEN + 64];
  char p[PATH_MAX_LEN], dir[PATH_MAX_LEN];
  const char* wrong = "is not the Wii common key (it has the right form, but its fingerprint does not match).\n"
                      "       Check it for a wrong or swapped digit. The key is the same for every retail Wii console.";
  if (opt.have_key_text) {
    int ok = parse_key_text(opt.key_text, strlen(opt.key_text), key);
    memset(opt.key_text, 0, sizeof opt.key_text);
    const char* what = opt.key_stdin ? "the key given on standard input" : "the value given with --common-key";
    if (!ok) DIE("bad-key", "%s is not a key: it needs 32 hex digits (16 bytes)", what);
    if (!key_matches(key)) DIE("bad-key", "%s %s", what, wrong);
    return opt.key_stdin ? "standard input" : "the --common-key option";
  }
  if (opt.key_file) {
    plat_abspath(opt.key_file, p, sizeof p);
    int r = read_key_file(p, key);
    if (r < 0) DIE("bad-key", "--common-key-file: cannot read %s", p);
    if (r == 0) DIE("bad-key", "--common-key-file: %s is not a key file.\n       Expected: exactly 16 bytes, or a text file with 32 hex digits.", p);
    if (!key_matches(key)) DIE("bad-key", "the content of %s %s", p, wrong);
    snprintf(src, sizeof src, "the file %s", p);
    return src;
  }
  const char* env = getenv(KEY_ENV);
  if (env && *env) {
    int ok = parse_key_text(env, strlen(env), key);
    plat_unsetenv(KEY_ENV); // the compiler and the game started later do not need to inherit it
    if (!ok) DIE("bad-key", "the environment variable " KEY_ENV " must hold the key as 32 hex digits (16 bytes)");
    if (!key_matches(key)) DIE("bad-key", "the value of the environment variable " KEY_ENV " %s", wrong);
    return "the environment variable " KEY_ENV;
  }
  plat_exe_dir(dir, sizeof dir);
  static const char* const names[] = {KEY_FILE_BIN, KEY_FILE_TXT};
  // also the folder of the AppImage the installer is packed in (its AppRun sets SWV_KEY_DIR: the program itself
  // lives in a read-only mount, where no file can be put next to it)
  const char* kd = plat_getenv("SWV_KEY_DIR");
  for (int i = 0; i < 4; i++) {
    if (i >= 2 && (!kd || !*kd)) break;
    join(p, sizeof p, i < 2 ? dir : kd, names[i % 2]);
    if (plat_file_size(p) < 0) continue;
    int r = read_key_file(p, key);
    if (r < 0) DIE("bad-key", "cannot read the key file %s", p);
    if (r == 0) DIE("bad-key", "%s is not a key file.\n       Expected: exactly 16 bytes, or a text file with 32 hex digits.", p);
    if (!key_matches(key)) DIE("bad-key", "the content of %s %s", p, wrong);
    snprintf(src, sizeof src, "the file %s", p);
    return src;
  }
  if (!plat_stdin_is_terminal() || g_porcelain)
    DIE("no-key", "this disc image is encrypted and the Wii common key was not given.\n"
        "       The key (16 bytes, 32 hex digits; every Wii console and every Wii disc tool has it) is NOT part of\n"
        "       this installer, and the installer cannot supply it: you have to provide it.\n%s", k_key_ways);

  // ask. printf, not say(): nothing typed here goes to a log, the input is never repeated, and the terminal
  // does not echo it (so it is not left in a scrollback buffer or a recorded session either).
  end_progress();
  printf("\n%s\n\n  Type or paste the 32 hex digits, or the path of a key file (16 bytes, or 32 hex digits as text);\n"
         "  b = browse for a key file. What you type here is not displayed. Put a file " KEY_FILE_TXT " next to the\n"
         "  installer to not be asked again.\n", k_key_explain);
  for (int attempt = 0; attempt < 5; attempt++) {
    char in[PATH_MAX_LEN];
    plat_stdin_echo(0);
    prompt_line("Wii common key (input hidden): ", in, sizeof in);
    plat_stdin_echo(1);
    printf("\n");
    const char* from = "what you typed";
    int ok = 0;
    if (!in[0]) {
      if (feof(stdin)) break;
      continue;
    }
    if (!strcmp(in, "b") || !strcmp(in, "B")) {
      if (!plat_pick_file("Choose the file with the Wii common key", 1, in, sizeof in)) {
        printf("  (no file chosen, or no file dialog available here)\n");
        continue;
      }
    }
    if (parse_key_text(in, strlen(in), key)) ok = 1;
    else {
      plat_abspath(in, p, sizeof p);
      int r = plat_file_size(p) >= 0 ? read_key_file(p, key) : -2;
      if (r == 1) { ok = 1; snprintf(src, sizeof src, "the file %s", p); from = src; }
      else if (r == -2) printf("  That is neither 32 hex digits nor an existing file.\n");
      else printf("  That file is not a key file (expected exactly 16 bytes, or 32 hex digits as text).\n");
    }
    memset(in, 0, sizeof in);
    if (ok && key_matches(key)) return from;
    if (ok) printf("  That is not the Wii common key: right form, but the fingerprint does not match (a wrong digit?).\n");
  }
  DIE("no-key", "no valid Wii common key was entered.\n%s", k_key_ways);
  return "";
}

// ---------------------------------------------------------------- step 1: the disc
static uint8_t* g_dol;
static size_t g_dol_size;

static void list_hash(const disc* d, char out[41]) {
  sha1_ctx c;
  sha1_init(&c);
  for (int i = 0; i < disc_file_count(d); i++) {
    const disc_file* f = disc_file_at(d, i);
    char line[1200];
    int n = snprintf(line, sizeof line, "%s\t%llu\n", f->path, (unsigned long long)f->size);
    sha1_update(&c, line, (size_t)n);
  }
  uint8_t h[20];
  sha1_final(&c, h);
  hex_string(h, 20, out);
}

static const uint8_t* dol_at(uint32_t addr, uint32_t size);
static char g_payload[PATH_MAX_LEN];
// SHA-1 over the byte ranges of main.dol that the build uses (payload/assets.txt). 0 if the dol lacks one.
static int dol_assets_hash(char out[41]) {
  char p[PATH_MAX_LEN];
  join(p, sizeof p, g_payload, "assets.txt");
  char* text = read_text(p, NULL);
  if (!text) return 0;
  char** lines;
  int n = split_lines(text, &lines), ok = 1;
  sha1_ctx c;
  sha1_init(&c);
  for (int i = 0; i < n && ok; i++) {
    char name[256];
    unsigned addr, size;
    const uint8_t* src = sscanf(lines[i], "%255s %x %x", name, &addr, &size) == 3 ? dol_at(addr, size) : NULL;
    if (src) sha1_update(&c, src, size);
    else ok = 0;
  }
  uint8_t h[20];
  sha1_final(&c, h);
  hex_string(h, 20, out);
  free(lines);
  free(text);
  return ok;
}

// One disc image of this run. version: which of the two game versions its data is.
enum { VER_US = 0, VER_UNDUB = 1, VER_OTHER = 2 };
static const char* const k_ver_key[] = {"us", "undub", "custom"};
static const char* const k_ver_name[] = {"US Wii release", "undub (Japanese voices, original names, subtitled movies)", "modified data"};
typedef struct {
  disc* d;
  char path[PATH_MAX_LEN];
  uint8_t* dol;
  size_t dol_size;
  int version;
} image;

// the image as identified so far, for front ends: stage "header" (no key needed) or "full"
static void emit_disc(const char* role, const char* path, disc* d, const char* stage, int version, const char* dol_sha1) {
  if (!g_porcelain) return;
  static const char* const vk[] = {"us", "undub", "custom"};
  json_begin("disc");
  json_s("role", role);
  json_s("path", path);
  json_s("stage", stage);
  json_s("format", disc_format(d));
  json_s("id", disc_game_id(d));
  json_s("title", disc_title(d));
  json_i("disc", disc_number(d));
  json_i("revision", disc_revision(d));
  json_b("needs_key", disc_needs_key(d));
  if (!strcmp(stage, "full")) {
    json_s("version", vk[version]);
    json_s("dol_sha1", dol_sha1);
    json_i("files", disc_file_count(d));
    json_i("bytes", (long long)disc_total_file_bytes(d));
  }
  json_end();
}

static disc* identify_disc(const char* path, image* im, const char* role) {
  char err[512];
  if (plat_file_size(path) < 0) DIE("not-image", "the disc image '%s' does not exist (or is a folder)", path);
  disc* d = disc_open(path, err, sizeof err);
  if (!d) DIE("not-image", "%s\n       file: %s", err, path);
  const char* want_id = mf("game_id", "SAKENS");
  say("  image:    %s (%s)", path, disc_format(d));
  say("  disc:     %s  \"%s\"  disc %d, revision %d", disc_game_id(d), disc_title(d), disc_number(d), disc_revision(d));
  if (strcmp(disc_game_id(d), want_id) != 0) { // the disc header is not encrypted: no key needed to say this
    const char* id = disc_game_id(d);
    const char* what = "a different game";
    if (!strncmp(id, "SAK", 3)) what = "another region's release of this game";
    DIE("wrong-game", "this image is %s (game ID %s).\n"
        "       Supported: the US Wii release \"Sakura Wars: So Long, My Love\", game ID %s.\n"
        "       Other regions and other games contain a different program and cannot be used.",
        what, id, want_id);
  }
  if (opt.header_only) { // --check-disc --header-only: what the unencrypted header says, nothing more
    emit_disc(role, path, d, "header", VER_OTHER, "");
    say("  the image is the right game; reading it %s.", disc_needs_key(d) ? "needs the Wii common key" : "needs no key");
    im->d = d;
    snprintf(im->path, sizeof im->path, "%s", path);
    return d;
  }
  if (disc_needs_key(d)) {
    uint8_t key[16];
    const char* from = get_common_key(key);
    int rc = disc_unlock(d, key);
    memset(key, 0, sizeof key);
    if (rc != 0) DIE("not-image", "%s\n       file: %s", disc_error(d), path);
    say("  key:      the Wii common key from %s (fingerprint matches; the image decrypts)", from);
  } else {
    if (disc_unlock(d, NULL) != 0) DIE("not-image", "%s\n       file: %s", disc_error(d), path);
    say("  key:      not needed, this image is not encrypted");
  }
  if (disc_read_dol(d, &g_dol, &g_dol_size) != 0) DIE("not-image", "cannot read main.dol from the image: %s", disc_error(d));
  uint8_t h[20];
  char hex[41];
  sha1_ctx c;
  sha1_init(&c);
  sha1_update(&c, g_dol, g_dol_size);
  sha1_final(&c, h);
  hex_string(h, 20, hex);
  say("  main.dol: %u bytes, SHA-1 %s", (unsigned)g_dol_size, hex);
  if (getenv("SWV_INSTALL_DUMP_DOL")) { // support aid: write the image's main.dol to the named file
    FILE* df = plat_fopen(getenv("SWV_INSTALL_DUMP_DOL"), "wb");
    if (df) { fwrite(g_dol, 1, g_dol_size, df); fclose(df); }
  }
  const char* want = mf("dol_sha1", "");
  im->version = VER_OTHER;
  if (!strcmp(hex, mf("undub_dol_sha1", "5fd99ac89aaa6251d393436af581bdc585397eab"))) im->version = VER_UNDUB;
  if (strcmp(hex, want) != 0) {
    // A modified program. What the build takes from main.dol are the byte ranges of assets.txt; if those are
    // the original bytes the build is exactly the same, and the image is accepted with a warning that code
    // changes of the mod are not part of the PC build. Anything else (other revision, bad dump) is refused.
    char ah[41] = "";
    int same_inputs = (long)g_dol_size == atol(mf("dol_size", "0")) && dol_assets_hash(ah) && !strcmp(ah, mf("assets_sha1", "-"));
    if (!same_inputs || !strcmp(mf("allow_modified_dol", "1"), "0"))
      DIE("modified-dol", "the program on this disc (main.dol) is not the supported version.\n"
          "       expected SHA-1 %s (US release, revision 0)\n"
          "       found    SHA-1 %s\n"
          "       The image is another revision, a code-patched (modded) image, or a bad dump. The port is built\n"
          "       from a decompilation of exactly that program, so only an image with the original main.dol works.%s",
          want, hex, same_inputs ? "\n       (This installer is configured to refuse modified programs.)" : "");
    char key[64];
    snprintf(key, sizeof key, "known_dol.%s", hex);
    const char* known = mf(key, "");
    if (*known)
      // a patch the port knows and covers itself (manifest: known_dol.<sha1>=description)
      say("  note:     the program on this image (main.dol) is modified: %s.\n"
          "            The parts of it the build uses are the original ones, so the image is accepted. The PC\n"
          "            game is built from the source of the original program, which covers this patch.", known);
    else
      say("  WARNING:  the program on this image (main.dol) is MODIFIED.\n"
          "            The parts of it the build uses are the original ones, so the image is accepted. But the PC\n"
          "            game is built from the source of the ORIGINAL program: code changes made by the mod are NOT\n"
          "            part of it. The mod's data files are used as they are.");
  }
  char lh[41];
  list_hash(d, lh);
  say("  files:    %d files, %.2f GB, list hash %s", disc_file_count(d), (double)disc_total_file_bytes(d) / 1e9, lh);
  const char* retail = mf("retail_list_sha1", "");
  if (*retail && strcmp(retail, lh) != 0)
    say("  note:     the file list differs from the retail disc: the image's data is modified (for example an undub).\n"
        "            The data is used as it is on the image; whether the port runs with it is not checked here.");
  else if (*retail && !strcmp(hex, want)) {
    say("  the image matches the supported retail disc (game ID, program, file list).");
    im->version = VER_US;
  }
  say("  version:  %s", k_ver_name[im->version]);
  emit_disc(role, path, d, "full", im->version, hex);
  im->d = d;
  snprintf(im->path, sizeof im->path, "%s", path);
  im->dol = g_dol;
  im->dol_size = g_dol_size;
  return d;
}

// ---------------------------------------------------------------- step 2: extract files/
static void mkparent(const char* path) {
  char tmp[PATH_MAX_LEN];
  snprintf(tmp, sizeof tmp, "%s", path);
  char* s = strrchr(tmp, PATH_SEP);
  if (s) { *s = 0; plat_mkdirs(tmp); }
}

// Output path of a disc file. The disc's names are ASCII except for stray files the game never opens (one
// Shift-JIS named Windows shortcut on the retail disc); bytes outside ASCII become '_' so that the name is valid
// on every file system.
static int g_renamed;
static void out_path(char* out, size_t n, const char* data_root, const char* disc_path, int count) {
  char tmp[1100];
  snprintf(tmp, sizeof tmp, "%s", disc_path);
  int changed = 0;
  for (char* p = tmp; *p; p++)
    if ((unsigned char)*p >= 0x80 || *p == '?' || *p == '*' || *p == '"' || *p == '<' || *p == '>' || *p == '|') { *p = '_'; changed = 1; }
  if (changed && count) g_renamed++;
  join(out, n, data_root, tmp);
}

static void extract_files(disc* d, const char* data_root) {
  int n = disc_file_count(d), done_files = 0, skipped = 0;
  uint64_t total = disc_total_file_bytes(d), done = 0, written = 0;
  double t0 = plat_now(), last = 0;
  size_t bufsz = 0x7C00 * 64;
  uint8_t* buf = (uint8_t*)malloc(bufsz);
  for (int i = 0; i < n; i++) {
    const disc_file* f = disc_file_at(d, i);
    char out[PATH_MAX_LEN], part[PATH_MAX_LEN];
    out_path(out, sizeof out, data_root, f->path, 1);
    if (!opt.force && plat_file_size(out) == (int64_t)f->size) {
      done += f->size; skipped++; done_files++;
      continue;
    }
    mkparent(out);
    snprintf(part, sizeof part, "%s.part", out);
    FILE* o = plat_fopen(part, "wb");
    if (!o) DIE("write", "cannot create %s (is the destination writable?)", part);
    uint64_t left = f->size, off = f->offset;
    while (left) {
      // read up to the end of a cluster first, so that later reads are cluster aligned
      size_t take = left < bufsz ? (size_t)left : bufsz;
      if (disc_part_read(d, off, buf, take) != 0) DIE("not-image", "reading %s from the image failed: %s", f->path, disc_error(d));
      if (fwrite(buf, 1, take, o) != take) { fclose(o); DIE("write", "writing %s failed (disk full?)", out); }
      left -= take; off += take; done += take; written += take;
      double now = plat_now();
      if (now - last > 0.25) {
        last = now;
        double rate = (double)written / (now - t0 + 0.001);
        const char* item = strrchr(f->path, '/') ? strrchr(f->path, '/') + 1 : f->path;
        progress("  extracting  %5.1f%%  %6.0f / %.0f MB  %4.0f MB/s  %s", 100.0 * (double)done / (double)(total ? total : 1),
                 (double)done / 1e6, (double)total / 1e6, rate / 1e6, item);
        prog("extract", (double)done, (double)total, "bytes", rate, rate > 0 ? (double)(total - done) / rate : -1, f->path);
        if (cancel_now()) { fclose(o); do_cancel(); } // a .part file is left; the next run writes it again
      }
    }
    if (fclose(o) != 0) DIE("write", "writing %s failed (disk full?)", out);
    if (plat_rename(part, out) != 0) DIE("write", "cannot rename %s", part);
    done_files++;
  }
  prog("extract", (double)total, (double)total, "bytes", 0, 0, "");
  free(buf);
  // every file must now exist with the size the disc's file table gives
  for (int i = 0; i < n; i++) {
    const disc_file* f = disc_file_at(d, i);
    char out[PATH_MAX_LEN];
    out_path(out, sizeof out, data_root, f->path, 0);
    if (plat_file_size(out) != (int64_t)f->size) DIE("write", "%s has the wrong size after extraction", out);
  }
  for (int i = 0; i < disc_dir_count(d); i++) { // also the empty ones
    char out[PATH_MAX_LEN];
    out_path(out, sizeof out, data_root, disc_dir_at(d, i), 0);
    plat_mkdirs(out);
  }
  if (g_renamed) say("  note: %d file(s) with non-ASCII names were stored with '_' in place of those characters", g_renamed);
  say("  %d files, %.2f GB in %.0f s (%d already present, sizes checked against the disc's file table)", done_files,
      (double)total / 1e9, plat_now() - t0, skipped);
}

// ---------------------------------------------------------------- step 2b: the second game version (overlay)
// The second image is not extracted as a whole: only its files whose content differs from the base tree are
// stored, in DEST/data/<version>-files, with a list (swv-overlay.txt) that the game checks before it offers that
// version. Which files differ is found by comparing every file of the image with the base file, byte for byte;
// nothing is assumed about names.
#define OVERLAY_LIST "swv-overlay.txt"

// 0: the image's file equals the host file; 1: it differs (or the host file is missing / has another size).
static int image_file_differs(disc* d, const disc_file* f, const char* host, uint8_t* buf, uint8_t* buf2, size_t bufsz, uint64_t* read_bytes) {
  if (plat_file_size(host) != (int64_t)f->size) return 1;
  FILE* h = plat_fopen(host, "rb");
  if (!h) return 1;
  uint64_t left = f->size, off = f->offset;
  int differs = 0;
  while (left && !differs) {
    size_t take = left < bufsz ? (size_t)left : bufsz;
    if (disc_part_read(d, off, buf, take) != 0) die("reading %s from the image failed: %s", f->path, disc_error(d));
    if (fread(buf2, 1, take, h) != take || memcmp(buf, buf2, take) != 0) differs = 1;
    left -= take; off += take; *read_bytes += take;
  }
  fclose(h);
  return differs;
}

struct prune_ctx { const char* root; const char* rel; char** keep; int nkeep; int removed; };
static int keep_cmp(const void* a, const void* b) { return strcmp(*(char* const*)a, *(char* const*)b); }
static void prune_cb(const char* name, int is_dir, void* u) {
  struct prune_ctx* c = (struct prune_ctx*)u;
  char rel[PATH_MAX_LEN], full[PATH_MAX_LEN];
  if (c->rel[0]) snprintf(rel, sizeof rel, "%s/%s", c->rel, name);
  else snprintf(rel, sizeof rel, "%s", name);
  join(full, sizeof full, c->root, rel);
#ifdef _WIN32
  for (char* q = full; *q; q++) if (*q == '/') *q = PATH_SEP;
#endif
  if (is_dir) {
    struct prune_ctx sub = *c;
    sub.rel = rel;
    sub.removed = 0;
    plat_list_dir(full, prune_cb, &sub);
    c->removed += sub.removed;
    return;
  }
  if (!c->rel[0] && (!strcmp(name, OVERLAY_LIST) || !strcmp(name, OVERLAY_LIST ".part"))) return;
  const char* key = rel;
  if (!bsearch(&key, c->keep, (size_t)c->nkeep, sizeof(char*), keep_cmp)) {
    plat_remove_file(full);
    c->removed++;
  }
}

// Returns 1 when the overlay is complete. `need` (may be NULL): only compare, add the bytes that would be written.
static int install_overlay(image* im, const char* base_root, const char* over_root, int base_version, uint64_t* need) {
  disc* d = im->d;
  int n = disc_file_count(d), ndiff = 0, present = 0;
  uint64_t total = disc_total_file_bytes(d), done = 0, rd = 0, diff_bytes = 0;
  double t0 = plat_now(), last = 0;
  size_t bufsz = 0x7C00 * 64;
  uint8_t* buf = (uint8_t*)malloc(bufsz);
  uint8_t* buf2 = (uint8_t*)malloc(bufsz);
  char* differs = (char*)calloc((size_t)n + 1, 1); // 1: differs from base; 2: and already in the overlay
  for (int i = 0; i < n; i++) {
    const disc_file* f = disc_file_at(d, i);
    char host[PATH_MAX_LEN], over[PATH_MAX_LEN];
    out_path(host, sizeof host, base_root, f->path, 0);
    if (image_file_differs(d, f, host, buf, buf2, bufsz, &rd)) {
      differs[i] = 1;
      ndiff++;
      diff_bytes += f->size;
      out_path(over, sizeof over, over_root, f->path, 0);
      if (!opt.force && !image_file_differs(d, f, over, buf, buf2, bufsz, &rd)) { differs[i] = 2; present++; }
      else if (need) *need += f->size;
    }
    done += f->size;
    double now = plat_now();
    if (now - last > 0.25) {
      last = now;
      double rate = (double)rd / (now - t0 + 0.001);
      progress("  comparing   %5.1f%%  %6.0f / %.0f MB  %4.0f MB/s  %d differ  %s", 100.0 * (double)done / (double)(total ? total : 1),
               (double)done / 1e6, (double)total / 1e6, rate / 1e6, ndiff, strrchr(f->path, '/') ? strrchr(f->path, '/') + 1 : f->path);
      prog(need ? "checks" : "overlay", (double)done, (double)total, "bytes", rate, rate > 0 ? (double)(total - done) / rate : -1, f->path);
      check_cancel();
    }
  }
  say("  compared %d files with the installed %s data in %.0f s: %d differ (%.2f GB)%s", n, k_ver_name[base_version], plat_now() - t0,
      ndiff, (double)diff_bytes / 1e9, present ? ", some already installed" : "");
  if (need) { free(buf); free(buf2); free(differs); return 0; }
  if (ndiff == 0) {
    say("  the two images hold the same data: there is no second version to install");
    free(buf); free(buf2); free(differs);
    return 0;
  }
  // the list is taken away first: an interrupted run leaves an overlay the game does not use
  char list[PATH_MAX_LEN], list_part[PATH_MAX_LEN];
  join(list, sizeof list, over_root, OVERLAY_LIST);
  snprintf(list_part, sizeof list_part, "%s.part", list);
  plat_mkdirs(over_root);
  plat_remove_file(list);
  uint64_t written = 0, towrite = 0;
  for (int i = 0; i < n; i++) if (differs[i] == 1) towrite += disc_file_at(d, i)->size;
  t0 = plat_now();
  for (int i = 0; i < n; i++) {
    if (differs[i] != 1) continue;
    const disc_file* f = disc_file_at(d, i);
    char out[PATH_MAX_LEN], part[PATH_MAX_LEN];
    out_path(out, sizeof out, over_root, f->path, 0);
    mkparent(out);
    snprintf(part, sizeof part, "%s.part", out);
    FILE* o = plat_fopen(part, "wb");
    if (!o) DIE("write", "cannot create %s (is the destination writable?)", part);
    uint64_t left = f->size, off = f->offset;
    while (left) {
      size_t take = left < bufsz ? (size_t)left : bufsz;
      if (disc_part_read(d, off, buf, take) != 0) DIE("not-image", "reading %s from the image failed: %s", f->path, disc_error(d));
      if (fwrite(buf, 1, take, o) != take) { fclose(o); DIE("write", "writing %s failed (disk full?)", out); }
      left -= take; off += take; written += take;
      double now = plat_now();
      if (now - last > 0.25) {
        last = now;
        double rate = (double)written / (now - t0 + 0.001);
        progress("  extracting  %5.1f%%  %6.0f / %.0f MB  %4.0f MB/s  %s", 100.0 * (double)written / (double)(towrite ? towrite : 1),
                 (double)written / 1e6, (double)towrite / 1e6, rate / 1e6, strrchr(f->path, '/') ? strrchr(f->path, '/') + 1 : f->path);
        prog("overlay", (double)written, (double)towrite, "bytes", rate, rate > 0 ? (double)(towrite - written) / rate : -1, f->path);
        if (cancel_now()) { fclose(o); do_cancel(); }
      }
    }
    if (fclose(o) != 0) DIE("write", "writing %s failed (disk full?)", out);
    if (plat_rename(part, out) != 0) DIE("write", "cannot rename %s", part);
  }
  // files of an earlier overlay that are not part of this one must go: the game takes every file it finds there
  char** keep = (char**)malloc(sizeof(char*) * (size_t)(ndiff + 1));
  int nkeep = 0;
  for (int i = 0; i < n; i++) {
    if (!differs[i]) continue;
    char tmp[PATH_MAX_LEN];
    out_path(tmp, sizeof tmp, "", disc_file_at(d, i)->path, 0);
    char* rel = tmp;
    while (*rel == PATH_SEP || *rel == '/') rel++;
    for (char* q = rel; *q; q++) if (*q == '\\') *q = '/';
    keep[nkeep++] = xstrdup(rel);
  }
  qsort(keep, (size_t)nkeep, sizeof(char*), keep_cmp);
  struct prune_ctx pc = {over_root, "", keep, nkeep, 0};
  plat_list_dir(over_root, prune_cb, &pc);
  // the list: sizes are checked again from disk, then "complete" is the last line
  FILE* lf = plat_fopen(list_part, "wb");
  if (!lf) die("cannot write %s", list_part);
  fprintf(lf, "# Sakura Wars V PC port: files of the %s version that differ from the installed %s data.\n"
              "# Written by swv-install; the game uses this folder only if every file listed is present.\n"
              "version=%s\nbase=%s\n", k_ver_key[im->version], k_ver_key[base_version], k_ver_key[im->version], k_ver_key[base_version]);
  int listed = 0;
  for (int i = 0; i < n; i++) {
    if (!differs[i]) continue;
    const disc_file* f = disc_file_at(d, i);
    char out[PATH_MAX_LEN], tmp[PATH_MAX_LEN];
    out_path(out, sizeof out, over_root, f->path, 0);
    if (plat_file_size(out) != (int64_t)f->size) die("%s has the wrong size after extraction", out);
    out_path(tmp, sizeof tmp, "", f->path, 0);
    char* rel = tmp;
    while (*rel == PATH_SEP || *rel == '/') rel++;
    for (char* q = rel; *q; q++) if (*q == '\\') *q = '/';
    fprintf(lf, "F %llu %s\n", (unsigned long long)f->size, rel);
    listed++;
  }
  fprintf(lf, "complete=%d\n", listed);
  if (fclose(lf) != 0 || plat_rename(list_part, list) != 0) die("cannot write %s", list);
  say("  %d files of the %s version, %.2f GB, in %s (%d written now in %.0f s%s)", listed, k_ver_key[im->version], (double)diff_bytes / 1e9,
      over_root, listed - present, plat_now() - t0, pc.removed ? "; files of an older overlay removed" : "");
  for (int i = 0; i < nkeep; i++) free(keep[i]);
  free(keep); free(buf); free(buf2); free(differs);
  return 1;
}

// 1 if the folder holds a complete overlay list for (version, base).
static int overlay_complete(const char* over_root, int version, int base_version) {
  char list[PATH_MAX_LEN], want[64];
  join(list, sizeof list, over_root, OVERLAY_LIST);
  char* t = read_text(list, NULL);
  if (!t) return 0;
  snprintf(want, sizeof want, "version=%s\n", k_ver_key[version]);
  int ok = strstr(t, want) != NULL;
  snprintf(want, sizeof want, "base=%s\n", k_ver_key[base_version]);
  ok = ok && strstr(t, want) != NULL && strstr(t, "\ncomplete=") != NULL;
  free(t);
  return ok;
}

// ---------------------------------------------------------------- step 3: asset includes from main.dol
static uint32_t rd_be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static const uint8_t* dol_at(uint32_t addr, uint32_t size) {
  for (int i = 0; i < 18; i++) {
    uint32_t off = rd_be32(g_dol + 4 * i), a = rd_be32(g_dol + 0x48 + 4 * i), sz = rd_be32(g_dol + 0x90 + 4 * i);
    if (sz && addr >= a && (uint64_t)addr + size <= (uint64_t)a + sz && (uint64_t)off + (addr - a) + size <= g_dol_size)
      return g_dol + off + (addr - a);
  }
  return NULL;
}
static int write_if_changed(const char* path, const char* data, size_t len) {
  size_t old_len;
  char* old = read_text(path, &old_len);
  int same = old && old_len == len && !memcmp(old, data, len);
  free(old);
  if (same) return 0;
  mkparent(path);
  FILE* f = plat_fopen(path, "wb");
  if (!f || fwrite(data, 1, len, f) != len || fclose(f) != 0) die("cannot write %s", path);
  return 1;
}
static void gen_assets(const char* payload, const char* inc_dir) {
  char p[PATH_MAX_LEN];
  join(p, sizeof p, payload, "assets.txt");
  char* text = read_text(p, NULL);
  if (!text) die("payload file missing: %s", p);
  char** lines;
  int n = split_lines(text, &lines), total = 0;
  for (int i = 0; i < n; i++) {
    char name[256];
    unsigned addr, size;
    if (sscanf(lines[i], "%255s %x %x", name, &addr, &size) != 3) die("bad line in assets.txt: %s", lines[i]);
    const uint8_t* src = dol_at(addr, size);
    if (!src) die("main.dol has no data at 0x%08X (+0x%X)", addr, size);
    // dtk's "raw" header format: 0xHH, 16 per line
    char* out = (char*)malloc((size_t)size * 6 + 1);
    static const char hx[] = "0123456789ABCDEF";
    for (unsigned k = 0; k < size; k++) {
      char* o = out + (size_t)k * 6;
      o[0] = '0'; o[1] = 'x'; o[2] = hx[src[k] >> 4]; o[3] = hx[src[k] & 15]; o[4] = ',';
      o[5] = (k % 16 == 15 || k == size - 1) ? '\n' : ' ';
    }
    char path[PATH_MAX_LEN];
    join(path, sizeof path, inc_dir, name);
    write_if_changed(path, out, (size_t)size * 6);
    free(out);
    total += (int)size;
  }
  say("  %d asset includes written from main.dol (%d bytes of the program's data section)", n, total);
  free(lines);
  free(text);
}

// ---------------------------------------------------------------- step 4: compile
typedef struct { char* src; int cxx; char obj[PATH_MAX_LEN]; char log[PATH_MAX_LEN]; } tu;

static void show_file_tail(const char* path, int max_lines) {
  char* t = read_text(path, NULL);
  if (!t) return;
  char* p = t + strlen(t);
  int lines = 0;
  while (p > t && lines <= max_lines) {
    p--;
    if (*p == '\n') lines++;
  }
  if (p > t) p++;
  say("%s", p);
  free(t);
}

static char g_cc[PATH_MAX_LEN], g_ld[PATH_MAX_LEN];

// the compilers running at the moment (stopped when the run is cancelled)
static plat_proc* g_running_procs;
static int* g_running_n;
static void kill_running(void) {
  if (!g_running_procs || !g_running_n) return;
  for (int i = 0; i < *g_running_n; i++) plat_kill(g_running_procs[i]);
  *g_running_n = 0;
}

static void resolve_tool(const char* override, const char* key, const char* payload, char* out, size_t n) {
  const char* name = override ? override : mf(key, "");
  if (!*name) { out[0] = 0; return; }
  if (!override && (strchr(name, '/') || strchr(name, '\\'))) { // bundled: relative to the installer folder
    char base[PATH_MAX_LEN];
    join(base, sizeof base, payload, name);
    if (plat_file_size(base) < 0) DIE("tools", "the bundled tool %s is missing from the installer folder", base);
    snprintf(out, n, "%s", base);
    return;
  }
  if (!plat_find_program(name, out, n)) {
    const char* help = mf("toolchain_help", "");
    DIE("tools", "the program '%s' was not found.%s%s", name, *help ? "\n       " : "", help);
  }
}

static const char* fwd(const char* path, char* tmp, size_t n) { // forward slashes for response files
  snprintf(tmp, n, "%s", path);
  for (char* p = tmp; *p; p++)
    if (*p == '\\') *p = '/';
  return tmp;
}

// inside a double-quoted response file argument: backslash and quote are escaped (they cannot occur in the
// forward-slash form of a Windows path)
static const char* rsp_esc(const char* in, char* out, size_t n) {
  size_t o = 0;
  for (; *in && o + 2 < n; in++) {
    if (*in == '"' || *in == '\\') out[o++] = '\\';
    out[o++] = *in;
  }
  out[o] = 0;
  return out;
}

static int run_wait(const char* const* argv, const char* cwd, const char* log, double timeout, const char* const* env) {
  plat_proc p = plat_spawn(argv, cwd, log, env);
  if (!p) return -1000;
  int code = -1;
  if (plat_wait_any(&p, 1, &code, timeout) < 0) { plat_kill(p); return -1001; }
  return code;
}

static void preflight(const char* payload, const char* build) {
  char rsp[PATH_MAX_LEN], src[PATH_MAX_LEN], exe[PATH_MAX_LEN], log[PATH_MAX_LEN];
  join(rsp, sizeof rsp, payload, "preflight.rsp");
  if (plat_file_size(rsp) < 0) return; // bundled toolchain: nothing to probe
  join(src, sizeof src, build, "preflight.c");
  join(exe, sizeof exe, build, "preflight" EXE_SUFFIX);
  join(log, sizeof log, build, "preflight.log");
  write_if_changed(src, "int main(void) { return 0; }\n", 29);
  char at[PATH_MAX_LEN + 1];
  snprintf(at, sizeof at, "@%s", rsp);
  const char* argv[] = {g_cc, at, src, "-o", exe, NULL};
  int rc = run_wait(argv, payload, log, 120, NULL);
  if (rc == 0) {
    const char* run[] = {exe, NULL};
    rc = run_wait(run, NULL, log, 30, NULL);
    if (rc == 0) return;
    say("\nA 32-bit test program was built but does not start (exit code %d).", rc);
  } else {
    say("\nThe compiler cannot build a 32-bit program that uses the libraries the game needs:");
    show_file_tail(log, 12);
  }
  char help[PATH_MAX_LEN];
  join(help, sizeof help, payload, "preflight_help.txt");
  char* h = read_text(help, NULL);
  DIE("tools", "the build environment is incomplete.\n%s", h ? h : "");
}

static void compile_all(const char* payload, const char* build, const char* inc_dir, tu** out_tus, int* out_n) {
  char p[PATH_MAX_LEN];
  join(p, sizeof p, payload, "tus.txt");
  char* text = read_text(p, NULL);
  if (!text) die("payload file missing: %s", p);
  char** lines;
  int n = split_lines(text, &lines);
  tu* tus = (tu*)calloc((size_t)n, sizeof(tu));
  char objdir[PATH_MAX_LEN], logdir[PATH_MAX_LEN], mfp[PATH_MAX_LEN];
  join(objdir, sizeof objdir, build, "obj");
  join(logdir, sizeof logdir, build, "log");
  plat_mkdirs(objdir);
  plat_mkdirs(logdir);
  join(mfp, sizeof mfp, payload, "manifest.txt");
  int64_t newest_input = plat_mtime(mfp);
  int cl = !strcmp(mf("cc_mode", "gnu"), "cl");
  const char* objext = cl ? ".obj" : ".o";

  int todo = 0;
  int* queue = (int*)malloc(sizeof(int) * (size_t)n);
  for (int i = 0; i < n; i++) {
    char lang[16], src[1024];
    if (sscanf(lines[i], "%15s %1023s", lang, src) != 2) die("bad line in tus.txt: %s", lines[i]);
    tus[i].src = xstrdup(src);
    tus[i].cxx = !strcmp(lang, "cxx");
    const char* base = strrchr(src, '/');
    base = base ? base + 1 : src;
    char name[512];
    snprintf(name, sizeof name, "%04d_%s%s", i, base, objext);
    join(tus[i].obj, sizeof tus[i].obj, objdir, name);
    snprintf(name, sizeof name, "%04d.txt", i);
    join(tus[i].log, sizeof tus[i].log, logdir, name);
    if (opt.force || plat_file_size(tus[i].obj) <= 0 || plat_mtime(tus[i].obj) < newest_input) queue[todo++] = i;
  }
  int jobs = opt.jobs > 0 ? opt.jobs : plat_cpu_count();
  if (jobs > 60) jobs = 60;
  if (jobs < 1) jobs = 1;
  say("  %d translation units, %d to compile (%d up to date), %d parallel jobs", n, todo, n - todo, jobs);

  char rsp_c[PATH_MAX_LEN + 1], rsp_cxx[PATH_MAX_LEN + 1], incflag[PATH_MAX_LEN + 3];
  snprintf(rsp_c, sizeof rsp_c, "@cflags_c.rsp");
  snprintf(rsp_cxx, sizeof rsp_cxx, "@cflags_cxx.rsp");
  snprintf(incflag, sizeof incflag, "-I%s", inc_dir);

  plat_proc* procs = (plat_proc*)calloc((size_t)jobs, sizeof(plat_proc));
  int* owner = (int*)calloc((size_t)jobs, sizeof(int));
  char (*tmpobj)[PATH_MAX_LEN] = (char (*)[PATH_MAX_LEN])calloc((size_t)jobs, PATH_MAX_LEN);
  char (*foarg)[PATH_MAX_LEN + 8] = (char (*)[PATH_MAX_LEN + 8])calloc((size_t)jobs, PATH_MAX_LEN + 8);
  int running = 0, next = 0, finished = 0, failed = 0;
  double t0 = plat_now(), last = 0;
  g_running_procs = procs;
  g_running_n = &running;
  g_on_cancel = kill_running; // the .tmp objects of stopped compilers are never renamed: compiled again next time
  while (next < todo || running) {
    if (cancel_now()) do_cancel();
    while (running < jobs && next < todo && !failed) {
      int i = queue[next++];
      int slot = running;
      snprintf(tmpobj[slot], PATH_MAX_LEN, "%s.tmp", tus[i].obj);
      const char* argv[16];
      int a = 0;
      argv[a++] = g_cc;
      if (cl) {
        argv[a++] = "--driver-mode=cl";
        argv[a++] = tus[i].cxx ? rsp_cxx : rsp_c;
        argv[a++] = incflag;
        snprintf(foarg[slot], PATH_MAX_LEN + 8, "/Fo%s", tmpobj[slot]);
        argv[a++] = foarg[slot];
        argv[a++] = "-c";
        argv[a++] = "--";
        argv[a++] = tus[i].src;
      } else {
        argv[a++] = tus[i].cxx ? rsp_cxx : rsp_c;
        argv[a++] = incflag;
        argv[a++] = "-o";
        argv[a++] = tmpobj[slot];
        argv[a++] = "-c";
        argv[a++] = tus[i].src;
      }
      argv[a] = NULL;
      procs[slot] = plat_spawn(argv, payload, tus[i].log, NULL);
      if (!procs[slot]) die("cannot start the compiler %s", g_cc);
      owner[slot] = i;
      running++;
    }
    if (!running) break;
    int code = 0;
    int slot = plat_wait_any(procs, running, &code, -1);
    if (slot < 0) die("waiting for the compiler failed");
    int i = owner[slot];
    char done_tmp[PATH_MAX_LEN];
    snprintf(done_tmp, sizeof done_tmp, "%s", tmpobj[slot]);
    // compact the slot arrays
    running--;
    procs[slot] = procs[running];
    owner[slot] = owner[running];
    memcpy(tmpobj[slot], tmpobj[running], PATH_MAX_LEN);
    finished++;
    if (code != 0 || plat_file_size(done_tmp) <= 0) {
      if (!failed) {
        say("\ncompiling %s failed (exit code %d):", tus[i].src, code);
        show_file_tail(tus[i].log, 30);
      }
      failed++;
      plat_remove_file(done_tmp);
      continue;
    }
    if (plat_rename(done_tmp, tus[i].obj) != 0) die("cannot rename %s", done_tmp);
    plat_remove_file(tus[i].log);
    double el = plat_now() - t0;
    progress("  compiling  %4d / %d  %3.0f s elapsed, about %3.0f s left   %s", finished, todo, el,
             el / finished * (todo - finished), strrchr(tus[i].src, '/') ? strrchr(tus[i].src, '/') + 1 : tus[i].src);
    if (plat_now() - last > 0.2 || finished == todo) {
      last = plat_now();
      prog("compile", finished, todo, "units", finished / (el + 0.001), el / finished * (todo - finished), tus[i].src);
    }
  }
  g_on_cancel = NULL;
  g_running_procs = NULL;
  g_running_n = NULL;
  if (failed)
    DIE("compile", "%d translation unit(s) did not compile. The compiler output is in %s.\n"
        "       This should not happen with an unmodified installer: please report it with DEST/install.log.",
        failed, logdir);
  if (todo) say("  compiled %d translation units in %.0f s", todo, plat_now() - t0);
  free(queue); free(procs); free(owner); free(tmpobj); free(foarg); free(lines); free(text);
  *out_tus = tus;
  *out_n = n;
}

// SHA-256 over the game objects, except the translation units named in the manifest's objects_sha256_skip (their
// index in tus.txt, comma separated): the ones that #include the asset data taken from the player's main.dol. The
// packager may have built its reference without that data (a release pipeline has no disc), so the hash covers
// the rest, and assets_sha1 has already checked the dol bytes those units are built from.
static int skip_tu(int i) {
  const char* s = mf("objects_sha256_skip", "");
  while (*s) {
    if (atoi(s) == i) return 1;
    s = strchr(s, ',');
    if (!s) break;
    s++;
  }
  return 0;
}
static void objects_hash(tu* tus, int n, char out[65]) {
  sha256_ctx c;
  sha256_init(&c);
  for (int i = 0; i < n; i++) {
    if (skip_tu(i)) continue;
    size_t len;
    FILE* f = plat_fopen(tus[i].obj, "rb");
    if (!f) die("cannot read %s", tus[i].obj);
    uint8_t buf[65536];
    while ((len = fread(buf, 1, sizeof buf, f)) > 0) sha256_update(&c, buf, len);
    fclose(f);
  }
  uint8_t h[32];
  sha256_final(&c, h);
  hex_string(h, 32, out);
}

// ---------------------------------------------------------------- step 5: link
static void link_game(const char* payload, const char* build, const char* dest, tu* tus, int n) {
  char p[PATH_MAX_LEN], objs[PATH_MAX_LEN], rsp[PATH_MAX_LEN], log[PATH_MAX_LEN], out[PATH_MAX_LEN], tmp[PATH_MAX_LEN], tmp2[PATH_MAX_LEN * 2];
  join(objs, sizeof objs, build, "objs.rsp");
  FILE* f = plat_fopen(objs, "wb");
  if (!f) die("cannot write %s", objs);
  for (int i = 0; i < n; i++) fprintf(f, "\"%s\"\n", rsp_esc(fwd(tus[i].obj, tmp, sizeof tmp), tmp2, sizeof tmp2));
  fclose(f);

  join(p, sizeof p, payload, "link.rsp");
  char* text = read_text(p, NULL);
  if (!text) die("payload file missing: %s", p);
  join(out, sizeof out, dest, mf("game_out", "sakurawars5"));
  join(rsp, sizeof rsp, build, "link.rsp");
  f = plat_fopen(rsp, "wb");
  if (!f) die("cannot write %s", rsp);
  char** lines;
  int nl = split_lines(text, &lines);
  for (int i = 0; i < nl; i++) {
    // placeholders: @OBJS@ (the object list), @OUT@ (the output file), @BUILD@ (the build folder). A line with a
    // placeholder is written as one quoted argument, so that folders with spaces work.
    const char* s = lines[i];
    int quoted = strstr(s, "@OBJS@") || strstr(s, "@OUT@") || strstr(s, "@BUILD@");
    if (quoted) fputc('"', f);
    while (*s) {
      if (!strncmp(s, "@OBJS@", 6)) { fprintf(f, "@%s", rsp_esc(fwd(objs, tmp, sizeof tmp), tmp2, sizeof tmp2)); s += 6; }
      else if (!strncmp(s, "@OUT@", 5)) { fprintf(f, "%s", rsp_esc(fwd(out, tmp, sizeof tmp), tmp2, sizeof tmp2)); s += 5; }
      else if (!strncmp(s, "@BUILD@", 7)) { fprintf(f, "%s", rsp_esc(fwd(build, tmp, sizeof tmp), tmp2, sizeof tmp2)); s += 7; }
      else fputc(*s++, f);
    }
    if (quoted) fputc('"', f);
    fputc('\n', f);
  }
  fclose(f);
  free(lines);
  free(text);

  join(log, sizeof log, build, "link.log");
  char at[PATH_MAX_LEN + 1];
  snprintf(at, sizeof at, "@%s", rsp);
  const char* tool = !strcmp(mf("link_cmd", "cc"), "ld") ? g_ld : g_cc;
  const char* argv[] = {tool, at, NULL};
  double t0 = plat_now();
  int rc = run_wait(argv, payload, log, 900, NULL);
  if (rc != 0 || plat_file_size(out) <= 0) {
    say("\nlinking failed (exit code %d):", rc);
    show_file_tail(log, 40);
    DIE("link", "the game could not be linked. See %s", log);
  }
  plat_chmod_exec(out);
  say("  linked %s (%.1f MB) in %.0f s", out, (double)plat_file_size(out) / 1e6, plat_now() - t0);
}

// ---------------------------------------------------------------- step 6: files of the installation
struct copy_ctx { const char* from; const char* to; int n; };
static void copy_cb(const char* name, int is_dir, void* u) {
  struct copy_ctx* c = (struct copy_ctx*)u;
  char a[PATH_MAX_LEN], b[PATH_MAX_LEN];
  join(a, sizeof a, c->from, name);
  join(b, sizeof b, c->to, name);
  if (is_dir) {
    struct copy_ctx sub = {a, b, 0};
    plat_mkdirs(b);
    plat_list_dir(a, copy_cb, &sub);
    c->n += sub.n;
    return;
  }
  if (plat_copy_file(a, b) != 0) die("cannot copy %s to %s", a, b);
  c->n++;
}
static void copy_dir(const char* payload, const char* sub, const char* dest) {
  char from[PATH_MAX_LEN];
  join(from, sizeof from, payload, sub);
  if (!plat_is_dir(from)) return;
  struct copy_ctx c = {from, dest, 0};
  plat_list_dir(from, copy_cb, &c);
}

// data= (the base tree), data_version= (which game version it is), overlay= (the folder with the other version's
// differing files, only when it is complete). Every other line is kept: the user's own (backend=...) and the
// settings the game writes itself (volumes, display, game_version). start_version: NULL keeps game_version= as it
// is, "" removes it, "us" / "undub" sets it.
static void write_ini(const char* dest, const char* data_root, const char* data_version, const char* overlay, const char* start_version) {
  char ini[PATH_MAX_LEN];
  size_t cap = 3 * PATH_MAX_LEN + 65536;
  char* text = (char*)malloc(cap);
  join(ini, sizeof ini, dest, "sakurawars5.ini");
  char* old = read_text(ini, NULL);
  int n = snprintf(text, cap, "data=%s\ndata_version=%s\ninstalled_with=%s\n", data_root, data_version, mf("release", "0.0.0"));
  if (overlay && *overlay) n += snprintf(text + n, cap - (size_t)n, "overlay=%s\n", overlay);
  if (start_version && *start_version) n += snprintf(text + n, cap - (size_t)n, "game_version=%s\n", start_version);
  if (old) {
    char** lines;
    int nl = split_lines(old, &lines);
    for (int i = 0; i < nl; i++)
      if (strncmp(lines[i], "data=", 5) != 0 && strncmp(lines[i], "data_version=", 13) != 0 && strncmp(lines[i], "overlay=", 8) != 0 &&
          strncmp(lines[i], "installed_with=", 15) != 0 &&
          !(start_version && !strncmp(lines[i], "game_version=", 13)) && (size_t)n + strlen(lines[i]) + 2 < cap)
        n += snprintf(text + n, cap - (size_t)n, "%s\n", lines[i]);
    free(lines);
    free(old);
  }
  FILE* f = plat_fopen(ini, "wb");
  if (!f) DIE("write", "cannot write %s", ini);
  fwrite(text, 1, (size_t)n, f);
  fclose(f);
  free(text);
}

// One value of an existing sakurawars5.ini ("" if absent). Returns a malloc'ed string.
static char* file_get(const char* path, const char* key);
static char* ini_get(const char* dest, const char* key) {
  char ini[PATH_MAX_LEN];
  join(ini, sizeof ini, dest, "sakurawars5.ini");
  return file_get(ini, key);
}
// one key=value of a text file ("" if absent; the last one counts). Returns a malloc'ed string.
static char* file_get(const char* path, const char* key) {
  char* old = read_text(path, NULL);
  char* out = xstrdup("");
  if (!old) return out;
  char** lines;
  int nl = split_lines(old, &lines);
  size_t kl = strlen(key);
  for (int i = 0; i < nl; i++)
    if (!strncmp(lines[i], key, kl) && lines[i][kl] == '=') { free(out); out = xstrdup(lines[i] + kl + 1); }
  free(lines);
  free(old);
  return out;
}

// ---------------------------------------------------------------- step 7: verify
static int verify(const char* build, const char* dest) {
  char exe[PATH_MAX_LEN], log[PATH_MAX_LEN], user[PATH_MAX_LEN];
  join(exe, sizeof exe, dest, mf("exe_name", "sakurawars5"));
  join(log, sizeof log, build, "verify.log");
  join(user, sizeof user, build, "verify-user");
  plat_mkdirs(user);
  char args[1024];
  snprintf(args, sizeof args, "%s", mf("verify_args", "--null --frames 600"));
  const char* argv[40];
  int a = 0;
  const char* runner = mf("verify_runner", ""); // set when a payload is installed with cross tools (wine)
  char runner_buf[256];
  if (*runner) { snprintf(runner_buf, sizeof runner_buf, "%s", runner); argv[a++] = runner_buf; }
  argv[a++] = exe;
  for (char* t = strtok(args, " "); t && a < 30; t = strtok(NULL, " ")) argv[a++] = t;
  argv[a++] = "--user-dir";  // the test run's saves, settings and caches stay out of the player's folder
  argv[a++] = user;
  argv[a] = NULL;
  const char* env[] = {"SDL_AUDIODRIVER=dummy", "SWV_NO_DIALOG=1", NULL};
  double t0 = plat_now();
  progress("  test run of the installed game (%s); its window may appear for a moment ...", mf("verify_args", ""));
  int rc = run_wait(argv, dest, log, atof(mf("verify_timeout", "300")), env);
  char* out = read_text(log, NULL);
  const char* marker = mf("verify_marker", "");
  int marker_ok = !*marker || (out && strstr(out, marker));
  if (rc == 0 && marker_ok) {
    say("  the installed game started, ran its main loop on your data and exited cleanly (%.0f s)", plat_now() - t0);
    free(out);
    plat_remove_tree(user);
    return 1;
  }
  if (rc == -1001) say("\nthe test run did not finish in time.");
  else if (rc == -1000) say("\nthe installed program could not be started.");
  else if (rc != 0) say("\nthe test run ended with exit code %d. Last lines of its output:", rc);
  else say("\nthe test run exited without reaching the game's main loop (expected '%s' in its output):", marker);
  show_file_tail(log, 25);
  free(out);
  return 0;
}

// ---------------------------------------------------------------- an existing installation
// DEST/.swv-install/installed.txt is written at the end of a successful build: which payload built the program.
// A later run that only adds or removes the second version does not rebuild a program that this payload built.
#define INSTALLED_FILE "installed.txt"

static void write_installed(const char* state, const char* objects_hash) {
  char p[PATH_MAX_LEN];
  join(p, sizeof p, state, INSTALLED_FILE);
  FILE* f = plat_fopen(p, "wb");
  if (!f) return;
  fprintf(f, "# written by swv-install when the program in this folder was built\npayload=%s\nexe=%s\nobjects_sha256=%s\ninstaller=%s\nrelease=%s\n",
          mf("version", "?"), mf("exe_name", "sakurawars5"), objects_hash, VERSION, mf("release", "0.0.0"));
  fclose(f);
}
static char* installed_get(const char* dest, const char* key) {
  char p[PATH_MAX_LEN], st[PATH_MAX_LEN];
  join(st, sizeof st, dest, ".swv-install");
  join(p, sizeof p, st, INSTALLED_FILE);
  return file_get(p, key);
}
// the program files of an installation are there (Windows: the exe and the game's DLL)
static int program_present(const char* dest) {
  char p[PATH_MAX_LEN];
  join(p, sizeof p, dest, mf("exe_name", "sakurawars5"));
  if (plat_file_size(p) <= 0) return 0;
  join(p, sizeof p, dest, mf("game_out", "sakurawars5"));
  return plat_file_size(p) > 0;
}
// the program there was built by this payload
static int program_current(const char* dest) {
  char* pv = installed_get(dest, "payload");
  int same = *pv && !strcmp(pv, mf("version", "?"));
  free(pv);
  return same && program_present(dest);
}

// The overlay list of a folder: 1 if it is complete (closed list, every file there with its size).
typedef struct { char version[32], base[32]; int files, missing, listed; long long bytes; int closed; } overlay_info;
static int overlay_check(const char* over_root, overlay_info* oi) {
  memset(oi, 0, sizeof *oi);
  char list[PATH_MAX_LEN];
  join(list, sizeof list, over_root, OVERLAY_LIST);
  char* t = read_text(list, NULL);
  if (!t) return 0;
  char** lines;
  int n = split_lines(t, &lines);
  for (int i = 0; i < n; i++) {
    const char* l = lines[i];
    if (!strncmp(l, "version=", 8)) snprintf(oi->version, sizeof oi->version, "%s", l + 8);
    else if (!strncmp(l, "base=", 5)) snprintf(oi->base, sizeof oi->base, "%s", l + 5);
    else if (!strncmp(l, "complete=", 9)) { oi->closed = 1; oi->listed = atoi(l + 9); }
    else if (l[0] == 'F' && l[1] == ' ') {
      char* end;
      long long size = strtoll(l + 2, &end, 10);
      if (*end != ' ') continue;
      char p[PATH_MAX_LEN];
      out_path(p, sizeof p, over_root, end + 1, 0);
      oi->files++;
      oi->bytes += size;
      if (plat_file_size(p) != size) oi->missing++;
    }
  }
  free(lines);
  free(t);
  return oi->closed && oi->listed == oi->files && oi->missing == 0;
}

static int version_of_key(const char* k) { return !strcmp(k, "undub") ? VER_UNDUB : !strcmp(k, "custom") ? VER_OTHER : VER_US; }

// the folder of the second version: overlay= of the ini, else data/<other>-files
static void overlay_dir(const char* dest, int base_version, char* out, size_t n) {
  char* ov = ini_get(dest, "overlay");
  if (*ov) snprintf(out, n, "%s", ov);
  else {
    char tmp[PATH_MAX_LEN], name[64];
    snprintf(name, sizeof name, "%s-files", k_ver_key[base_version == VER_US ? VER_UNDUB : VER_US]);
    join(tmp, sizeof tmp, dest, "data");
    join(out, n, tmp, name);
  }
  free(ov);
}

// --status --dest DIR
static void do_status(const char* dest) {
  char* data = ini_get(dest, "data");
  char* dv = ini_get(dest, "data_version");
  char* gv = ini_get(dest, "game_version");
  char* built = installed_get(dest, "payload");
  char probe[PATH_MAX_LEN], over[PATH_MAX_LEN];
  join(probe, sizeof probe, data, "DISK1");
  int base_tree = *data && plat_is_dir(probe);
  int base_version = version_of_key(*dv ? dv : "us");
  overlay_info oi;
  int complete = 0, has_overlay = 0;
  over[0] = 0;
  if (base_tree && base_version != VER_OTHER) {
    overlay_dir(dest, base_version, over, sizeof over);
    complete = overlay_check(over, &oi);
    has_overlay = plat_is_dir(over) && (oi.files || oi.closed);
  }
  int prog_ok = program_present(dest);
  if (g_porcelain) {
    json_begin("status");
    json_s("dest", dest);
    json_b("installation", base_tree);
    json_s("data", data);
    json_s("data_version", *dv ? dv : (base_tree ? "us" : ""));
    json_b("program", prog_ok);
    json_s("built_by", built);
    json_b("built_by_this", *built && !strcmp(built, mf("version", "?")));
    json_s("this_payload", mf("version", "?"));
    json_s("game_version", gv);
    json_b("overlay", has_overlay);
    if (has_overlay) {
      json_s("overlay_dir", over);
      json_s("overlay_version", oi.version);
      json_b("overlay_complete", complete);
      json_i("overlay_files", oi.files);
      json_i("overlay_missing", oi.missing);
      json_i("overlay_bytes", oi.bytes);
    }
    json_end();
  }
  if (!base_tree) say("  %s is not an installation of this port (no sakurawars5.ini with a data folder that has DISK1).", dest);
  else {
    say("  installation: %s", dest);
    say("  data:         %s (%s)", data, k_ver_name[base_version]);
    if (has_overlay)
      say("  second version: %s in %s, %d files, %.2f GB%s", oi.version, over, oi.files, (double)oi.bytes / 1e9,
          complete ? ", complete" : oi.missing ? " -- INCOMPLETE: files are missing or have the wrong size (install it again)" : " -- INCOMPLETE (no closed list)");
    else say("  second version: none");
    say("  program:      %s%s", prog_ok ? "present" : "MISSING", prog_ok && *built ? (strcmp(built, mf("version", "?")) ? ", built by another installer version" : ", built by this installer") : "");
    if (*gv) say("  game_version: %s", gv);
  }
  free(data); free(dv); free(gv); free(built);
}

// --remove-version --dest DIR
static void do_remove_version(const char* dest) {
  char* data = ini_get(dest, "data");
  char* dv = ini_get(dest, "data_version");
  char probe[PATH_MAX_LEN], over[PATH_MAX_LEN];
  join(probe, sizeof probe, data, "DISK1");
  if (!*data || !plat_is_dir(probe)) DIE("not-installed", "%s is not an installation of this port", dest);
  int base_version = version_of_key(*dv ? dv : "us");
  overlay_dir(dest, base_version, over, sizeof over);
  int had = plat_is_dir(over);
  if (had && plat_remove_tree(over) != 0) DIE("write", "could not remove all of %s", over);
  write_ini(dest, data, k_ver_key[base_version], "", "");
  if (had) say("  removed the second version (%s); the game uses the %s only. Saves and settings are kept.", over, k_ver_name[base_version]);
  else say("  this installation has no second version; only the settings file was tidied up.");
  free(data); free(dv);
}

// --check-tools: the Linux preflight in a temporary folder
static void do_check_tools(const char* payload) {
  const char* t = plat_getenv("TMPDIR");
  if (!t || !*t) t = plat_getenv("TEMP");
  if (!t || !*t) t = plat_getenv("TMP");
#ifdef _WIN32
  if (!t || !*t) t = ".";
#else
  if (!t || !*t) t = "/tmp";
#endif
  char name[64];
  snprintf(name, sizeof name, "swv-install-check-%ld", (long)((long long)(plat_now() * 1000) % 100000000));
  join(g_cleanup_dir, sizeof g_cleanup_dir, t, name);
  if (plat_mkdirs(g_cleanup_dir) != 0) DIE("write", "cannot create the temporary folder %s", g_cleanup_dir);
  resolve_tool(opt.cc, "cc", payload, g_cc, sizeof g_cc);
  resolve_tool(opt.ld, "ld", payload, g_ld, sizeof g_ld);
  say("  compiler: %s", g_cc);
  if (g_ld[0]) say("  linker:   %s", g_ld);
  preflight(payload, g_cleanup_dir);
  plat_remove_tree(g_cleanup_dir);
  g_cleanup_dir[0] = 0;
  say("  the build tools work%s", mf("cc_mode", "gnu")[0] == 'c' ? " (bundled with the installer)" : ", and the 32-bit libraries the game needs are installed");
  if (g_porcelain) {
    json_begin("tools");
    json_b("ok", 1);
    json_s("cc", g_cc);
    json_b("bundled", strchr(mf("cc", ""), '/') != NULL);
    json_end();
  }
}

// --ps2-disc: the undub made from the PS2 discs by payload/undub/swv_undub.py, with the bundled Python. It speaks
// the same protocol on the same stdout. check: only check the discs (and the base files, when base is given).
static void run_undub(const char* payload, const char* base, const char* over, int check, const char* logp) {
  char script[PATH_MAX_LEN], py[PATH_MAX_LEN], dir[PATH_MAX_LEN], ps2[PATH_MAX_LEN], jpn[PATH_MAX_LEN];
  join(script, sizeof script, payload, "undub");
  join(dir, sizeof dir, script, "swv_undub.py");
  snprintf(script, sizeof script, "%s", dir);
  if (plat_file_size(script) < 0) DIE("undub", "this installer has no undub builder (%s is missing)", script);
  const char* name = opt.python ? opt.python : mf("python", "");
  if (!opt.python && *name && (strchr(name, '/') || strchr(name, '\\'))) {
    plat_exe_dir(dir, sizeof dir);
    join(py, sizeof py, dir, name);
    if (plat_file_size(py) < 0) DIE("undub", "the bundled Python %s is missing from the installer folder", py);
  } else if (!plat_find_program(*name ? name : "python3", py, sizeof py))
    DIE("undub", "making the undub from the PS2 discs needs Python 3.8 or newer ('%s' was not found; --python PROGRAM names one)", *name ? name : "python3");
  plat_abspath(opt.ps2_disc, ps2, sizeof ps2);
  if (opt.jpn_disc) plat_abspath(opt.jpn_disc, jpn, sizeof jpn);
  const char* argv[32];
  int a = 0;
  argv[a++] = py;
  argv[a++] = "-I";
  argv[a++] = "-u";
  argv[a++] = script;
  argv[a++] = "--ps2-disc";
  argv[a++] = ps2;
  if (opt.jpn_disc) { argv[a++] = "--jpn-disc"; argv[a++] = jpn; }
  if (base) { argv[a++] = "--base"; argv[a++] = base; }
  if (over) { argv[a++] = "--out"; argv[a++] = over; }
  if (check) argv[a++] = "--check";
  if (g_porcelain) argv[a++] = "--porcelain";
  if (g_cancel_file) { argv[a++] = "--cancel-file"; argv[a++] = g_cancel_file; }
  if (logp) { argv[a++] = "--log"; argv[a++] = logp; }
  if (opt.jobs > 0) {
    static char jb[16];
    snprintf(jb, sizeof jb, "%d", opt.jobs);
    argv[a++] = "--jobs";
    argv[a++] = jb;
  }
  argv[a] = NULL;
  end_progress();
  if (g_log) fflush(g_log);
  fflush(stdout);
  plat_proc p = plat_spawn(argv, NULL, NULL, NULL);
  if (!p) DIE("undub", "cannot start %s", py);
  int code = 1;
  plat_wait_any(&p, 1, &code, -1);
  if (code == 3) finish(3); // cancelled: the child has said so, on stdout and in the log
  if (code != 0)
    DIE("undub", check ? "the discs for the undub cannot be used (see above). Nothing was installed."
                       : "the undub could not be made from the discs (see above). The game itself is installed; the half-made undub\n"
                         "       folder is not used by the game (it has no file list yet). Run the installer again to continue.");
}

// ---------------------------------------------------------------- main
// The phases of a run, in order (the porcelain "plan"): a front end shows one row per phase.
typedef struct { const char* id; const char* title; } phase_t;
static phase_t g_plan[12];
static int g_nplan;
static void plan_add(const char* id, const char* title) {
  g_plan[g_nplan].id = id;
  g_plan[g_nplan].title = title;
  g_nplan++;
}
static void plan_emit(void) {
  if (!g_porcelain) return;
  json_begin("plan");
  json_key("phases");
  json_raw("[");
  for (int i = 0; i < g_nplan; i++) {
    if (i) json_raw(",");
    json_raw("{\"id\":");
    json_str(g_plan[i].id);
    json_raw(",\"title\":");
    json_str(g_plan[i].title);
    json_raw("}");
  }
  json_raw("]");
  json_end();
}
static void step(const char* id) {
  int n = -1;
  for (int i = 0; i < g_nplan; i++) if (!strcmp(g_plan[i].id, id)) n = i;
  if (n < 0) return;
  if (g_porcelain) {
    json_begin("phase");
    json_s("id", id);
    json_s("title", g_plan[n].title);
    json_i("n", n + 1);
    json_i("of", g_nplan);
    json_end();
  }
  if (g_log) fprintf(g_log, "\n[%d/%d] %s\n", n + 1, g_nplan, g_plan[n].title);
  if (!g_porcelain) { end_progress(); printf("\n[%d/%d] %s\n", n + 1, g_nplan, g_plan[n].title); }
}

static void emit_done(const char* dest, const char* exe, double seconds) {
  if (!g_porcelain) return;
  json_begin("done");
  json_b("ok", 1);
  json_s("dest", dest ? dest : "");
  json_s("exe", exe ? exe : "");
  json_f("seconds", seconds);
  json_end();
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
int wmain(int argc, wchar_t** wargv) {
  char** argv = (char**)calloc((size_t)argc + 1, sizeof(char*));
  for (int i = 0; i < argc; i++) {
    argv[i] = (char*)malloc(4096);
    WideCharToMultiByte(65001, 0, wargv[i], -1, argv[i], 4096, NULL, NULL);
  }
#else
int main(int argc, char** argv) {
#endif
  plat_init_console();
  parse_args(argc, argv);
  g_pause_at_exit = argc <= 2 && plat_started_from_gui(); // double-clicked, or an image dropped onto the program
  g_cancel_file = opt.cancel_file;
  if (opt.key_stdin) { // the key from a front end, through a pipe: never in an argument, a file or the environment
    char line[sizeof opt.key_text];
    if (!fgets(line, sizeof line, stdin)) line[0] = 0;
    line[strcspn(line, "\r\n")] = 0;
    snprintf(opt.key_text, sizeof opt.key_text, "%s", line);
    memset(line, 0, sizeof line);
    opt.have_key_text = 1;
  }
  if (!opt.disc && opt.disc2) { opt.disc = opt.disc2; opt.disc2 = NULL; } // --undub-disc alone: the image to add

  char payload[PATH_MAX_LEN], tmp[PATH_MAX_LEN];
  if (opt.payload) plat_abspath(opt.payload, payload, sizeof payload);
  else {
    plat_exe_dir(tmp, sizeof tmp);
    join(payload, sizeof payload, tmp, "payload");
  }
  join(tmp, sizeof tmp, payload, "manifest.txt");
  char* mtext = read_text(tmp, NULL);
  if (!mtext) DIE("usage", "the installer's payload folder is missing (%s).\n       Unpack the whole installer archive and run swv-install from inside it.", tmp);
  g_mf_n = split_lines(mtext, &g_mf);
  snprintf(g_payload, sizeof g_payload, "%s", payload);

  if (opt.show_version) {
    printf("Sakura Wars V PC port installer %s (swv-install protocol %s; %s; payload %s)\n", mf("release", "0.0.0"), VERSION,
           mf("target", "?"), mf("version", "?"));
    finish(0);
  }
  if (g_porcelain) {
    json_begin("start");
    json_s("release", mf("release", "0.0.0"));
    json_s("installer", VERSION);
    json_s("target", mf("target", "?"));
    json_s("payload", mf("version", "?"));
    json_end();
  } else {
    printf("Sakura Wars V: So Long, My Love -- PC port installer %s (%s, payload %s)\n", mf("release", "0.0.0"), mf("target", "?"), mf("version", "?"));
    printf("This builds the game on your computer from your own Wii disc image. Nothing is downloaded.\n");
  }

  // --- sub-commands that do not install
  if (opt.check_tools) {
    do_check_tools(payload);
    finish(0);
  }
  if (opt.check_key) {
    uint8_t key[16];
    const char* from = get_common_key(key);
    memset(key, 0, sizeof key);
    say("  the key from %s is the Wii common key (its fingerprint matches).", from);
    if (g_porcelain) { json_begin("key"); json_b("ok", 1); json_s("from", from); json_end(); }
    finish(0);
  }
  char dest[PATH_MAX_LEN] = "";
  if (opt.dest) plat_abspath(opt.dest, dest, sizeof dest);
  if (opt.status || opt.remove_version) {
    if (!*dest) DIE("usage", "%s needs --dest DIR", opt.status ? "--status" : "--remove-version");
    if (opt.status) do_status(dest);
    else {
      do_remove_version(dest);
      emit_done(dest, "", 0);
    }
    finish(0);
  }
  if (opt.ps2_disc && opt.disc2) DIE("usage", "two sources for the second version were given (--undub-disc and --ps2-disc): use one");
  if (opt.jpn_disc && !opt.ps2_disc) DIE("usage", "--jpn-disc is used with --ps2-disc");
  if (opt.check_only && opt.ps2_disc && !opt.disc) {
    // --check-disc --ps2-disc ISO [--jpn-disc ISO] [--dest DIR]: the PS2 discs only (and the installed US files the
    // undub is made with, when --dest is an installation)
    char* dd = *dest ? ini_get(dest, "data") : xstrdup("");
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, dd, "DISK1");
    if (*dest && !(*dd && plat_is_dir(probe))) DIE("not-installed", "%s is not an installation of this port", dest);
    run_undub(payload, *dd ? dd : NULL, NULL, 1, NULL);
    say("\nThe disc%s can be used for the undub.", opt.jpn_disc ? "s" : "");
    emit_done("", "", 0);
    free(dd);
    finish(0);
  }

  // --- the disc image(s). None is needed when the run only changes an existing installation: the undub made from
  // the PS2 discs (the installed files are its Wii-side inputs), or --start-version.
  int no_image = !opt.disc && *dest && (opt.ps2_disc || opt.start_version);
  char disc_path[PATH_MAX_LEN] = "";
  if (opt.disc) plat_abspath(opt.disc, disc_path, sizeof disc_path);
  else if (!no_image) {
    if (g_porcelain || opt.check_only) DIE("usage", "no disc image given (--disc IMAGE; see --help)");
    printf("\nChoose your disc image (.wbfs, .iso or .ciso) of the US release.\n");
    if (!plat_pick_file("Choose your Sakura Wars V disc image", 0, disc_path, sizeof disc_path)) {
      prompt_line("Path of the disc image: ", tmp, sizeof tmp);
      if (!tmp[0]) DIE("usage", "no disc image given (see --help)");
      plat_abspath(tmp, disc_path, sizeof disc_path);
    }
  }
  image img[2];
  memset(img, 0, sizeof img);
  int nimg = 0;
  if (!no_image) {
    if (!g_porcelain) printf("\n");
    say("Identifying the disc image%s", opt.disc2 ? "s" : "");
    identify_disc(disc_path, &img[0], "disc");
    nimg = 1;
    if (opt.disc2) {
      char p2[PATH_MAX_LEN];
      plat_abspath(opt.disc2, p2, sizeof p2);
      say("");
      identify_disc(p2, &img[1], "second");
      nimg = 2;
      if (!opt.header_only && img[0].version == img[1].version)
        DIE("two-images", "both images are the %s version: a second image must be the other version\n"
            "       (one image of the US Wii release, one with the undub applied).", k_ver_name[img[0].version]);
      if (!opt.header_only && (img[0].version == VER_OTHER || img[1].version == VER_OTHER))
        DIE("two-images", "one of the images has modified data that is neither the US Wii release nor the known undub.\n"
            "       Such an image can be installed on its own (--disc alone), not as one of two versions.");
    }
  }
  if (opt.check_only) {
    if (opt.ps2_disc) run_undub(payload, NULL, NULL, 1, NULL);
    say("\n%s can be %s.", nimg == 2 || opt.ps2_disc ? "These images" : "This image", opt.header_only ? "read (the header is right; the full check needs the key)" : "installed");
    emit_done("", "", 0);
    finish(0);
  }

  // --- destination
  if (!*dest) {
    if (g_porcelain) DIE("usage", "no destination given (--dest DIR)");
    char def[PATH_MAX_LEN];
    plat_default_dest(def, sizeof def);
    printf("\nInstall into [%s]\n", def);
    prompt_line("Press Enter to accept, or type another folder (b = browse): ", tmp, sizeof tmp);
    if (!strcmp(tmp, "b") && plat_pick_dir("Folder to install Sakura Wars V into", tmp, sizeof tmp)) {
      plat_abspath(tmp, dest, sizeof dest);
    } else if (tmp[0] && strcmp(tmp, "b") != 0) {
      plat_abspath(tmp, dest, sizeof dest);
    } else {
      snprintf(dest, sizeof dest, "%s", def);
    }
  }
  if (no_image) { // the folder must be an installation already
    char* dd = ini_get(dest, "data");
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, dd, "DISK1");
    int ok = *dd && plat_is_dir(probe);
    free(dd);
    if (!ok) DIE("not-installed", "%s is not an installation of this port yet.\n       Give the US disc image as well (--disc IMAGE) to install the game first.", dest);
  }
#ifdef _WIN32
  { // Windows' MAX_PATH (260 UTF-16 units): the installer's and the game's own file calls take longer paths (\\?\),
    // but a working directory and the programs it starts (compilers, the game, its DLLs) do not
    size_t units = 0;
    for (const unsigned char* c = (const unsigned char*)dest; *c; c++)
      if ((*c & 0xC0) != 0x80) units += *c >= 0xF0 ? 2 : 1;
    if (units > DEST_MAX_UNITS)
      DIE("usage", "the folder %s is %zu characters long; Windows limits paths to 260 characters and the deepest\n"
          "       file of the installation is about 60 characters below it. Choose a folder of at most %d characters.",
          dest, units, DEST_MAX_UNITS);
  }
#endif
  if (plat_mkdirs(dest) != 0) DIE("write", "cannot create the folder %s", dest);
  char state[PATH_MAX_LEN], build[PATH_MAX_LEN], inc_dir[PATH_MAX_LEN], data_root[PATH_MAX_LEN], logp[PATH_MAX_LEN];
  join(state, sizeof state, dest, ".swv-install");
  join(build, sizeof build, state, "build");
  join(inc_dir, sizeof inc_dir, build, "include");
  plat_mkdirs(state);
  join(logp, sizeof logp, dest, "install.log");
  g_log = plat_fopen(logp, "ab");
  if (g_log) {
    fprintf(g_log, "\n==== swv-install " VERSION " (%s, payload %s) ====\n", mf("target", "?"), mf("version", "?"));
    for (int i = 0; i < nimg; i++)
      fprintf(g_log, "image: %s (%s), %s rev %d, %s\n", img[i].path, disc_format(img[i].d), disc_game_id(img[i].d), disc_revision(img[i].d), k_ver_key[img[i].version]);
    if (opt.ps2_disc) fprintf(g_log, "PS2 disc 2: %s\n", opt.ps2_disc);
    if (opt.jpn_disc) fprintf(g_log, "Japanese release: %s\n", opt.jpn_disc);
  }
  if (opt.data) plat_abspath(opt.data, data_root, sizeof data_root);
  else if (no_image) { // only the installation's own data can be meant
    char* dd = ini_get(dest, "data");
    snprintf(data_root, sizeof data_root, "%s", dd);
    free(dd);
  } else {
    join(tmp, sizeof tmp, dest, "data");
    join(data_root, sizeof data_root, tmp, "files");
  }
  say("  installing into %s", dest);

  // --- which image is the base tree, which one the second version
  // An installation that exists keeps its base: its data tree is not replaced, the other version is added to it.
  // A new one takes the US release as the base when it is given, else the image that is given.
  int base_version = -1, have_base_tree = 0;
  {
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, data_root, "DISK1");
    char* dv = ini_get(dest, "data_version");
    char* dd = ini_get(dest, "data");
    int known = plat_is_dir(probe) && *dd && !strcmp(dd, data_root); // this installation's own record of its data
    have_base_tree = plat_is_dir(probe) && (opt.data || known);
    if (known) base_version = version_of_key(dv);
    free(dv);
    free(dd);
  }
  if (base_version < 0) {
    base_version = nimg ? img[0].version : VER_US;
    for (int i = 0; i < nimg; i++) if (img[i].version == VER_US) base_version = VER_US;
    if (opt.data && nimg) base_version = img[0].version; // --data in a new installation: the folder is taken to be the first image's data
  }
  image* base_img = NULL;
  image* other_img = NULL;
  for (int i = 0; i < nimg; i++) {
    if (img[i].version == base_version && !base_img) base_img = &img[i];
    else if (!other_img) other_img = &img[i];
  }
  if (other_img && (other_img->version == VER_OTHER || base_version == VER_OTHER))
    DIE("two-images", "this folder holds an installation with %s, and the image given is %s.\n"
        "       A second version can only be added when one is the US Wii release and the other the undub.\n"
        "       Use another --dest for a separate installation.", k_ver_name[base_version], k_ver_name[other_img->version]);
  if (opt.ps2_disc && base_version != VER_US)
    DIE("undub", "the undub is made from the PS2 discs and the files of the US Wii release; this installation's data is\n"
        "       %s. %s", k_ver_name[base_version], base_version == VER_UNDUB ? "It has the undub already." : "Use another --dest.");
  if (opt.ps2_disc && other_img)
    DIE("two-images", "the image %s is the %s, and --ps2-disc makes the undub as well: give one of the two", other_img->path, k_ver_name[other_img->version]);
  if (!base_img && !have_base_tree)
    DIE("error", "internal error: no image for the base data"); // cannot happen: a new installation takes its base from the images
  disc* d = base_img ? base_img->d : NULL;
  char over_root[PATH_MAX_LEN] = "";
  {
    char name[64];
    snprintf(name, sizeof name, "%s-files", k_ver_key[base_version == VER_US ? VER_UNDUB : VER_US]);
    join(tmp, sizeof tmp, dest, "data");
    join(over_root, sizeof over_root, tmp, name);
  }
  if (have_base_tree && !base_img && (other_img || opt.ps2_disc))
    say("  this folder already holds the %s data; the %s is added to it", k_ver_name[base_version], other_img ? "image given (the other version)" : "undub made from the PS2 discs");
  else if (other_img)
    say("  base data: %s; second version: %s", k_ver_name[base_version], k_ver_name[other_img->version]);
  else if (opt.ps2_disc)
    say("  base data: %s; second version: the undub, made from the PS2 discs", k_ver_name[base_version]);
  // which version the game starts with: only one that will be installed
  if (opt.start_version) {
    int sv = version_of_key(opt.start_version);
    int other_v = base_version == VER_US ? VER_UNDUB : VER_US;
    overlay_info oi;
    int will_have = sv == base_version || (sv == other_v && (other_img || opt.ps2_disc || overlay_check(over_root, &oi)));
    if (!will_have) DIE("usage", "--start-version %s: that version is not installed in %s and is not part of this run", opt.start_version, dest);
  }
  // the program is built from the dol of any of the images (the parts the build uses are the same in all)
  if (nimg) {
    g_dol = img[0].dol;
    g_dol_size = img[0].dol_size;
  }
  // Only adding (or removing) the second version: the program is not built again when this payload built it. Without
  // any image it cannot be built (main.dol is needed), so it is kept as it is.
  int add_only = have_base_tree && !base_img && !opt.force && program_current(dest);
  if (have_base_tree && !base_img && !add_only && !nimg) {
    if (!program_present(dest))
      DIE("not-installed", "the game's program is missing in %s. Give the disc image (--disc IMAGE) as well, so that it can be built.", dest);
    say("  note: the program in this folder was built by another installer version. It is kept as it is; to build it\n"
        "        again with this installer, run it with the disc image of this installation (repair / update).");
    add_only = 1;
  }

  // --- the plan
  plan_add("checks", "Checking disk space and the build tools");
  if (d && !opt.data) plan_add("extract", "Extracting the game data from the disc image");
  if (other_img) plan_add("overlay", "Installing the second version (the files that differ)");
  if (opt.ps2_disc) plan_add("undub", "Making the undub from the PS2 discs");
  if (!add_only) {
    plan_add("compile", "Compiling the game (this is the long step)");
    plan_add("link", "Linking");
  }
  plan_add("settings", "Writing settings and documentation");
  if (!add_only && !opt.no_verify) plan_add("verify", "Checking the installed game");
  plan_emit();

  // --- space, toolchain
  step("checks");
  uint64_t need = add_only ? 0 : 400ull << 20;
  if (!opt.data && d) {
    // files that are already there with the right size do not count
    for (int i = 0; i < disc_file_count(d); i++) {
      const disc_file* f = disc_file_at(d, i);
      out_path(tmp, sizeof tmp, data_root, f->path, 0);
      if (opt.force || plat_file_size(tmp) != (int64_t)f->size) need += f->size;
    }
  } else if (opt.data) {
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, data_root, "DISK1");
    if (!plat_is_dir(probe)) DIE("usage", "--data %s: this folder does not contain DISK1", data_root);
  }
  // The second version: what it needs is known only after comparing. When the base tree is already there the
  // comparison is made now; for a new installation its size is estimated (the undub differs in about 4.1 GB).
  if (other_img) {
    if (have_base_tree || opt.data) {
      say("  comparing the second image with the installed data to see what it adds ...");
      install_overlay(other_img, data_root, over_root, base_version, &need);
    } else need += 4200ull << 20;
  }
  if (opt.ps2_disc) {
    // the discs are checked now, before the long part (with the installed files when they are there)
    say("  checking the PS2 disc%s for the undub ...", opt.jpn_disc ? "s" : "");
    run_undub(payload, have_base_tree ? data_root : NULL, NULL, 1, NULL);
    overlay_info oi;
    overlay_check(over_root, &oi);
    need += oi.bytes > 0 && !oi.missing ? 0 : (4200ull << 20);
  }
  int64_t avail = plat_free_space(dest);
  say("  space needed: %.1f GB, available: %.1f GB", (double)need / 1e9, (double)avail / 1e9);
  if (avail >= 0 && (uint64_t)avail < need)
    DIE("no-space", "not enough free space in %s: %.1f GB needed, %.1f GB available.\n"
        "       Free some space or choose another folder with --dest.", dest, (double)need / 1e9, (double)avail / 1e9);
  if (!add_only) {
    plat_mkdirs(build);
    resolve_tool(opt.cc, "cc", payload, g_cc, sizeof g_cc);
    resolve_tool(opt.ld, "ld", payload, g_ld, sizeof g_ld);
    say("  compiler: %s", g_cc);
    if (g_ld[0]) say("  linker:   %s", g_ld);
    preflight(payload, build);
    say("  build tools work");
  } else
    say("  the game's program in this folder is kept as it is (it was built by this installer)");

  double t_start = plat_now();
  if (d && !opt.data) {
    step("extract");
    extract_files(d, data_root);
  } else
    say("  game data: %s", data_root);
  {
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, data_root, "DISK1");
    if (!plat_is_dir(probe)) DIE("not-image", "the extracted data has no DISK1 folder (%s): unexpected disc layout", data_root);
  }

  int have_overlay = 0;
  if (other_img) {
    step("overlay");
    say("  second version (%s): its files that differ from the base data", k_ver_name[other_img->version]);
    have_overlay = install_overlay(other_img, data_root, over_root, base_version, NULL);
  } else if (opt.ps2_disc) {
    step("undub");
    run_undub(payload, data_root, over_root, 0, logp);
    have_overlay = overlay_complete(over_root, VER_UNDUB, VER_US);
    if (!have_overlay) DIE("undub", "the undub folder %s has no complete file list after making it", over_root);
  } else if (base_version != VER_OTHER && overlay_complete(over_root, base_version == VER_US ? VER_UNDUB : VER_US, base_version)) {
    have_overlay = 1; // installed by an earlier run
    say("  the second version installed earlier is kept (%s)", over_root);
  }

  char oh[65] = "";
  if (!add_only) {
    step("compile");
    join(tmp, sizeof tmp, inc_dir, "assets");
    plat_mkdirs(tmp);
    gen_assets(payload, inc_dir);
    tu* tus;
    int ntus;
    compile_all(payload, build, inc_dir, &tus, &ntus);
    objects_hash(tus, ntus, oh);
    const char* want_oh = mf("objects_sha256", "");
    if (g_log) fprintf(g_log, "game objects SHA-256: %s\n", oh);
    if (*want_oh && !opt.cc) {
      if (!strcmp(want_oh, oh))
        say("  the compiled game code is bit-identical to the tested build (SHA-256 %.16s...%s)", oh,
            *mf("objects_sha256_skip", "") ? "; the units built from main.dol's data are checked through the dol" : "");
      else say("  WARNING: the compiled game code differs from the tested build.\n           expected %s\n           got      %s", want_oh, oh);
    } else {
      say("  game objects SHA-256 %s", oh);
    }

    step("link");
    copy_dir(payload, "runtime", dest);
    link_game(payload, build, dest, tus, ntus);
  }

  step("settings");
  char* gv_before = ini_get(dest, "game_version"); // the choice the player (or an earlier run) made stays
  write_ini(dest, data_root, k_ver_key[base_version], have_overlay ? over_root : "", opt.start_version);
  if (!add_only) copy_dir(payload, "docs", dest);
  say("  sakurawars5.ini: data=%s", data_root);
  say("                   data_version=%s", k_ver_key[base_version]);
  if (opt.start_version) say("                   game_version=%s", opt.start_version);
  if (have_overlay) {
    say("                   overlay=%s", over_root);
    say("  Both game versions are installed. Which one the game uses is the \"Game version\" row of its PC settings\n"
        "  (F1, or from the Options screen); a change there is used from the next start. Until one is chosen it is\n"
        "  the %s.", opt.start_version ? k_ver_name[version_of_key(opt.start_version)] : *gv_before ? k_ver_name[version_of_key(gv_before)] : "version installed first");
  } else if (base_version == VER_UNDUB)
    say("  Only the undub version is installed (the game's \"Game version\" setting is fixed to it). To add the US\n"
        "  Wii release, run the installer again with that image and the same folder.");
  else if (base_version == VER_US)
    say("  Only the US Wii release is installed. To add the undub version (Japanese voices), run the installer\n"
        "  again with an undub image (or --ps2-disc with your PS2 disc 2) and the same folder.");

  free(gv_before);
  int ok = 1;
  if (!add_only) {
    if (opt.no_verify) say("  test run skipped (--no-verify)");
#ifndef _WIN32
    else if (!*mf("verify_runner", "") && !getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) {
      // the game needs a window system even for its null renderer
      step("verify");
      say("  skipped: this session has no display (DISPLAY / WAYLAND_DISPLAY), so the game cannot be started from here.\n"
          "  The build itself is complete; start the game from a desktop session.");
    }
#endif
    else {
      step("verify");
      ok = verify(build, dest);
    }
  }
  for (int i = 0; i < nimg; i++) disc_close(img[i].d);
  if (!ok)
    DIE("verify", "the installed game did not pass its test run. The files were left in place.\n"
        "       If this machine has no usable 32-bit graphics/SDL libraries the game cannot start here; the\n"
        "       README names what it needs. --no-verify skips this check. Log: %s", logp);

  if (!add_only) {
    write_installed(state, oh);
    if (!opt.keep_build) plat_remove_tree(build);
  }
  char exe[PATH_MAX_LEN];
  join(exe, sizeof exe, dest, mf("exe_name", "sakurawars5"));
  say("\nDone in %.0f s.\n\n  Start the game:  %s\n  Read first:      README.txt in %s (controls, where saves are stored)\n"
      "  If you move the folder, run the installer again or edit the data= line in sakurawars5.ini.\n"
      "  To uninstall, delete the folder.",
      plat_now() - t_start, exe, dest);
  emit_done(dest, exe, plat_now() - t_start);
  finish(0);
  return 0;
}
