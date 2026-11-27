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

#define VERSION "1"

// ---------------------------------------------------------------- output
static FILE* g_log;
static int g_progress_open; // a \r progress line is on screen

static void end_progress(void) {
  if (g_progress_open) { fputc('\n', stdout); g_progress_open = 0; }
}
static void say(const char* fmt, ...) {
  char buf[4096];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  end_progress();
  fputs(buf, stdout);
  fputc('\n', stdout);
  if (g_log) { fputs(buf, g_log); fputc('\n', g_log); fflush(g_log); }
}
static void progress(const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  printf("\r%-78s", buf);
  g_progress_open = 1;
}
static int g_pause_at_exit;
static void finish(int code) {
  end_progress();
  if (g_log) fclose(g_log);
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
  say("\nERROR: %s", buf);
  finish(1);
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
  const char *disc, *dest, *payload, *data, *cc, *ld, *key_file;
  char key_text[128]; // --common-key (copied, the argument itself is blanked)
  int have_key_text;
  int jobs, force, keep_build, no_verify, check_only, yes;
} opt;

#define KEY_ENV "WII_COMMON_KEY"
#define KEY_FILE_BIN "common-key.bin"
#define KEY_FILE_TXT "common-key.txt"

static void usage(void) {
  printf(
    "swv-install " VERSION ": builds the Sakura Wars V PC port from your own Wii disc image\n\n"
    "  swv-install --disc IMAGE --dest DIR [options]\n\n"
    "  --disc IMAGE     your dump of the US Wii disc \"Sakura Wars: So Long, My Love\" (.wbfs, .iso or .ciso)\n"
    "  --dest DIR       folder to install into (created; about 6.5 GB)\n"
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
    "Run without --disc to be asked for the image. Re-running continues an interrupted installation.\n"
    "To uninstall, delete the folder; save games are stored elsewhere (see README.txt in the folder).\n\n"
    "The Wii common key: a disc image is encrypted, and reading it needs the 16-byte key that every Wii console\n"
    "and every Wii disc tool has. It is NOT included in this installer and the installer cannot supply it; you\n"
    "provide it. In this order: --common-key, --common-key-file, the environment variable " KEY_ENV " (32 hex\n"
    "digits), a file " KEY_FILE_BIN " (16 bytes) or " KEY_FILE_TXT " (32 hex digits) next to this program;\n"
    "otherwise the installer asks for it. The key is checked against a fingerprint before anything is done, is\n"
    "used to read the image, and is never stored, printed or logged.\n");
}

static void parse_args(int argc, char** argv) {
  for (int i = 1; i < argc; i++) {
    const char* a = argv[i];
#define VAL() (i + 1 < argc ? argv[++i] : (die("option %s needs a value", a), ""))
    if (!strcmp(a, "--disc")) opt.disc = VAL();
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
    else if (!strcmp(a, "--yes") || !strcmp(a, "-y")) opt.yes = 1;
    else if (!strcmp(a, "--help") || !strcmp(a, "-h") || !strcmp(a, "/?")) { usage(); exit(0); }
    else if (a[0] != '-' && !opt.disc) opt.disc = a; // an image dropped onto the program
    else { usage(); die("unknown option %s", a); }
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
static const char* get_common_key(uint8_t key[16]) {
  static char src[PATH_MAX_LEN + 64];
  char p[PATH_MAX_LEN], dir[PATH_MAX_LEN];
  const char* wrong = "is not the Wii common key (it has the right form, but its fingerprint does not match).\n"
                      "       Check it for a wrong or swapped digit. The key is the same for every retail Wii console.";
  if (opt.have_key_text) {
    int ok = parse_key_text(opt.key_text, strlen(opt.key_text), key);
    memset(opt.key_text, 0, sizeof opt.key_text);
    if (!ok) die("--common-key needs the key as 32 hex digits (16 bytes)");
    if (!key_matches(key)) die("the value given with --common-key %s", wrong);
    return "the --common-key option";
  }
  if (opt.key_file) {
    plat_abspath(opt.key_file, p, sizeof p);
    int r = read_key_file(p, key);
    if (r < 0) die("--common-key-file: cannot read %s", p);
    if (r == 0) die("--common-key-file: %s is not a key file.\n       Expected: exactly 16 bytes, or a text file with 32 hex digits.", p);
    if (!key_matches(key)) die("the content of %s %s", p, wrong);
    snprintf(src, sizeof src, "the file %s", p);
    return src;
  }
  const char* env = getenv(KEY_ENV);
  if (env && *env) {
    int ok = parse_key_text(env, strlen(env), key);
    plat_unsetenv(KEY_ENV); // the compiler and the game started later do not need to inherit it
    if (!ok) die("the environment variable " KEY_ENV " must hold the key as 32 hex digits (16 bytes)");
    if (!key_matches(key)) die("the value of the environment variable " KEY_ENV " %s", wrong);
    return "the environment variable " KEY_ENV;
  }
  plat_exe_dir(dir, sizeof dir);
  static const char* const names[] = {KEY_FILE_BIN, KEY_FILE_TXT};
  for (int i = 0; i < 2; i++) {
    join(p, sizeof p, dir, names[i]);
    if (plat_file_size(p) < 0) continue;
    int r = read_key_file(p, key);
    if (r < 0) die("cannot read the key file %s", p);
    if (r == 0) die("%s is not a key file.\n       Expected: exactly 16 bytes, or a text file with 32 hex digits.", p);
    if (!key_matches(key)) die("the content of %s %s", p, wrong);
    snprintf(src, sizeof src, "the file %s", p);
    return src;
  }
  if (!plat_stdin_is_terminal())
    die("this disc image is encrypted and the Wii common key was not given.\n"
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
  die("no valid Wii common key was entered.\n%s", k_key_ways);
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

static disc* identify_disc(const char* path) {
  char err[512];
  if (plat_file_size(path) < 0) die("the disc image '%s' does not exist (or is a folder)", path);
  disc* d = disc_open(path, err, sizeof err);
  if (!d) die("%s\n       file: %s", err, path);
  const char* want_id = mf("game_id", "SAKENS");
  say("  image:    %s (%s)", path, disc_format(d));
  say("  disc:     %s  \"%s\"  disc %d, revision %d", disc_game_id(d), disc_title(d), disc_number(d), disc_revision(d));
  if (strcmp(disc_game_id(d), want_id) != 0) { // the disc header is not encrypted: no key needed to say this
    const char* id = disc_game_id(d);
    const char* what = "a different game";
    if (!strncmp(id, "SAK", 3)) what = "another region's release of this game";
    die("this image is %s (game ID %s).\n"
        "       Supported: the US Wii release \"Sakura Wars: So Long, My Love\", game ID %s.\n"
        "       Other regions and other games contain a different program and cannot be used.",
        what, id, want_id);
  }
  if (disc_needs_key(d)) {
    uint8_t key[16];
    const char* from = get_common_key(key);
    int rc = disc_unlock(d, key);
    memset(key, 0, sizeof key);
    if (rc != 0) die("%s\n       file: %s", disc_error(d), path);
    say("  key:      the Wii common key from %s (fingerprint matches; the image decrypts)", from);
  } else {
    if (disc_unlock(d, NULL) != 0) die("%s\n       file: %s", disc_error(d), path);
    say("  key:      not needed, this image is not encrypted");
  }
  if (disc_read_dol(d, &g_dol, &g_dol_size) != 0) die("cannot read main.dol from the image: %s", disc_error(d));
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
  if (strcmp(hex, want) != 0) {
    // A modified program. What the build takes from main.dol are the byte ranges of assets.txt; if those are
    // the original bytes the build is exactly the same, and the image is accepted with a warning that code
    // changes of the mod are not part of the PC build. Anything else (other revision, bad dump) is refused.
    char ah[41] = "";
    int same_inputs = (long)g_dol_size == atol(mf("dol_size", "0")) && dol_assets_hash(ah) && !strcmp(ah, mf("assets_sha1", "-"));
    if (!same_inputs || !strcmp(mf("allow_modified_dol", "1"), "0"))
      die("the program on this disc (main.dol) is not the supported version.\n"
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
  else if (*retail && !strcmp(hex, want))
    say("  the image matches the supported retail disc (game ID, program, file list).");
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
    if (!o) die("cannot create %s (is the destination writable?)", part);
    uint64_t left = f->size, off = f->offset;
    while (left) {
      // read up to the end of a cluster first, so that later reads are cluster aligned
      size_t take = left < bufsz ? (size_t)left : bufsz;
      if (disc_part_read(d, off, buf, take) != 0) die("reading %s from the image failed: %s", f->path, disc_error(d));
      if (fwrite(buf, 1, take, o) != take) die("writing %s failed (disk full?)", out);
      left -= take; off += take; done += take; written += take;
      double now = plat_now();
      if (now - last > 0.25) {
        last = now;
        progress("  extracting  %5.1f%%  %6.0f / %.0f MB  %4.0f MB/s  %s", 100.0 * (double)done / (double)(total ? total : 1),
                 (double)done / 1e6, (double)total / 1e6, (double)written / 1e6 / (now - t0 + 0.001), strrchr(f->path, '/') ? strrchr(f->path, '/') + 1 : f->path);
      }
    }
    if (fclose(o) != 0) die("writing %s failed (disk full?)", out);
    if (plat_rename(part, out) != 0) die("cannot rename %s", part);
    done_files++;
  }
  free(buf);
  // every file must now exist with the size the disc's file table gives
  for (int i = 0; i < n; i++) {
    const disc_file* f = disc_file_at(d, i);
    char out[PATH_MAX_LEN];
    out_path(out, sizeof out, data_root, f->path, 0);
    if (plat_file_size(out) != (int64_t)f->size) die("%s has the wrong size after extraction", out);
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

static void resolve_tool(const char* override, const char* key, const char* payload, char* out, size_t n) {
  const char* name = override ? override : mf(key, "");
  if (!*name) { out[0] = 0; return; }
  if (!override && (strchr(name, '/') || strchr(name, '\\'))) { // bundled: relative to the installer folder
    char base[PATH_MAX_LEN];
    join(base, sizeof base, payload, name);
    if (plat_file_size(base) < 0) die("the bundled tool %s is missing from the installer folder", base);
    snprintf(out, n, "%s", base);
    return;
  }
  if (!plat_find_program(name, out, n)) {
    const char* help = mf("toolchain_help", "");
    die("the program '%s' was not found.%s%s", name, *help ? "\n       " : "", help);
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
  die("the build environment is incomplete.\n%s", h ? h : "");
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
  double t0 = plat_now();
  while (next < todo || running) {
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
  }
  if (failed)
    die("%d translation unit(s) did not compile. The compiler output is in %s.\n"
        "       This should not happen with an unmodified installer: please report it with DEST/install.log.",
        failed, logdir);
  if (todo) say("  compiled %d translation units in %.0f s", todo, plat_now() - t0);
  free(queue); free(procs); free(owner); free(tmpobj); free(foarg); free(lines); free(text);
  *out_tus = tus;
  *out_n = n;
}

static void objects_hash(tu* tus, int n, char out[65]) {
  sha256_ctx c;
  sha256_init(&c);
  for (int i = 0; i < n; i++) {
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
    die("the game could not be linked. See %s", log);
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

static void write_ini(const char* dest, const char* data_root) {
  char ini[PATH_MAX_LEN], text[PATH_MAX_LEN + 512];
  join(ini, sizeof ini, dest, "sakurawars5.ini");
  // keep lines the user added (backend=...), replace data=
  char* old = read_text(ini, NULL);
  int n = snprintf(text, sizeof text, "data=%s\n", data_root);
  if (old) {
    char** lines;
    int nl = split_lines(old, &lines);
    for (int i = 0; i < nl; i++)
      if (strncmp(lines[i], "data=", 5) != 0 && n + strlen(lines[i]) + 2 < sizeof text) n += snprintf(text + n, sizeof text - (size_t)n, "%s\n", lines[i]);
    free(lines);
    free(old);
  }
  FILE* f = plat_fopen(ini, "wb");
  if (!f) die("cannot write %s", ini);
  fwrite(text, 1, (size_t)n, f);
  fclose(f);
}

// ---------------------------------------------------------------- step 7: verify
static int verify(const char* build, const char* dest) {
  char exe[PATH_MAX_LEN], log[PATH_MAX_LEN], save[PATH_MAX_LEN];
  join(exe, sizeof exe, dest, mf("exe_name", "sakurawars5"));
  join(log, sizeof log, build, "verify.log");
  join(save, sizeof save, build, "verify-save");
  plat_mkdirs(save);
  char args[1024];
  snprintf(args, sizeof args, "%s", mf("verify_args", "--null --frames 600"));
  const char* argv[40];
  int a = 0;
  const char* runner = mf("verify_runner", ""); // set when a payload is installed with cross tools (wine)
  char runner_buf[256];
  if (*runner) { snprintf(runner_buf, sizeof runner_buf, "%s", runner); argv[a++] = runner_buf; }
  argv[a++] = exe;
  for (char* t = strtok(args, " "); t && a < 30; t = strtok(NULL, " ")) argv[a++] = t;
  argv[a++] = "--save";
  argv[a++] = save;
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
    plat_remove_tree(save);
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

// ---------------------------------------------------------------- main
static void step(int n, const char* title) { say("\n[%d/7] %s", n, title); }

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

  char payload[PATH_MAX_LEN], tmp[PATH_MAX_LEN];
  if (opt.payload) plat_abspath(opt.payload, payload, sizeof payload);
  else {
    plat_exe_dir(tmp, sizeof tmp);
    join(payload, sizeof payload, tmp, "payload");
  }
  join(tmp, sizeof tmp, payload, "manifest.txt");
  char* mtext = read_text(tmp, NULL);
  if (!mtext) die("the installer's payload folder is missing (%s).\n       Unpack the whole installer archive and run swv-install from inside it.", tmp);
  g_mf_n = split_lines(mtext, &g_mf);
  snprintf(g_payload, sizeof g_payload, "%s", payload);

  printf("Sakura Wars V: So Long, My Love -- PC port installer (%s, payload %s)\n", mf("target", "?"), mf("version", "?"));
  printf("This builds the game on your computer from your own Wii disc image. Nothing is downloaded.\n");

  // --- the disc image
  char disc_path[PATH_MAX_LEN] = "";
  if (opt.disc) plat_abspath(opt.disc, disc_path, sizeof disc_path);
  else {
    printf("\nChoose your disc image (.wbfs, .iso or .ciso) of the US release.\n");
    if (!plat_pick_file("Choose your Sakura Wars V disc image", 0, disc_path, sizeof disc_path)) {
      prompt_line("Path of the disc image: ", tmp, sizeof tmp);
      if (!tmp[0]) die("no disc image given (see --help)");
      plat_abspath(tmp, disc_path, sizeof disc_path);
    }
  }
  say("\n[1/7] Identifying the disc image");
  disc* d = identify_disc(disc_path);
  if (opt.check_only) {
    say("\nThis image can be installed.");
    finish(0);
  }

  // --- destination
  char dest[PATH_MAX_LEN];
  if (opt.dest) plat_abspath(opt.dest, dest, sizeof dest);
  else {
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
  if (plat_mkdirs(dest) != 0) die("cannot create the folder %s", dest);
  char state[PATH_MAX_LEN], build[PATH_MAX_LEN], inc_dir[PATH_MAX_LEN], data_root[PATH_MAX_LEN], logp[PATH_MAX_LEN];
  join(state, sizeof state, dest, ".swv-install");
  join(build, sizeof build, state, "build");
  join(inc_dir, sizeof inc_dir, build, "include");
  plat_mkdirs(build);
  join(logp, sizeof logp, dest, "install.log");
  g_log = plat_fopen(logp, "ab");
  if (g_log) fprintf(g_log, "\n==== swv-install " VERSION " (%s, payload %s) ====\nimage: %s (%s), %s rev %d\n", mf("target", "?"), mf("version", "?"),
                     disc_path, disc_format(d), disc_game_id(d), disc_revision(d));
  if (opt.data) plat_abspath(opt.data, data_root, sizeof data_root);
  else {
    join(tmp, sizeof tmp, dest, "data");
    join(data_root, sizeof data_root, tmp, "files");
  }
  say("  installing into %s", dest);

  // --- space, toolchain
  step(2, "Checking disk space and the build tools");
  uint64_t need = 400ull << 20;
  if (!opt.data) {
    // files that are already there with the right size do not count
    for (int i = 0; i < disc_file_count(d); i++) {
      const disc_file* f = disc_file_at(d, i);
      out_path(tmp, sizeof tmp, data_root, f->path, 0);
      if (opt.force || plat_file_size(tmp) != (int64_t)f->size) need += f->size;
    }
  } else {
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, data_root, "DISK1");
    if (!plat_is_dir(probe)) die("--data %s: this folder does not contain DISK1", data_root);
  }
  int64_t avail = plat_free_space(dest);
  say("  space needed: %.1f GB, available: %.1f GB", (double)need / 1e9, (double)avail / 1e9);
  if (avail >= 0 && (uint64_t)avail < need)
    die("not enough free space in %s: %.1f GB needed, %.1f GB available.\n"
        "       Free some space or choose another folder with --dest.", dest, (double)need / 1e9, (double)avail / 1e9);
  resolve_tool(opt.cc, "cc", payload, g_cc, sizeof g_cc);
  resolve_tool(opt.ld, "ld", payload, g_ld, sizeof g_ld);
  say("  compiler: %s", g_cc);
  if (g_ld[0]) say("  linker:   %s", g_ld);
  preflight(payload, build);
  say("  build tools work");

  double t_start = plat_now();
  step(3, opt.data ? "Game data (using the folder given with --data)" : "Extracting the game data from the disc image");
  if (!opt.data) extract_files(d, data_root);
  else say("  %s", data_root);
  {
    char probe[PATH_MAX_LEN];
    join(probe, sizeof probe, data_root, "DISK1");
    if (!plat_is_dir(probe)) die("the extracted data has no DISK1 folder (%s): unexpected disc layout", data_root);
  }

  step(4, "Compiling the game (this is the long step)");
  join(tmp, sizeof tmp, inc_dir, "assets");
  plat_mkdirs(tmp);
  gen_assets(payload, inc_dir);
  tu* tus;
  int ntus;
  compile_all(payload, build, inc_dir, &tus, &ntus);
  char oh[65];
  objects_hash(tus, ntus, oh);
  const char* want_oh = mf("objects_sha256", "");
  if (g_log) fprintf(g_log, "game objects SHA-256: %s\n", oh);
  if (*want_oh && !opt.cc) {
    if (!strcmp(want_oh, oh)) say("  the compiled game code is bit-identical to the tested build (SHA-256 %.16s...)", oh);
    else say("  WARNING: the compiled game code differs from the tested build.\n           expected %s\n           got      %s", want_oh, oh);
  } else {
    say("  game objects SHA-256 %s", oh);
  }

  step(5, "Linking");
  copy_dir(payload, "runtime", dest);
  link_game(payload, build, dest, tus, ntus);

  step(6, "Writing settings and documentation");
  write_ini(dest, data_root);
  copy_dir(payload, "docs", dest);
  say("  sakurawars5.ini: data=%s", data_root);

  step(7, "Checking the installed game");
  int ok = 1;
  if (opt.no_verify) say("  skipped (--no-verify)");
#ifndef _WIN32
  else if (!*mf("verify_runner", "") && !getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY"))
    // the game needs a window system even for its null renderer
    say("  skipped: this session has no display (DISPLAY / WAYLAND_DISPLAY), so the game cannot be started from here.\n"
        "  The build itself is complete; start the game from a desktop session.");
#endif
  else ok = verify(build, dest);
  disc_close(d);
  if (!ok)
    die("the installed game did not pass its test run. The files were left in place.\n"
        "       If this machine has no usable 32-bit graphics/SDL libraries the game cannot start here; the\n"
        "       README names what it needs. --no-verify skips this check. Log: %s", logp);

  if (!opt.keep_build) plat_remove_tree(build);
  char exe[PATH_MAX_LEN];
  join(exe, sizeof exe, dest, mf("exe_name", "sakurawars5"));
  say("\nDone in %.0f s.\n\n  Start the game:  %s\n  Read first:      README.txt in %s (controls, where saves are stored)\n"
      "  If you move the folder, run the installer again or edit the data= line in sakurawars5.ini.\n"
      "  To uninstall, delete the folder.",
      plat_now() - t_start, exe, dest);
  finish(0);
  return 0;
}
