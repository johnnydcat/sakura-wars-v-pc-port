// TPL: the Wii texture palette format. 32 .tpl files on the disc plus 7 Loading_0x_tpl arrays embedded in
// the game (text_800E1BD0.c) are big-endian. TPLBind turns the file into the SDK's in-memory structures
// *in place*: the descriptor tables are byte-swapped to host order and their offsets turned into pointers,
// exactly the layout the game then reads (TPLGet()->textureHeader->width, ...). Texel and palette data stay
// big-endian: that is GX memory order, which aurora's texture decoder expects.
//
//   TPLPalette     { u32 version (2142000); u32 numDescriptors; TPLDescriptor* descriptors; }
//   TPLDescriptor  { TPLHeader* texture; TPLClutHeader* clut; }
//   TPLHeader      { u16 height, width; u32 format; u8* data; u32 wrapS, wrapT, minFilter, magFilter;
//                    f32 LODBias; u8 edgeLODEnable, minLOD, maxLOD, unpacked; }            (0x24)
//   TPLClutHeader  { u16 numEntries; u8 unpacked, pad; u32 format; u8* data; }                (0x0C)
//
// The SDK's TPLBind is not idempotent (it would add the base to descriptorArray twice). This one is: a
// bound palette has its version in host order, and binding it again does nothing.
#include "bridge.hpp"

#include <unordered_set>

namespace {
constexpr u32 kTplVersion = 2142000;  // 0x0020AF30

inline u32 be32(const void* p) {
  const u8* b = static_cast<const u8*>(p);
  return u32(b[0]) << 24 | u32(b[1]) << 16 | u32(b[2]) << 8 | b[3];
}
inline void swap32(void* p) {
  u32 v;
  std::memcpy(&v, p, 4);
  v = __builtin_bswap32(v);
  std::memcpy(p, &v, 4);
}
inline void swap16(void* p) {
  u16 v;
  std::memcpy(&v, p, 2);
  v = __builtin_bswap16(v);
  std::memcpy(p, &v, 2);
}
inline void rebase(void* field, uintptr_t base) {  // field holds a host-order offset; make it a pointer
  u32 v;
  std::memcpy(&v, field, 4);
  if (v != 0) {
    v = static_cast<u32>(base + v);
  }
  std::memcpy(field, &v, 4);
}

struct TPLHeader {
  u16 height, width;
  u32 format;
  u8* data;
  u32 wrapS, wrapT, minFilter, magFilter;
  f32 LODBias;
  u8 edgeLODEnable, minLOD, maxLOD, unpacked;
};
static_assert(sizeof(TPLHeader) == 0x24);
struct TPLClutHeader {
  u16 numEntries;
  u8 unpacked, pad;
  u32 format;
  u8* data;
};
static_assert(sizeof(TPLClutHeader) == 0x0C);
struct TPLDescriptor {
  TPLHeader* textureHeader;
  TPLClutHeader* CLUTHeader;
};
struct TPLPalette {
  u32 versionNumber;
  u32 numDescriptors;
  TPLDescriptor* descriptorArray;
};
static_assert(sizeof(void*) == 4, "TPL structures hold 32-bit pointers");
} // namespace

SWV_GAME(void, TPLBind, (void* pal_)) {
  auto* pal = static_cast<TPLPalette*>(pal_);
  if (pal == nullptr || pal->versionNumber == kTplVersion) {
    return;  // already bound
  }
  if (be32(&pal->versionNumber) != kTplVersion) {
    swv::gfx::log("TPLBind(%p): bad version %08x", pal_, be32(&pal->versionNumber));
    return;
  }
  const auto base = reinterpret_cast<uintptr_t>(pal);
  swap32(&pal->versionNumber);
  swap32(&pal->numDescriptors);
  swap32(&pal->descriptorArray);
  rebase(&pal->descriptorArray, base);
  std::unordered_set<const void*> done;  // headers shared between descriptors are swapped once
  for (u32 i = 0; i < pal->numDescriptors; ++i) {
    TPLDescriptor& d = pal->descriptorArray[i];
    swap32(&d.textureHeader);
    swap32(&d.CLUTHeader);
    rebase(&d.textureHeader, base);
    rebase(&d.CLUTHeader, base);
    if (TPLHeader* h = d.textureHeader; h && done.insert(h).second) {
      swap16(&h->height);
      swap16(&h->width);
      swap32(&h->format);
      swap32(&h->data);
      swap32(&h->wrapS);
      swap32(&h->wrapT);
      swap32(&h->minFilter);
      swap32(&h->magFilter);
      swap32(&h->LODBias);
      if (!h->unpacked) {
        rebase(&h->data, base);
        h->unpacked = 1;
      }
    }
    if (TPLClutHeader* c = d.CLUTHeader; c && done.insert(c).second) {
      swap16(&c->numEntries);
      swap32(&c->format);
      swap32(&c->data);
      if (!c->unpacked) {
        rebase(&c->data, base);
        c->unpacked = 1;
      }
    }
  }
}

SWV_GAME(void*, TPLGet, (void* pal_, u32 id)) {
  auto* pal = static_cast<TPLPalette*>(pal_);
  if (pal->numDescriptors == 0) {
    return nullptr;
  }
  return &pal->descriptorArray[id % pal->numDescriptors];
}

// Game-ABI texture object functions (gx_texobj.cpp)
SWV_GAME_DECL(void, GXInitTexObj, (void*, const void*, u16, u16, GXTexFmt, GXTexWrapMode, GXTexWrapMode, GXBool));
SWV_GAME_DECL(void, GXInitTexObjCI,
              (void*, const void*, u16, u16, GXCITexFmt, GXTexWrapMode, GXTexWrapMode, GXBool, u32));
SWV_GAME_DECL(void, GXInitTexObjLOD, (void*, GXTexFilter, GXTexFilter, f32, f32, f32, GXBool, GXBool, GXAnisotropy));

// SDK: TPLGetGXTexObjFromPalette(pal, GXTexObj* (32-byte game object), id). Colour-indexed images get
// TLUT name GX_TLUT0; the caller loads the palette.
SWV_GAME(void, TPLGetGXTexObjFromPalette, (void* pal, void* texObj, u32 id)) {
  auto* d = static_cast<TPLDescriptor*>(swvg_TPLGet(pal, id));
  if (d == nullptr || d->textureHeader == nullptr) {
    return;
  }
  const TPLHeader* h = d->textureHeader;
  const GXBool mip = h->minLOD != h->maxLOD;
  const auto ws = static_cast<GXTexWrapMode>(h->wrapS), wt = static_cast<GXTexWrapMode>(h->wrapT);
  if (h->format == GX_TF_C4 || h->format == GX_TF_C8 || h->format == GX_TF_C14X2) {
    swvg_GXInitTexObjCI(texObj, h->data, h->width, h->height, static_cast<GXCITexFmt>(h->format), ws, wt, mip,
                        GX_TLUT0);
  } else {
    swvg_GXInitTexObj(texObj, h->data, h->width, h->height, static_cast<GXTexFmt>(h->format), ws, wt, mip);
  }
  swvg_GXInitTexObjLOD(texObj, static_cast<GXTexFilter>(h->minFilter), static_cast<GXTexFilter>(h->magFilter),
                       h->minLOD, h->maxLOD, h->LODBias, GX_FALSE, h->edgeLODEnable, GX_ANISO_1);
}
