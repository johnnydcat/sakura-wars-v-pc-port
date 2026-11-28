/* installer/linux/glibc_compat.c: linked into payload/platform/swv_platform.o by installer/package.py.
 *
 * The platform part is compiled on the release machine against its glibc headers. Since glibc 2.38 those
 * headers redirect strtol & co. and the scanf family to new symbols (__isoc23_strtol, ...: the C23 variants
 * that also accept the 0b prefix) whenever _GNU_SOURCE is defined, which it always is for C++. A glibc older
 * than 2.38 does not have these symbols, and the user's link of the game would fail on them. They are the only
 * reason, together with arc4random (glibc 2.36, used by the static libstdc++'s std::random_device), why the
 * platform part would need a glibc newer than 2.34, so they are defined here on top of functions older glibc
 * versions have. The definitions are hidden: they serve the objects of this program only and are not exported
 * to the shared libraries of the process. Difference in behaviour: a number written with a 0b prefix is not
 * parsed as binary; nothing in the port relies on that.
 *
 * No libc header is included, so that the declarations below are not redirected themselves.
 * package.py checks after the prelink which glibc version each symbol the platform objects still need first
 * appeared in, and fails above its baseline (GLIBC_BASELINE): a new redirect that is not defined here shows up
 * there.
 */
typedef __builtin_va_list swv_va_list;

extern long strtol(const char *, char **, int);
extern unsigned long strtoul(const char *, char **, int);
extern long long strtoll(const char *, char **, int);
extern unsigned long long strtoull(const char *, char **, int);
extern int vsscanf(const char *, const char *, swv_va_list);
extern int vfscanf(void *, const char *, swv_va_list);
extern int getentropy(void *, unsigned int); /* glibc 2.25 */

#define SWV_HIDDEN __attribute__((visibility("hidden")))

SWV_HIDDEN long __isoc23_strtol(const char *s, char **end, int base) { return strtol(s, end, base); }
SWV_HIDDEN unsigned long __isoc23_strtoul(const char *s, char **end, int base) { return strtoul(s, end, base); }
SWV_HIDDEN long long __isoc23_strtoll(const char *s, char **end, int base) { return strtoll(s, end, base); }
SWV_HIDDEN unsigned long long __isoc23_strtoull(const char *s, char **end, int base) { return strtoull(s, end, base); }

SWV_HIDDEN int __isoc23_vsscanf(const char *s, const char *fmt, swv_va_list ap) { return vsscanf(s, fmt, ap); }
SWV_HIDDEN int __isoc23_vfscanf(void *f, const char *fmt, swv_va_list ap) { return vfscanf(f, fmt, ap); }

SWV_HIDDEN int __isoc23_sscanf(const char *s, const char *fmt, ...) {
  swv_va_list ap;
  int r;
  __builtin_va_start(ap, fmt);
  r = vsscanf(s, fmt, ap);
  __builtin_va_end(ap);
  return r;
}

SWV_HIDDEN int __isoc23_fscanf(void *f, const char *fmt, ...) {
  swv_va_list ap;
  int r;
  __builtin_va_start(ap, fmt);
  r = vfscanf(f, fmt, ap);
  __builtin_va_end(ap);
  return r;
}

/* glibc 2.36. Same contract: a uniformly random 32-bit value from the kernel's generator. */
SWV_HIDDEN unsigned int arc4random(void) {
  unsigned int v = 0;
  if (getentropy(&v, sizeof v) != 0)
    __builtin_trap(); /* glibc's arc4random aborts as well when the kernel gives no entropy */
  return v;
}

/* glibc 2.38, needed by SDL 3 when it is linked statically into the platform part (release builds, cmake/aurora.cmake):
 * its configure finds strlcpy & co. in the build machine's glibc and uses them; and wcstol is redirected as strtol
 * is. The BSD contracts: copy / append with truncation, always terminated when size > 0, return the length the
 * whole result would have had. */
typedef __SIZE_TYPE__ swv_size_t;
typedef __WCHAR_TYPE__ swv_wchar_t;
extern long wcstol(const swv_wchar_t *, swv_wchar_t **, int);
SWV_HIDDEN long __isoc23_wcstol(const swv_wchar_t *s, swv_wchar_t **end, int base) { return wcstol(s, end, base); }

SWV_HIDDEN swv_size_t strlcpy(char *dst, const char *src, swv_size_t size) {
  swv_size_t n = 0;
  while (src[n]) n++;
  if (size) {
    swv_size_t c = n < size - 1 ? n : size - 1;
    for (swv_size_t i = 0; i < c; i++) dst[i] = src[i];
    dst[c] = 0;
  }
  return n;
}
SWV_HIDDEN swv_size_t strlcat(char *dst, const char *src, swv_size_t size) {
  swv_size_t d = 0;
  while (d < size && dst[d]) d++;
  if (d == size) { swv_size_t n = 0; while (src[n]) n++; return size + n; }
  return d + strlcpy(dst + d, src, size - d);
}
SWV_HIDDEN swv_size_t wcslcpy(swv_wchar_t *dst, const swv_wchar_t *src, swv_size_t size) {
  swv_size_t n = 0;
  while (src[n]) n++;
  if (size) {
    swv_size_t c = n < size - 1 ? n : size - 1;
    for (swv_size_t i = 0; i < c; i++) dst[i] = src[i];
    dst[c] = 0;
  }
  return n;
}
SWV_HIDDEN swv_size_t wcslcat(swv_wchar_t *dst, const swv_wchar_t *src, swv_size_t size) {
  swv_size_t d = 0;
  while (d < size && dst[d]) d++;
  if (d == size) { swv_size_t n = 0; while (src[n]) n++; return size + n; }
  return d + wcslcpy(dst + d, src, size - d);
}
