/* Game-side view of the Wii SDK for gfx_test: Wii-ABI prototypes and layouts, exactly what game code
 * compiled from the decomp sees (32-byte GXTexObj, 12-byte GXTlutObj, 0xB0-byte KPADStatus, 3-argument
 * GXSetArray, GXColor by value). It must never be mixed with aurora's headers in one TU. */
#ifndef GFX_TEST_GAME_SDK_H
#define GFX_TEST_GAME_SDK_H
#include <stdint.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef int16_t s16;
typedef uint32_t u32;
typedef int32_t s32;
typedef float f32;
typedef int BOOL;
typedef u8 GXBool;

typedef struct { u32 dummy[8]; } GXTexObj;   /* 0x20 */
typedef struct { u32 dummy[3]; } GXTlutObj;  /* 0x0C */
typedef struct { u8 r, g, b, a; } GXColor;
typedef struct { u32 dummy[16]; } GXLightObj;
typedef f32 Mtx[3][4];
typedef f32 Mtx44[4][4];
typedef struct GXRenderModeObj GXRenderModeObj;
typedef struct GXFifoObj GXFifoObj;

#ifdef __cplusplus
extern "C" {
#endif
/* gx */
GXFifoObj *GXInit(void *base, u32 size);
void GXSetVtxDesc(u32 attr, u32 type);
void GXClearVtxDesc(void);
void GXSetVtxAttrFmt(u32 fmt, u32 attr, u32 cnt, u32 type, u8 frac);
void GXSetArray(u32 attr, const void *data, u8 stride);
void GXInvalidateVtxCache(void);
void GXBegin(u32 prim, u32 fmt, u16 n);
void GXBeginDisplayList(void *list, u32 size);
u32 GXEndDisplayList(void);
void GXCallDisplayList(const void *list, u32 n);
void GXSetNumTexGens(u8 n);
void GXSetTexCoordGen2(u32 dst, u32 func, u32 src, u32 mtx, GXBool nrm, u32 pt);
void GXSetNumChans(u8 n);
void GXSetChanCtrl(u32 chan, GXBool en, u32 amb, u32 mat, u32 mask, u32 diff, u32 attn);
void GXSetChanMatColor(u32 chan, GXColor c);
void GXSetNumTevStages(u8 n);
void GXSetTevOp(u32 stage, u32 mode);
void GXSetTevOrder(u32 stage, u32 coord, u32 map, u32 chan);
void GXSetTevColorIn(u32 s, u32 a, u32 b, u32 c, u32 d);
void GXSetTevAlphaIn(u32 s, u32 a, u32 b, u32 c, u32 d);
void GXSetTevColorOp(u32 s, u32 op, u32 bias, u32 scale, GXBool clamp, u32 reg);
void GXSetTevAlphaOp(u32 s, u32 op, u32 bias, u32 scale, GXBool clamp, u32 reg);
void GXSetTevKColor(u32 id, GXColor c);
void GXSetTevKColorSel(u32 s, u32 sel);
void GXSetTevKAlphaSel(u32 s, u32 sel);
void GXSetTevSwapMode(u32 s, u32 ras, u32 tex);
void GXSetTevSwapModeTable(u32 t, u32 r, u32 g, u32 b, u32 a);
void GXSetBlendMode(u32 type, u32 src, u32 dst, u32 op);
void GXSetAlphaCompare(u32 c0, u8 r0, u32 op, u32 c1, u8 r1);
void GXSetZMode(GXBool cmp, u32 fn, GXBool upd);
void GXSetCullMode(u32 m);
void GXSetColorUpdate(GXBool on);
void GXSetAlphaUpdate(GXBool on);
void GXSetProjection(const void *mtx, u32 type);
void GXLoadPosMtxImm(const void *mtx, u32 id);
void GXSetCurrentMtx(u32 id);
void GXSetViewport(f32 l, f32 t, f32 w, f32 h, f32 n, f32 f);
void GXSetScissor(u32 l, u32 t, u32 w, u32 h);
void GXSetCopyClear(GXColor c, u32 z);
void GXSetDispCopySrc(u16 l, u16 t, u16 w, u16 h);
void GXSetDispCopyDst(u16 w, u16 h);
void GXCopyDisp(void *dest, GXBool clear);
void GXSetTexCopySrc(u16 l, u16 t, u16 w, u16 h);
void GXSetTexCopyDst(u16 w, u16 h, u32 fmt, GXBool mip);
void GXCopyTex(void *dest, GXBool clear);
void GXPixModeSync(void);
void GXDrawDone(void);
void GXInvalidateTexAll(void);
void GXSetFog(u32 type, GXColor c, f32 startz, f32 endz, f32 nearz, f32 farz); /* game ABI order */
void GXInitTexObj(GXTexObj *o, const void *data, u16 w, u16 h, u32 fmt, u32 ws, u32 wt, GXBool mip);
void GXInitTexObjCI(GXTexObj *o, const void *data, u16 w, u16 h, u32 fmt, u32 ws, u32 wt, GXBool mip, u32 tlut);
void GXInitTexObjLOD(GXTexObj *o, u32 minF, u32 magF, f32 minLod, f32 maxLod, f32 bias, GXBool clamp, GXBool edge,
                     u32 aniso);
void GXLoadTexObj(GXTexObj *o, u32 map);
void GXInitTlutObj(GXTlutObj *o, const void *data, u32 fmt, u16 n);
void GXLoadTlut(const GXTlutObj *o, u32 idx);
u32 GXGetTexBufferSize(u16 w, u16 h, u32 fmt, GXBool mip, u8 maxLod);
extern u8 GXNtsc480IntDf[];

/* vi */
void VIInit(void);
void VIConfigure(const void *rm);
void VIFlush(void);
void VISetNextFrameBuffer(void *fb);
void VIWaitForRetrace(void);
u32 VIGetRetraceCount(void);
void VISetBlack(BOOL b);

/* tpl */
void TPLBind(void *pal);
void *TPLGet(void *pal, u32 id);

/* mtx */
void PSMTXIdentity(Mtx m);
void C_MTXOrtho(Mtx44 m, f32 t, f32 b, f32 l, f32 r, f32 n, f32 f);

/* kpad / wpad */
s32 KPADReadEx(s32 chan, void *buf, u32 n, s32 *err);
void KPADInit(void);
s32 WPADProbe(s32 chan, u32 *type);

/* os cache (workstream E; stubbed in the test) */
void DCFlushRange(void *p, u32 n);
#ifdef __cplusplus
}
#endif
#endif
