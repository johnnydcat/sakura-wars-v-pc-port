// Hand-written part of the C++ layout check (included by the generated swv_cxx_layout_check.cpp).
// --- cross-checks against the decomp's C views (include/cls) and its size comments --------------------------
// The C structs name the vptr words: GnkTask.f10 holds GnkTask_vtbl ("alloc size 0x34/0x38/0x40", cls/GnkTask.h).
static_assert(sizeof(GnkTaskV) == sizeof(GnkTask) && sizeof(GnkTask) == 0x34, "GnkTaskV == cls GnkTask (0x34)");
static_assert(SWV_OFF(GnkTaskV, swv_vt_GnkTaskV) == SWV_OFF(GnkTask, f10), "GnkTask vptr is cls f10");
static_assert(SWV_OFF(GnkTaskV, f14) == SWV_OFF(GnkTask, f14), "GnkTask data after the vptr");
// SlgUnit (cls/SlgUnit.h): GnkTask base with its vptr at 0x10, the Sub34V base's vptr at 0x34 (cls f34), data from 0x38
static_assert(sizeof(Obj80406E20V) == sizeof(SlgUnit), "SlgUnit C++ view == cls SlgUnit");
static_assert(SWV_OFF(Obj80406E20V, swv_vt_GnkTaskV) == 0x10 && SWV_OFF(Obj80406E20V, swv_vt_Sub34V) == SWV_OFF(SlgUnit, f34),
              "SlgUnit vptrs at 0x10 and 0x34");
static_assert(SWV_OFF(Obj80406E20V, f38) == SWV_OFF(SlgUnit, f38), "SlgUnit data from 0x38");
// MrsUnit (cls/MrsUnit.h, 0x94) derives from GnkTask; its C++ view declares only the GnkTask part (0x34)
static_assert(SWV_OFF(MrsUnitV, swv_vt_GnkTaskV) == SWV_OFF(MrsUnit, f10), "MrsUnit vptr is cls f10");
// IzBase (cls/IzBase.h): vptr after f0..fC (cls f10); the view declares the first 0x14 bytes
static_assert(SWV_OFF(IzBaseV, swv_vt_IzBaseV) == SWV_OFF(IzBase, f10), "IzBase vptr is cls f10");
// Actor801A3E10.h: "two polymorphic bases (vtable pointers at 0x10 and 0x34), 0x4CC bytes"
static_assert(sizeof(Actor801A3E10) == 0x4CC && SWV_OFF(Actor801A3E10, swv_vt_ActorA801A3E10) == 0x10 &&
              SWV_OFF(Actor801A3E10, swv_vt_ActorB801A3E10) == 0x34, "Actor801A3E10 per its header comment");
// Actor801CD6E4.h: "vtable pointer at 0x10, 0x7AC bytes"
static_assert(sizeof(Base801CD6E4) == 0x7AC && SWV_OFF(Base801CD6E4, swv_vt_Base801CD6E4) == 0x10, "Base801CD6E4 per its header comment");
// pointers to member functions: mwcc's 12-byte PTMF
static_assert(sizeof(swv_ptmf) == 12 && SWV_OFF(swv_ptmf, vtbl_offset) == 4 && SWV_OFF(swv_ptmf, func) == 8, "mwcc PTMF layout");
