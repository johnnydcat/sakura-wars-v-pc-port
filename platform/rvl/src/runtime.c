/* CodeWarrior PPC EABI runtime helpers the game calls by name
 * (decomp src/Runtime.PPCEABI.H: NMWException.cpp, ptmf.c,
 * global_destructor_chain.c, runtime.c). Same semantics. */
#include "rvl_internal.h"
#include <string.h>

typedef void *(*ConstructorDestructor)(void *obj, short flag);

#define ARRAY_HEADER_SIZE 16 /* CW: { u32 elementSize, u32 count, pad[2] } before new[] arrays */

/* The game's operator delete[] (Gnk heap). Weak so the tests link without the game. */
extern void GnkDeleteArray(void *p) SWV_WEAK_REF;

void __construct_array(void *base, ConstructorDestructor ctor, ConstructorDestructor dtor, u32 size, u32 count) {
    (void)dtor; /* CW destroys the constructed part if a constructor throws; nothing throws here */
    u8 *p = (u8 *)base;
    for (u32 i = 0; i < count; ++i, p += size) ctor(p, 1);
}

void __destroy_arr(void *block, ConstructorDestructor dtor, u32 size, u32 count) {
    u8 *p = (u8 *)block + size * count;
    while (count--) {
        p -= size;
        dtor(p, -1);
    }
}

void *__construct_new_array(void *block, ConstructorDestructor ctor, ConstructorDestructor dtor, u32 size, u32 count) {
    (void)dtor;
    u8 *base = (u8 *)block;
    if (!base) return NULL;
    ((u32 *)base)[0] = size;
    ((u32 *)base)[1] = count;
    u8 *result = base + ARRAY_HEADER_SIZE;
    if (ctor) {
        u8 *p = result;
        for (u32 i = 0; i < count; ++i, p += size) ctor(p, 1);
    }
    return result;
}

void __destroy_new_array(void *block, ConstructorDestructor dtor) {
    if (!block) return;
    if (dtor) {
        u32 stride = *(u32 *)((u8 *)block - ARRAY_HEADER_SIZE);
        u32 count = *(u32 *)((u8 *)block - ARRAY_HEADER_SIZE + 4);
        u8 *p = (u8 *)block + stride * count;
        for (u32 i = 0; i < count; ++i) {
            p -= stride;
            dtor(p, -1);
        }
    }
    if (GnkDeleteArray) GnkDeleteArray((u8 *)block - ARRAY_HEADER_SIZE);
}

/* CW pointer-to-member-function: { s32 this_delta; s32 vtbl_offset; void *func / s32 ventry_offset } (12 bytes) */
typedef struct PTMF {
    s32 this_delta;
    s32 vtbl_offset;
    u32 func_data;
} PTMF;

/* __ptmf_null, named lbl_803C9750 in the game's symbols. 16 bytes: the C++
 * side of the game declares it with clang's 8-byte PMF type, CW code reads 12. */
__attribute__((aligned(8))) u32 lbl_803C9750[4] = {0, 0, 0, 0};

s32 __ptmf_test(const PTMF *p) { return (p->this_delta || p->vtbl_offset || p->func_data) ? 1 : 0; }

s32 __ptmf_cmpr(const PTMF *a, const PTMF *b) {
    return (a->this_delta != b->this_delta || a->vtbl_offset != b->vtbl_offset || a->func_data != b->func_data) ? 1 : 0;
}

/* Static destructor chain (__register_global_object). The Wii never runs it
 * (the game does not exit through main); call __destroy_global_chain to run it. */
typedef struct DestructorChain {
    struct DestructorChain *next;
    void *destructor;
    void *object;
} DestructorChain;

DestructorChain *__global_destructor_chain;

void __register_global_object(void *object, void *destructor, DestructorChain *regmem) {
    regmem->next = __global_destructor_chain;
    regmem->destructor = destructor;
    regmem->object = object;
    __global_destructor_chain = regmem;
}

void __destroy_global_chain(void) {
    DestructorChain *d;
    while ((d = __global_destructor_chain) != NULL) {
        __global_destructor_chain = d->next;
        ((void (*)(void *, s32))d->destructor)(d->object, -1);
    }
}

/* double -> u32 with the CW saturation: < 0 -> 0, >= 2^32 -> 0xFFFFFFFF.
 * Takes a DOUBLE (the real runtime signature, fp1). Game TUs that declare it
 * with an f32 parameter push 4 bytes instead of 8 on i386: see rvl_platform.md. */
u32 __cvt_fp2unsigned(f64 d) {
    if (!(d >= 0.0)) return 0;          /* negative (NaN: fctiwz path gives 0x80000000; keep 0) */
    if (d >= 4294967296.0) return 0xFFFFFFFFu;
    return (u32)d;
}

/* s64/u64 helpers of runtime.c (only called if m2c left an explicit call). */
s64 __div2i(s64 a, s64 b) { return b ? a / b : 0; }
u64 __div2u(u64 a, u64 b) { return b ? a / b : 0; }
s64 __mod2i(s64 a, s64 b) { return b ? a % b : 0; }
u64 __mod2u(u64 a, u64 b) { return b ? a % b : 0; }
u64 __shr2u(u64 a, s32 n) { return a >> (n & 63); }
s64 __shr2i(s64 a, s32 n) { return a >> (n & 63); }
f32 __cvt_sll_flt(s64 v) { return (f32)v; }
f64 __cvt_ull_dbl(u64 v) { return (f64)v; }
f64 __cvt_sll_dbl(s64 v) { return (f64)v; }
u64 __cvt_dbl_ull(f64 d) { return d <= 0.0 ? 0 : d >= 18446744073709551616.0 ? ~0ull : (u64)d; }
s64 __cvt_dbl_sll(f64 d) { return (s64)d; }

/* fn_802930B4: nw4r::db::Warning(file, line, fmt, ...) (decomp src/CRI/text_80292EE8.c; the library is not
 * compiled for the PC). Without a db console it is "%s:%d Warning:" + the message + "\n" through OSReport,
 * as the real function does when no console is attached. Called by IzFSqrt on a negative argument and by a few
 * model routines. */
#include <stdarg.h>
#include <stdio.h>
void fn_802930B4(const char *file, s32 line, const char *fmt, ...) {
    static unsigned s_count;
    if (++s_count > 64) return;  /* IzFSqrt can hit this every frame: keep the log readable */
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[nw4r] %s:%d Warning: ", file ? file : "?", (int)line);
    vfprintf(stderr, fmt ? fmt : "", ap);
    fputc('\n', stderr);
    va_end(ap);
}
