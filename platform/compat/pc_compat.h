/* pc_compat.h -- force-included (-include) into every game translation unit of the PC port.
 *
 * Maps CodeWarrior (mwcceppc) extensions used by the Sakura Wars V decompilation onto Clang/GCC
 * equivalents for a 32-bit little-endian x86 build. See docs/compat_notes.md for the rationale of
 * every mapping. Nothing in here may change the size or layout of a game struct.
 */
#ifndef SWV_PC_COMPAT_H
#define SWV_PC_COMPAT_H

#ifndef TARGET_PC
#define TARGET_PC 1
#endif

#if !defined(__i386__)
#error "The Sakura Wars V PC port must be compiled for 32-bit x86 (ILP32): -m32"
#endif

#define SWV_COMPAT_INLINE static inline __attribute__((always_inline, unused))

/* ------------------------------------------------------------------------------------------------
 * Byte-reversed loads/stores. The disc data is little-endian (PS2 heritage); the Wii code read it
 * with lwbrx/lhbrx (byte-reversed on a BE CPU). On LE x86 the same access is a plain native one.
 * CW signatures: __lwbrx(void *base, int offset), __stwbrx(value, void *base, int offset).
 * Accesses go through memcpy so that unaligned addresses and type punning stay well defined.
 * ---------------------------------------------------------------------------------------------- */
SWV_COMPAT_INLINE unsigned int swv_lwbrx(const void *base, int off) {
    unsigned int v;
    __builtin_memcpy(&v, (const char *)base + off, 4);
    return v;
}
SWV_COMPAT_INLINE unsigned short swv_lhbrx(const void *base, int off) {
    unsigned short v;
    __builtin_memcpy(&v, (const char *)base + off, 2);
    return v;
}
SWV_COMPAT_INLINE void swv_stwbrx(unsigned int v, void *base, int off) {
    __builtin_memcpy((char *)base + off, &v, 4);
}
SWV_COMPAT_INLINE void swv_sthbrx(unsigned short v, void *base, int off) {
    __builtin_memcpy((char *)base + off, &v, 2);
}
#define __lwbrx(base, off) swv_lwbrx((const void *)(base), (int)(off))
#define __lhbrx(base, off) swv_lhbrx((const void *)(base), (int)(off))
#define __stwbrx(v, base, off) swv_stwbrx((unsigned int)(v), (void *)(base), (int)(off))
#define __sthbrx(v, base, off) swv_sthbrx((unsigned short)(v), (void *)(base), (int)(off))

/* ------------------------------------------------------------------------------------------------
 * PowerPC integer intrinsics (pure integer semantics, endian-independent).
 * PPC numbers bits from the MSB: bit 0 is 0x80000000.
 * ---------------------------------------------------------------------------------------------- */
SWV_COMPAT_INLINE unsigned int swv_cntlzw(unsigned int x) { return x ? (unsigned int)__builtin_clz(x) : 32u; }
SWV_COMPAT_INLINE unsigned int swv_rotl32(unsigned int x, unsigned int n) {
    n &= 31u;
    return n ? (x << n) | (x >> (32u - n)) : x;
}
SWV_COMPAT_INLINE unsigned int swv_ppc_mask(unsigned int mb, unsigned int me) {
    unsigned int lo = 0xFFFFFFFFu >> (mb & 31u);
    unsigned int hi = 0xFFFFFFFFu << (31u - (me & 31u));
    return (mb & 31u) <= (me & 31u) ? (lo & hi) : (lo | hi);
}
#define __cntlzw(x) ((int)swv_cntlzw((unsigned int)(x)))
#define __rlwinm(x, sh, mb, me) ((int)(swv_rotl32((unsigned int)(x), (unsigned int)(sh)) & swv_ppc_mask((mb), (me))))
#define __rlwnm(x, sh, mb, me) ((int)(swv_rotl32((unsigned int)(x), (unsigned int)(sh)) & swv_ppc_mask((mb), (me))))
#define __rlwimi(a, b, sh, mb, me)                                                                                   \
    ((int)((swv_rotl32((unsigned int)(b), (unsigned int)(sh)) & swv_ppc_mask((mb), (me))) |                           \
           ((unsigned int)(a) & ~swv_ppc_mask((mb), (me)))))
#define __abs(x) __builtin_abs(x)
#define __labs(x) __builtin_labs(x)

/* ------------------------------------------------------------------------------------------------
 * PowerPC floating-point intrinsics. frsqrte/fres are 5/12-bit hardware estimates on Broadway; the
 * full-precision result is used here (callers refine with Newton steps, which then converge at once).
 * ---------------------------------------------------------------------------------------------- */
#define __fabs(x) __builtin_fabs(x)
#define __fabsf(x) __builtin_fabsf(x)
#define __fnabs(x) (-__builtin_fabs(x))
#define __fnabsf(x) (-__builtin_fabsf(x))
#define __frsqrte(x) (1.0 / __builtin_sqrt((double)(x)))
#define __fres(x) (1.0f / (float)(x))
#define __fsel(a, b, c) (((double)(a)) >= 0.0 ? (b) : (c))
#define __fsels(a, b, c) (((float)(a)) >= 0.0f ? (b) : (c))

/* ------------------------------------------------------------------------------------------------
 * Misc CW builtins
 * ---------------------------------------------------------------------------------------------- */
#define __alloca(n) __builtin_alloca(n)
/* CW's va_start() is __builtin_va_info(&ap); the decomp calls it directly (va_start is a no-op in the
 * decomp's stdarg.h, which platform/compat/include/stdarg.h replaces). */
/* __builtin_va_start ignores its second operand for codegen (on i386 the list always starts after the last named
 * parameter) and only warns (-Wvarargs, silenced for the game). (__builtin_c23_va_start is not available in C99/C++
 * modes: clang would treat it as an implicit external function.) */
#define __builtin_va_info(pap) __builtin_va_start(*(pap), 0)
/* Cache, sync and data-prefetch instructions have no meaning on the host. */
#define __dcbf(base, off) ((void)(base), (void)(off))
#define __dcbst(base, off) ((void)(base), (void)(off))
#define __dcbi(base, off) ((void)(base), (void)(off))
#define __dcbz(base, off) __builtin_memset((char *)(base) + (off), 0, 32)
#define __dcbt(base, off) __builtin_prefetch((const char *)(base) + (off))
#define __sync() __sync_synchronize()
#define __eieio() __sync_synchronize()
#define __isync() ((void)0)

/* __declspec(section "x"): placement in CW sections only served matching. On the host the data goes in
 * the default sections. The few `.ctors` entries (static-initialiser pointers) are rewritten by
 * tools/pc_xform.py into .init_array entries before compilation (a macro cannot look at the string). */
#define __declspec(x)
/* The section tools/pc_xform.py puts those entries in: the C runtime calls every pointer in it before main. */
#ifdef _WIN32
#define SWV_CTORS_SECTION ".CRT$XCU"
#else
#define SWV_CTORS_SECTION ".init_array"
#endif

/* CW `asm` function qualifier / blocks: not supported; the few files that use them carry TARGET_PC
 * C equivalents in the decomp (see compat_notes.md). */

/* CW keyword spellings */
#define __inline inline

/* `register` (ill-formed in C++17+) is accepted through -Wno-register. */

/* ------------------------------------------------------------------------------------------------
 * C++ object model helpers (docs/compat_notes.md "C++ ABI"; the dispatch macros are in the decomp's
 * include/common.h).
 * SWV_CSYM("name"): binds a declaration with a private C++ name to the C symbol `name`, so a decomp
 *   header can call a game C function (e.g. a C constructor behind a C++ base-class constructor)
 *   without redeclaring it (two extern "C" declarations of one name with different types conflict).
 * SWV_PLACE(p) T(args): constructs a T at p (placement new without <new>), for the C entry points of
 *   the game's C++ constructors (mwcc constructors return `this`; the wrappers do).
 * ---------------------------------------------------------------------------------------------- */
/* GXColor by value (the SDK/bridge signature); CodeWarrior passed structs by reference, so the game's local
 * prototypes take a pointer. swv_gxcolor_mem(p): the four bytes at p (a Color4b/u8[4] the game filled byte by
 * byte); swv_gxcolor_be(v): a colour the game holds as an integer 0xRRGGBBAA (big-endian word on the Wii). */
typedef struct swv_gxcolor { unsigned char r, g, b, a; } swv_gxcolor;
SWV_COMPAT_INLINE swv_gxcolor swv_gxcolor_mem(const void *p) {
    swv_gxcolor c;
    __builtin_memcpy(&c, p, 4);
    return c;
}
SWV_COMPAT_INLINE swv_gxcolor swv_gxcolor_be(unsigned int v) {
    swv_gxcolor c;
    c.r = (unsigned char)(v >> 24); c.g = (unsigned char)(v >> 16); c.b = (unsigned char)(v >> 8); c.a = (unsigned char)v;
    return c;
}

#define SWV_STR_(x) #x
#define SWV_STR(x) SWV_STR_(x)
#define SWV_CSYM(name) __asm__(SWV_STR(__USER_LABEL_PREFIX__) name)
#ifdef __cplusplus
extern "C++" {
struct swv_place_t {};
inline void *operator new(__SIZE_TYPE__, void *p, swv_place_t) noexcept { return p; }
}
#define SWV_PLACE(p) new ((void *)(p), swv_place_t())
#endif

/* ------------------------------------------------------------------------------------------------
 * ILP32 sanity: the game's struct layouts assume PPC EABI sizes and alignments.
 * ---------------------------------------------------------------------------------------------- */
#ifdef __cplusplus
#define SWV_STATIC_ASSERT(c, m) static_assert(c, m)
#else
#define SWV_STATIC_ASSERT(c, m) _Static_assert(c, m)
#endif
SWV_STATIC_ASSERT(sizeof(void *) == 4, "pointers must be 4 bytes (build with -m32)");
SWV_STATIC_ASSERT(sizeof(long) == 4, "long must be 4 bytes (s32/u32 are long)");
SWV_STATIC_ASSERT(sizeof(long long) == 8, "long long must be 8 bytes");
SWV_STATIC_ASSERT(sizeof(int) == 4 && sizeof(short) == 2, "int/short sizes");
SWV_STATIC_ASSERT(sizeof(double) == 8 && sizeof(float) == 4, "fp sizes");
/* PPC EABI aligns 8-byte scalars to 8 inside structs; i386 SysV does not unless -malign-double. */
struct swv_align_probe_d { char c; double d; };
struct swv_align_probe_ll { char c; long long l; };
SWV_STATIC_ASSERT(sizeof(struct swv_align_probe_d) == 16, "double must be 8-aligned in structs (-malign-double)");
SWV_STATIC_ASSERT(sizeof(struct swv_align_probe_ll) == 16, "long long must be 8-aligned in structs (-malign-double)");
SWV_STATIC_ASSERT((char)-1 < 0, "plain char must be signed, as with mwcceppc");

#endif /* SWV_PC_COMPAT_H */
