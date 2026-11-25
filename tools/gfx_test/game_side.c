/* gfx_test "game side": everything here is compiled like game code (Wii-ABI SDK prototypes from
 * game_sdk.h, FIFO stores through revolution/gx_wgpipe.h) and calls only the game-ABI symbols that
 * libswv_gfx exports. It exercises:
 *   - TPLBind/TPLGet on real (big-endian) TPL files: C8 + RGB565 TLUT, C8 + RGB5A3 TLUT, C4 + RGB565 TLUT
 *   - an HTX file converted by the game's own converter (text_80398158.c + text_80399ADC.c from the decomp):
 *     C8 with a 32-bit PS2 CLUT split into two IA8 TLUTs, drawn with the game's two-stage TEV setup
 *   - the converter's RGBA8 and RGB5A3 paths, fed synthetic PS2 texels built from that HTX image
 *   - FIFO-style vertex writes (s16 / u8 / f32) with automatic GXEnd
 *   - indexed vertex arrays (3-argument GXSetArray, INDEX16 through the pipe)
 *   - a display list built at run time, memcpy'd, called later (array sizes from the bridge trailer)
 *   - an EFB copy (GXCopyTex) used as a texture, and the game's end-of-frame copy-with-clear
 *   - a texture rewritten in place every frame (movie-style), GXInvalidateTexAll + DCFlushRange
 *   - VI pacing (VIWaitForRetrace / VIGetRetraceCount) and KPADReadEx
 */
#include "game_sdk.h"
#include "revolution/gx_wgpipe.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* game converter entry points (decomp, compiled with the game flags) */
s32 IzTexInfo_InitFromHtsf(void *tex, s32 clut, u8 *htsf);
s32 IzTexInfo_InitFromPvrt(void *tex, void *clut, void *pvrt);

/* host side (host.cpp) */
void host_after_present(u32 frame);
int host_frames(void);
const char *host_disc_root(void);
int host_synthetic(void);

enum { GX_VA_POS = 9, GX_VA_CLR0 = 11, GX_VA_TEX0 = 13 };
enum { GX_NONE = 0, GX_DIRECT = 1, GX_INDEX8 = 2, GX_INDEX16 = 3 };
enum { GX_S16 = 3, GX_F32 = 4, GX_RGBA8 = 5 };
enum { GX_QUADS = 0x80, GX_TRIANGLES = 0x90, GX_TRIANGLEFAN = 0xA0 };
enum { GX_TF_C4 = 8, GX_TF_C8 = 9, GX_TF_RGB5A3 = 5, GX_TF_RGBA8 = 6 };

typedef struct TexInfo { /* TextureInfo8F60 / S8039828C, 0x5C bytes */
    u8 p0[4];
    u16 width, height;
    u8 p8[0xC];
    u32 format;
    u32 pad18;
    u32 flags;
    u8 bits, mips, logw, logh;
    u8 sizes[7];
    u8 pad2b;
    u8 *levels[7];
    u8 rest[0x5C - 0x48];
} TexInfo;
typedef struct ClutInfo { /* S80398588, 0x18 bytes */
    u8 p0[8];
    u32 f8;
    u8 *plane1, *plane2;
    u8 bits, p15;
    u16 count;
} ClutInfo;
typedef struct TPLHeader {
    u16 height, width;
    u32 format;
    u8 *data;
    u32 wrapS, wrapT, minFilter, magFilter;
    f32 LODBias;
    u8 edgeLODEnable, minLOD, maxLOD, unpacked;
} TPLHeader;
typedef struct TPLClutHeader {
    u16 numEntries;
    u8 unpacked, pad;
    u32 format;
    u8 *data;
} TPLClutHeader;
typedef struct TPLDescriptor {
    TPLHeader *textureHeader;
    TPLClutHeader *CLUTHeader;
} TPLDescriptor;

static void *load_file(const char *rel, u32 *size_out) {
    char path[1024];
    snprintf(path, sizeof path, "%s/%s", host_disc_root(), rel);
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "gfx_test: cannot open %s\n", path);
        exit(2);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    void *p = aligned_alloc(32, (n + 31) & ~31);
    if (fread(p, 1, n, f) != (size_t)n) exit(2);
    fclose(f);
    if (size_out) *size_out = (u32)n;
    return p;
}

/* ---- the game's TPL texture setup (WdcError_InitTexObj, text_80019544.c) */
static void tpl_init_texobj(GXTexObj *obj, void *pal, u32 id) {
    TPLDescriptor *d = (TPLDescriptor *)TPLGet(pal, id);
    TPLHeader *h = d->textureHeader;
    u32 type = h->format;
    GXBool flag = h->minLOD != h->maxLOD;
    if (type - 8 <= 1u) {
        GXTlutObj tl;
        GXInitTexObjCI(obj, h->data, h->width, h->height, type, h->wrapS, h->wrapT, flag, 0);
        GXInitTlutObj(&tl, d->CLUTHeader->data, d->CLUTHeader->format, d->CLUTHeader->numEntries);
        GXLoadTlut(&tl, 0);
    } else {
        GXInitTexObj(obj, h->data, h->width, h->height, type, h->wrapS, h->wrapT, flag);
    }
    GXInitTexObjLOD(obj, h->minFilter, h->magFilter, (f32)h->minLOD, (f32)h->maxLOD, h->LODBias, 0,
                    h->edgeLODEnable, 0);
}

/* ---- render-state helpers (what the game's Setup functions do) */
static void tev_modulate_tex(void) {
    GXSetNumChans(1);
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0, 0, 4);
    GXSetTevOp(0, 0 /* GX_MODULATE */);
    GXSetTevSwapMode(0, 0, 0);
}
/* textured, colour from the material register (vertex formats without CLR0) */
static void tev_modulate_tex_matreg(void) {
    GXColor white = {255, 255, 255, 255};
    tev_modulate_tex();
    GXSetChanCtrl(4, 0, 0, 0 /* GX_SRC_REG */, 0, 0, 2);
    GXSetChanMatColor(4, white);
}
static void tev_vertex_color(void) {
    GXSetNumChans(1);
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(0, 0xFF, 0xFF, 4);
    GXSetTevOp(0, 4 /* GX_PASSCLR */);
    GXSetTevSwapMode(0, 0, 0);
}
static void vfmt_s16_quad(void) { /* WdcError_SetupGX-style: s16 pos, u8 colour, s16 st (frac 8) */
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(0, GX_VA_POS, 1, GX_S16, 0);
    GXSetVtxAttrFmt(0, GX_VA_CLR0, 1, GX_RGBA8, 0);
    GXSetVtxAttrFmt(0, GX_VA_TEX0, 1, GX_S16, 8);
}
static void vfmt_f32_quad(void) { /* IzScreenFx-style: f32 pos, f32 st */
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(1, GX_VA_POS, 1, GX_F32, 0);
    GXSetVtxAttrFmt(1, GX_VA_TEX0, 1, GX_F32, 0);
}

/* a textured quad through the pipe, s16 positions / u8 colour / s16 st, like WdcError_Draw */
static void quad_s16(s16 x0, s16 y0, s16 x1, s16 y1, u8 alpha) {
    GXBegin(GX_QUADS, 0, 4);
    SWV_WGP_S16(x0); SWV_WGP_S16(y0); SWV_WGP_S16(0);
    SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(alpha);
    SWV_WGP_S16(0); SWV_WGP_S16(0);
    SWV_WGP_S16(x1); SWV_WGP_S16(y0); SWV_WGP_S16(0);
    SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(alpha);
    SWV_WGP_S16(256); SWV_WGP_S16(0);
    SWV_WGP_S16(x1); SWV_WGP_S16(y1); SWV_WGP_S16(0);
    SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(alpha);
    SWV_WGP_S16(256); SWV_WGP_S16(256);
    SWV_WGP_S16(x0); SWV_WGP_S16(y1); SWV_WGP_S16(0);
    SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(255); SWV_WGP_U8(alpha);
    SWV_WGP_S16(0); SWV_WGP_S16(256);
    /* no GXEnd: the bridge closes the primitive after 4 vertices */
}
/* the same with f32 writes (IzScreenFx_DrawQuad-style) */
static void quad_f32(f32 x0, f32 y0, f32 x1, f32 y1) {
    GXBegin(GX_QUADS, 1, 4);
    SWV_WGP_F32(x0); SWV_WGP_F32(y0); SWV_WGP_F32(0.0f); SWV_WGP_F32(0.0f); SWV_WGP_F32(0.0f);
    SWV_WGP_F32(x1); SWV_WGP_F32(y0); SWV_WGP_F32(0.0f); SWV_WGP_F32(1.0f); SWV_WGP_F32(0.0f);
    SWV_WGP_F32(x1); SWV_WGP_F32(y1); SWV_WGP_F32(0.0f); SWV_WGP_F32(1.0f); SWV_WGP_F32(1.0f);
    SWV_WGP_F32(x0); SWV_WGP_F32(y1); SWV_WGP_F32(0.0f); SWV_WGP_F32(0.0f); SWV_WGP_F32(1.0f);
}

/* ---- HTX via the game's converter */
static TexInfo s_htxTex;
static ClutInfo s_htxClut;
static u8 *s_htxRgba; /* linear RGBA decoded back from the converted GX data (for the synthetic tests) */

static void load_htx(const char *rel) {
    u8 *f = (u8 *)load_file(rel, NULL);
    if (memcmp(f, "HTEX", 4) != 0) {
        fprintf(stderr, "gfx_test: %s is not HTEX\n", rel);
        exit(2);
    }
    memset(&s_htxTex, 0, sizeof s_htxTex);
    memset(&s_htxClut, 0, sizeof s_htxClut);
    if (!IzTexInfo_InitFromHtsf(&s_htxTex, (s32)(uintptr_t)&s_htxClut, f + 0x10)) {
        fprintf(stderr, "gfx_test: IzTexInfo_InitFromHtsf failed\n");
        exit(2);
    }
    printf("gfx_test: %s -> %ux%u GX fmt %u (bits %u), CLUT %u entries x %u bits\n", rel, s_htxTex.width,
           s_htxTex.height, s_htxTex.format, s_htxTex.bits, s_htxClut.count, s_htxClut.bits);
}

/* ---- synthetic inputs (--synthetic: no game art, for screenshots that go into the repo) */
static void put_be16(u8 *p, u16 v) { p[0] = (u8)(v >> 8); p[1] = (u8)v; }
static void put_be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void hue(u32 i, u8 *rgb) { /* i in 0..255 -> a saturated hue */
    const u32 h = i * 6, f = h & 255;
    const u8 q = (u8)(255 - f), t = (u8)f;
    const u8 tab[6][3] = {{255, t, 0}, {q, 255, 0}, {0, 255, t}, {0, q, 255}, {t, 0, 255}, {255, 0, q}};
    memcpy(rgb, tab[(h >> 8) % 6], 3);
}
static u8 ring(u32 x, u32 y, u32 w, u32 h) {
    const f32 dx = (f32)x - w * 0.5f, dy = (f32)y - h * 0.5f;
    return (u8)((u32)(sqrtf(dx * dx + dy * dy) * 3.0f + atan2f(dy, dx) * 40.74f) & 255);
}
/* a big-endian TPL like the ones on the disc: one C8 image with an RGB565 TLUT */
static void *make_synth_tpl(u16 w, u16 h) {
    const u32 imgHdr = 0x220, dataOff = 0x260, size = dataOff + (u32)w * h;
    u8 *t = (u8 *)aligned_alloc(32, (size + 31) & ~31u);
    memset(t, 0, size);
    put_be32(t + 0, 2142000);
    put_be32(t + 4, 1);
    put_be32(t + 8, 0x0C);
    put_be32(t + 0x0C, imgHdr);
    put_be32(t + 0x10, 0x14);
    put_be16(t + 0x14, 256);
    put_be32(t + 0x18, 1 /* GX_TL_RGB565 */);
    put_be32(t + 0x1C, 0x20);
    for (u32 i = 0; i < 256; ++i) {
        u8 c[3];
        hue(i, c);
        put_be16(t + 0x20 + i * 2, (u16)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | (c[2] >> 3)));
    }
    put_be16(t + imgHdr + 0, h);
    put_be16(t + imgHdr + 2, w);
    put_be32(t + imgHdr + 4, GX_TF_C8);
    put_be32(t + imgHdr + 8, dataOff);
    put_be32(t + imgHdr + 0x14, 1);
    put_be32(t + imgHdr + 0x18, 1);
    for (u32 y = 0; y < h; ++y) {
        for (u32 x = 0; x < w; ++x) {
            t[dataOff + ((y >> 2) * (w >> 3) + (x >> 3)) * 32 + (y & 3) * 8 + (x & 7)] = ring(x, y, w, h);
        }
    }
    return t;
}
/* a PS2-style PVRT chunk as found in HTX files: C8 (linear) + 256-entry 32-bit CLUT (CSM1 order) */
static void make_synth_pvrt(void) {
    const u32 w = 64, h = 64, n = 0x400 + w * h;
    u8 *c = (u8 *)aligned_alloc(32, (16 + n + 31) & ~31u);
    memcpy(c, "PVRT", 4);
    const u32 size = n + 8, fmt = 0x6c09;
    const u16 ww = (u16)w, hh = (u16)h;
    memcpy(c + 4, &size, 4);
    memcpy(c + 8, &fmt, 4);
    memcpy(c + 12, &ww, 2);
    memcpy(c + 14, &hh, 2);
    for (u32 i = 0; i < 256; ++i) {
        const u32 src = (i & 0xE7) | ((i << 1) & 0x10) | ((i >> 1) & 8); /* PS2 CSM1 swizzle */
        u8 rgb[3];
        hue(255 - i, rgb);
        c[16 + src * 4 + 0] = rgb[0];
        c[16 + src * 4 + 1] = rgb[1];
        c[16 + src * 4 + 2] = rgb[2];
        c[16 + src * 4 + 3] = (u8)(i < 16 ? i * 8 : 0x80); /* PS2 alpha: 0x80 = opaque */
    }
    for (u32 y = 0; y < h; ++y) {
        for (u32 x = 0; x < w; ++x) {
            c[16 + 0x400 + y * w + x] = (u8)((x ^ y) * 4 + ring(x, y, w, h) / 4);
        }
    }
    memset(&s_htxTex, 0, sizeof s_htxTex);
    memset(&s_htxClut, 0, sizeof s_htxClut);
    IzTexInfo_InitFromPvrt(&s_htxTex, &s_htxClut, c);
    printf("gfx_test: synthetic PS2 PVRT -> %ux%u GX fmt %u (bits %u), CLUT %u entries x %u bits\n", s_htxTex.width,
           s_htxTex.height, s_htxTex.format, s_htxTex.bits, s_htxClut.count, s_htxClut.bits);
}

/* decode the converted GX C8 + split-IA8 TLUT pair back to linear RGBA (bytes R,G,B,A) */
static void decode_htx_rgba(void) {
    const u32 w = s_htxTex.width, h = s_htxTex.height;
    s_htxRgba = (u8 *)malloc(w * h * 4);
    for (u32 y = 0; y < h; ++y) {
        for (u32 x = 0; x < w; ++x) {
            const u32 off = ((y >> 2) * (w >> 3) + (x >> 3)) * 32 + (y & 3) * 8 + (x & 7);
            const u8 v = s_htxTex.levels[0][off];
            u8 *o = s_htxRgba + (y * w + x) * 4;
            o[0] = s_htxClut.plane1[2 * v + 1];
            o[1] = s_htxClut.plane1[2 * v];
            o[2] = s_htxClut.plane2[2 * v + 1];
            o[3] = s_htxClut.plane2[2 * v];
        }
    }
}

/* synthetic PVRT chunk with PS2-format texels, converted by the game (IzTexInfo_InitFromPvrt) */
static void make_ps2_texture(TexInfo *tex, u32 pvrtFormat, int bits16) {
    const u32 w = s_htxTex.width, h = s_htxTex.height;
    const u32 n = w * h * (bits16 ? 2 : 4);
    /* the converter's 16-bit tiling loop (text_80398158.c:825) indexes u16 texels with a 32-entry tile
       stride, i.e. it writes 2x the image size: give it the room (see docs/gfx_bridge.md) */
    const u32 alloc = 16 + (bits16 ? 2 * n : n);
    u8 *chunk = (u8 *)aligned_alloc(32, (alloc + 31) & ~31u);
    memcpy(chunk, "PVRT", 4);
    const u32 size = n + 8;
    memcpy(chunk + 4, &size, 4);
    memcpy(chunk + 8, &pvrtFormat, 4);
    const u16 ww = (u16)w, hh = (u16)h;
    memcpy(chunk + 12, &ww, 2);
    memcpy(chunk + 14, &hh, 2);
    u8 *d = chunk + 16;
    for (u32 i = 0; i < w * h; ++i) {
        const u8 *c = s_htxRgba + i * 4;
        if (bits16) { /* PSMCT16 little-endian: R 0-4, G 5-9, B 10-14, A 15 */
            const u16 t = (u16)((c[0] >> 3) | (c[1] >> 3) << 5 | (c[2] >> 3) << 10 | (c[3] >= 0x80 ? 0x8000 : 0));
            memcpy(d + i * 2, &t, 2);
        } else { /* PSMCT32: bytes R, G, B, A (0x80 = opaque) */
            d[i * 4 + 0] = c[0];
            d[i * 4 + 1] = c[1];
            d[i * 4 + 2] = c[2];
            d[i * 4 + 3] = (u8)((c[3] * 128 + 127) / 255);
        }
    }
    ClutInfo clut;
    memset(tex, 0, sizeof *tex);
    memset(&clut, 0, sizeof clut);
    IzTexInfo_InitFromPvrt(tex, &clut, chunk);
    printf("gfx_test: synthetic PVRT %#x -> GX fmt %u (bits %u)\n", pvrtFormat, tex->format, tex->bits);
}

/* ---- indexed mesh (IzMesh_Submit-style) and a display list (IzDList_BuildIndexed-style) */
typedef struct { f32 x, y, z, w; } Pos16; /* stride 16, as the game's vertex arrays */
static Pos16 s_meshPos[16];
static u8 s_meshClr[16][4];
static u16 s_dlIdx[3 * 6];
static void *s_dl;
static u32 s_dlSize;

static void build_mesh(void) {
    for (int i = 0; i < 7; ++i) {
        const f32 a = i == 0 ? 0.0f : (f32)(i - 1) * 3.14159265f / 3.0f;
        const f32 r = i == 0 ? 0.0f : 70.0f;
        s_meshPos[i].x = 80.0f + r * cosf(a);
        s_meshPos[i].y = 320.0f + r * sinf(a);
        s_meshPos[i].z = 0.0f;
        s_meshPos[i].w = 1.0f;
        s_meshClr[i][0] = i == 0 ? 255 : (u8)(i & 1 ? 255 : 40);
        s_meshClr[i][1] = i == 0 ? 255 : (u8)(i & 2 ? 255 : 40);
        s_meshClr[i][2] = i == 0 ? 255 : (u8)(i & 4 ? 255 : 40);
        s_meshClr[i][3] = 255;
    }
    /* second copy, shifted, for the display list */
    for (int i = 0; i < 7; ++i) {
        s_meshPos[8 + i] = s_meshPos[i];
        s_meshPos[8 + i].x += 160.0f;
        memcpy(s_meshClr[8 + i], s_meshClr[i], 4);
        s_meshClr[8 + i][0] ^= 0x80;
    }
    for (int t = 0; t < 6; ++t) {
        s_dlIdx[t * 3 + 0] = 8;
        s_dlIdx[t * 3 + 1] = (u16)(8 + 1 + t);
        s_dlIdx[t * 3 + 2] = (u16)(8 + 1 + (t + 1) % 6);
    }
    DCFlushRange(s_meshPos, sizeof s_meshPos);
    DCFlushRange(s_meshClr, sizeof s_meshClr);

    /* display list: vertex format + one indexed triangle list, built into scratch and copied */
    static u8 scratch[0x10000] __attribute__((aligned(32)));
    GXBeginDisplayList(scratch, sizeof scratch);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_CLR0, GX_INDEX16);
    GXSetVtxAttrFmt(2, GX_VA_POS, 1, GX_F32, 0);
    GXSetVtxAttrFmt(2, GX_VA_CLR0, 1, GX_RGBA8, 0);
    GXBegin(GX_TRIANGLES, 2, 18);
    for (int i = 0; i < 18; ++i) {
        SWV_WGP_U16(s_dlIdx[i]); /* position index */
        SWV_WGP_U16(s_dlIdx[i]); /* colour index */
    }
    s_dlSize = GXEndDisplayList();
    s_dl = aligned_alloc(32, (s_dlSize + 31) & ~31u);
    memcpy(s_dl, scratch, s_dlSize);
    printf("gfx_test: display list %u bytes\n", s_dlSize);
}

static void draw_mesh(void) {
    tev_vertex_color();
    GXClearVtxDesc();
    GXSetArray(GX_VA_POS, s_meshPos, 16);
    GXSetArray(GX_VA_CLR0, s_meshClr, 4);
    GXSetVtxDesc(GX_VA_POS, GX_INDEX16);
    GXSetVtxDesc(GX_VA_CLR0, GX_INDEX16);
    GXSetVtxAttrFmt(2, GX_VA_POS, 1, GX_F32, 0);
    GXSetVtxAttrFmt(2, GX_VA_CLR0, 1, GX_RGBA8, 0);
    GXBegin(GX_TRIANGLEFAN, 2, 8);
    for (int i = 0; i < 8; ++i) {
        const u16 idx = (u16)(i < 7 ? i : 1);
        SWV_WGP_S16(idx); /* IzMesh_EmitPosIndex16 */
        SWV_WGP_S16(idx); /* IzMesh_EmitClr0Index16 */
    }
    /* the display list uses the same arrays (indices 8..14) */
    GXSetArray(GX_VA_POS, s_meshPos, 16);
    GXSetArray(GX_VA_CLR0, s_meshClr, 4);
    GXCallDisplayList(s_dl, s_dlSize);
}

/* ---- movie-style texture rewritten in place each frame (GX RGBA8 tiles, like the CRI SFX converter) */
#define DYN_W 64
#define DYN_H 64
static u8 s_dyn[DYN_W * DYN_H * 4] __attribute__((aligned(32)));
static GXTexObj s_dynObj;

static void update_dynamic(u32 frame) {
    for (u32 y = 0; y < DYN_H; ++y) {
        for (u32 x = 0; x < DYN_W; ++x) {
            const u32 tile = (y >> 2) * (DYN_W >> 2) + (x >> 2);
            const u32 i = (y & 3) * 4 + (x & 3);
            u8 *t = s_dyn + tile * 64;
            const int bar = ((x + frame * 2) / 8) & 1;
            t[i * 2 + 0] = 255;                       /* A */
            t[i * 2 + 1] = bar ? 255 : 20;            /* R */
            t[32 + i * 2 + 0] = (u8)(y * 4);          /* G */
            t[32 + i * 2 + 1] = bar ? 20 : 255;       /* B */
        }
    }
    DCFlushRange(s_dyn, sizeof s_dyn);
}

static u8 s_efbCopy[320 * 240 * 4] __attribute__((aligned(32)));
static u8 s_efbFull[640 * 480 * 4] __attribute__((aligned(32)));
static u8 s_xfb[640 * 480 * 2] __attribute__((aligned(32)));

static void set_ortho(void) {
    Mtx44 p;
    Mtx m;
    C_MTXOrtho(p, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 1.0f);
    GXSetProjection(p, 1);
    PSMTXIdentity(m);
    GXLoadPosMtxImm(m, 0);
    GXSetCurrentMtx(0);
    GXSetViewport(0.0f, 0.0f, 640.0f, 480.0f, 0.0f, 1.0f);
    GXSetScissor(0, 0, 640, 480);
}

int game_main(void) {
    static u8 fifo[0x40000] __attribute__((aligned(32)));
    VIInit();
    VIConfigure(GXNtsc480IntDf);
    GXInit(fifo, sizeof fifo);
    KPADInit();

    /* TPLs (big-endian on disc) */
    const int synth = host_synthetic();
    void *strap = synth ? make_synth_tpl(320, 240) : load_file("IF/TITLE/strapA_ENG.tpl", NULL);
    void *loading = synth ? make_synth_tpl(64, 16) : load_file("SYSTEM/NL/Loading_00.tpl", NULL);
    void *dvd = synth ? make_synth_tpl(256, 16) : load_file("IF/CAUTION/WC_DVD_RETRY_ENG.tpl", NULL);
    TPLBind(strap);
    TPLBind(strap); /* idempotent */
    TPLBind(loading);
    TPLBind(dvd);
    {
        TPLHeader *h = ((TPLDescriptor *)TPLGet(strap, 0))->textureHeader;
        printf("gfx_test: strapA_ENG.tpl -> %ux%u fmt %u, TLUT fmt %u x %u\n", h->width, h->height, h->format,
               ((TPLDescriptor *)TPLGet(strap, 0))->CLUTHeader->format,
               ((TPLDescriptor *)TPLGet(strap, 0))->CLUTHeader->numEntries);
    }

    /* HTX through the game's converter, then the 32/16-bit converter paths */
    if (synth) {
        make_synth_pvrt();
    } else {
        load_htx("LONGDAY/BROMIDE/ld_bromide40.htx");
    }
    decode_htx_rgba();
    static TexInfo rgba8Tex, rgb5a3Tex;
    make_ps2_texture(&rgba8Tex, (0x30u << 9) | 9, 0);     /* PS2 32-bit -> GX RGBA8 (flags 0x80) */
    make_ps2_texture(&rgb5a3Tex, (0x30u << 9) | 0xEE, 1); /* PS2 16-bit -> GX RGB5A3 (linear) */

    build_mesh();
    GXInitTexObj(&s_dynObj, s_dyn, DYN_W, DYN_H, GX_TF_RGBA8, 0, 0, 0);
    GXInitTexObjLOD(&s_dynObj, 0, 0, 0.0f, 0.0f, 0.0f, 0, 0, 0);

    GXColor black = {16, 16, 32, 255};
    GXSetCopyClear(black, 0xFFFFFF);
    GXSetDispCopySrc(0, 0, 640, 480);
    GXSetDispCopyDst(640, 480);
    GXCopyDisp(s_xfb, 1);

    const int frames = host_frames();
    u32 last = VIGetRetraceCount();
    u32 startCount = last;
    for (u32 frame = 0; frames == 0 || frame < (u32)frames; ++frame) {
        GXInvalidateVtxCache();
        GXInvalidateTexAll(); /* IzFrame_Begin does this every frame */
        set_ortho();
        GXSetZMode(0, 7, 0);
        GXSetCullMode(0);
        GXSetBlendMode(1, 4, 5, 0);
        GXSetAlphaCompare(7, 0, 0, 7, 0);
        GXSetColorUpdate(1);
        GXSetAlphaUpdate(1);

        /* 1. strap screen (TPL C8 + RGB565 TLUT), FIFO s16 quad */
        {
            GXTexObj o;
            tpl_init_texobj(&o, strap, 0);
            GXLoadTexObj(&o, 0);
            tev_modulate_tex();
            vfmt_s16_quad();
            quad_s16(0, 0, 320, 240, 255);
        }
        /* 2. EFB copy of the strap quad (screen effect), drawn later in the bottom row */
        GXSetTexCopySrc(0, 0, 320, 240);
        GXSetTexCopyDst(320, 240, GX_TF_RGBA8, 0);
        GXCopyTex(s_efbCopy, 0);
        GXPixModeSync();

        /* 3. HTX bromide: C8 + two IA8 TLUTs, the game's two-stage TEV (text_803926FC.c) */
        {
            GXTexObj o[2];
            GXTlutObj t0, t1;
            GXInitTlutObj(&t0, s_htxClut.plane1, 0, s_htxClut.count);
            GXInitTlutObj(&t1, s_htxClut.plane2, 0, s_htxClut.count);
            GXLoadTlut(&t0, 0);
            GXLoadTlut(&t1, 1);
            GXInitTexObjCI(&o[0], s_htxTex.levels[0], s_htxTex.width, s_htxTex.height, s_htxTex.format, 0, 0, 0, 0);
            GXInitTexObjCI(&o[1], s_htxTex.levels[0], s_htxTex.width, s_htxTex.height, s_htxTex.format, 0, 0, 0, 1);
            GXInitTexObjLOD(&o[0], 1, 1, 0.0f, 0.0f, 0.0f, 1, 1, 0);
            GXInitTexObjLOD(&o[1], 1, 1, 0.0f, 0.0f, 0.0f, 1, 1, 0);
            GXLoadTexObj(&o[0], 0);
            GXLoadTexObj(&o[1], 1);
            GXColor k0 = {255, 255, 0, 255}, k1 = {0, 0, 255, 255};
            GXSetTevKColor(0, k0);
            GXSetTevKColor(1, k1);
            GXSetNumChans(0);
            GXSetNumTexGens(1);
            GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
            GXSetNumTevStages(2);
            GXSetTevSwapModeTable(1, 0, 3, 3, 3);
            GXSetTevSwapModeTable(2, 2, 2, 2, 3);
            GXSetTevOrder(0, 0, 0, 0xFF);
            GXSetTevSwapMode(0, 0, 1);
            GXSetTevKColorSel(0, 0xC);
            GXSetTevColorIn(0, 0xF, 8, 0xE, 0xF);
            GXSetTevColorOp(0, 0, 0, 0, 1, 0);
            GXSetTevAlphaIn(0, 7, 7, 7, 6);
            GXSetTevAlphaOp(0, 0, 0, 0, 1, 0);
            GXSetTevOrder(1, 0, 1, 0xFF);
            GXSetTevSwapMode(1, 0, 2);
            GXSetTevKColorSel(1, 0xD);
            GXSetTevColorIn(1, 0xF, 8, 0xE, 0);
            GXSetTevAlphaIn(1, 7, 6, 4, 7);
            GXSetTevColorOp(1, 0, 0, 0, 1, 0);
            GXSetTevAlphaOp(1, 0, 0, 0, 1, 0);
            vfmt_s16_quad();
            quad_s16(330, 10, 480, 160, 255);
            GXSetTevSwapModeTable(1, 0, 1, 2, 3);
            GXSetTevSwapModeTable(2, 0, 1, 2, 3);
        }
        /* 4./5. converter RGBA8 and RGB5A3 paths (synthetic PS2 texels) */
        {
            GXTexObj o;
            tev_modulate_tex_matreg();
            vfmt_f32_quad();
            GXInitTexObj(&o, rgba8Tex.levels[0], rgba8Tex.width, rgba8Tex.height, GX_TF_RGBA8, 0, 0, 0);
            GXInitTexObjLOD(&o, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
            GXLoadTexObj(&o, 0);
            quad_f32(490.0f, 10.0f, 630.0f, 160.0f);
            /* the game labels its 16-bit output GX format 4 (RGB565); the texels are RGB5A3 */
            GXInitTexObj(&o, rgb5a3Tex.levels[0], rgb5a3Tex.width, rgb5a3Tex.height, GX_TF_RGB5A3, 0, 0, 0);
            GXInitTexObjLOD(&o, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
            GXLoadTexObj(&o, 0);
            quad_f32(330.0f, 170.0f, 480.0f, 320.0f);
        }
        /* 6. Loading_00.tpl (C8 + RGB5A3 TLUT) and WC_DVD_RETRY_ENG.tpl (C4 + RGB565 TLUT) */
        {
            GXTexObj o;
            tev_modulate_tex();
            vfmt_s16_quad();
            tpl_init_texobj(&o, loading, 0);
            GXLoadTexObj(&o, 0);
            quad_s16(490, 200, 630, 228, 255);
            tpl_init_texobj(&o, dvd, 0);
            GXLoadTexObj(&o, 0);
            quad_s16(10, 440, 474, 480, 255);
        }
        /* 7. indexed arrays + display list */
        draw_mesh();
        /* 8. EFB copy as a texture */
        {
            GXTexObj o;
            tev_modulate_tex_matreg();
            vfmt_f32_quad();
            GXInitTexObj(&o, s_efbCopy, 320, 240, GX_TF_RGBA8, 0, 0, 0);
            GXInitTexObjLOD(&o, 1, 1, 0.0f, 0.0f, 0.0f, 0, 0, 0);
            GXLoadTexObj(&o, 0);
            quad_f32(330.0f, 330.0f, 470.0f, 435.0f);
        }
        /* 9. texture rewritten in place every frame */
        update_dynamic(frame);
        tev_modulate_tex_matreg();
        vfmt_f32_quad();
        GXLoadTexObj(&s_dynObj, 0);
        quad_f32(490.0f, 300.0f, 630.0f, 440.0f);

        /* input */
        {
            static u8 kbuf[16][0xB0];
            static u32 lastHold = 0xFFFFFFFF;
            s32 err = 0;
            const s32 n = KPADReadEx(0, kbuf, 16, &err);
            u32 hold = 0;
            memcpy(&hold, kbuf[0], 4);
            if (n > 0 && hold != lastHold) {
                printf("gfx_test: KPAD n=%d err=%d hold=%08x dev=%u\n", n, err, hold, kbuf[0][0x5C]);
                lastHold = hold;
            }
            if (frame == 0) {
                u32 type = 0;
                printf("gfx_test: KPADReadEx n=%d err=%d, WPADProbe=%d type=%u\n", n, err, WPADProbe(0, &type), type);
            }
        }

        /* IzFrame_End: copy to the XFB, then the full-EFB copy that also clears the EFB */
        GXCopyDisp(s_xfb, 0);
        GXSetTexCopySrc(0, 0, 640, 480);
        GXSetTexCopyDst(640, 480, GX_TF_RGBA8, 0);
        GXCopyTex(s_efbFull, 1);
        GXDrawDone();
        VISetNextFrameBuffer(s_xfb);
        VIFlush();
        VIWaitForRetrace();
        last = VIGetRetraceCount();
        host_after_present(frame);
    }
    printf("gfx_test: %d frames, %u retraces\n", frames, last - startCount);
    return 0;
}
