/* Replaces the decomp's CW include/stdarg.h (same include guard) for the PC build: native va_list.
 * CW code starts a list with __builtin_va_info(&ap) (mapped in pc_compat.h); va_start is accepted too. */
#ifndef STDARG_H
#define STDARG_H
#ifndef _VA_LIST
typedef __builtin_va_list va_list;
#define _VA_LIST
#endif
#ifndef __GNUC_VA_LIST
#define __GNUC_VA_LIST
typedef __builtin_va_list __gnuc_va_list;
#endif
#undef va_start
#undef va_arg
#undef va_end
#undef va_copy
#define va_start(ap, ...) __builtin_va_start(ap, 0)
#define va_arg(ap, type) __builtin_va_arg(ap, type)
#define va_end(ap) __builtin_va_end(ap)
#define va_copy(d, s) __builtin_va_copy(d, s)
#endif
