/* Compile-time proof that the ILP32 x86 build (-m32 -malign-double) keeps the Wii struct layouts.
 * Sizes are those documented in the decomp headers ("size 0x.." comments of the SDK structs, "alloc size" of the
 * game classes, i.e. what the game passes to its operator new). Built as part of swv_game. */
#include <stddef.h>
#include "common.h"
#include "revolution/ax.h"
#include "revolution/dsp.h"
#include "revolution/dvd.h"
#include "revolution/esp.h"
#include "revolution/fs.h"
#include "revolution/kpad.h"
#include "revolution/mix.h"
#include "revolution/nand.h"
#include "revolution/os.h"
#include "revolution/uusb.h"
#include "revolution/wpad.h"
#include "revolution/wud.h"
#include "cls/GnkTask.h"
#include "cls/IzHeap.h"
#include "cls/AbsManager.h"
#include "cls/GnuWipe.h"
#include "cls/SlgMain.h"
#include "cls/AbkBase.h"
#include "cls/IzFile.h"
#include "cls/IzStrIter.h"

#define SWV_CHECK_SIZE(T, n) _Static_assert(sizeof(T) == (n), #T " must be " #n " bytes as on the Wii")
#define SWV_CHECK_OFFSET(T, m, n) _Static_assert(offsetof(T, m) == (n), #T "." #m " must be at " #n)

/* SDK structs (include/revolution) */
SWV_CHECK_SIZE(AXITD, 0x40);
SWV_CHECK_SIZE(AXVPB, 0x168);
SWV_CHECK_SIZE(DSPTaskInfo, 0x50);
SWV_CHECK_SIZE(DVDCommandInfo, 0x14);
SWV_CHECK_SIZE(DVDErrorInfo, 0x80);
SWV_CHECK_SIZE(ESTicketView, 0xD8);
SWV_CHECK_SIZE(ISFSStats, 0x1C);
SWV_CHECK_SIZE(ISFSPathAttrArgs, 0x4C);
SWV_CHECK_SIZE(KPADEXStatus, 0x50);
SWV_CHECK_SIZE(KPADStatus, 0xB0);
SWV_CHECK_SIZE(KPADUnifiedWpadStatus, 0x38);
SWV_CHECK_SIZE(KPADObject, 0x0C);
SWV_CHECK_SIZE(KPADInsideStatus, 0x578);
SWV_CHECK_SIZE(MIXChannel, 0x70);
SWV_CHECK_SIZE(NANDBanner, 0xF0A0);
SWV_CHECK_SIZE(OSContext, 0x2C8);
SWV_CHECK_SIZE(OSThread, 0x318);
SWV_CHECK_SIZE(OSMutex, 0x18);
SWV_CHECK_SIZE(OSMessageQueue, 0x20);
SWV_CHECK_SIZE(BUFFER_Q, 0xC);
SWV_CHECK_SIZE(tUUSB_CB, 0x4C);
SWV_CHECK_SIZE(DPDObject, 0x08);
SWV_CHECK_SIZE(WPADStatus, 0x2A);
SWV_CHECK_SIZE(WPADFSStatus, 0x32);
SWV_CHECK_SIZE(WPADCLStatus, 0x36);
SWV_CHECK_SIZE(WPADTRStatus, 0x2E);
SWV_CHECK_SIZE(WPADBLStatus, 0x34);
SWV_CHECK_SIZE(WPADVSStatus, 0x4A);
SWV_CHECK_SIZE(DPDObjEx, 0x0C);
SWV_CHECK_SIZE(WPADStatusEx, 0x5A);
SWV_CHECK_SIZE(WPADRxStatus, 0x60);
SWV_CHECK_SIZE(WPADInfo, 0x18);
SWV_CHECK_SIZE(WPADCommand, 0x30);
SWV_CHECK_SIZE(WPADCmdQueue, 0x0C);
SWV_CHECK_SIZE(WPADGameInfo, 0x38);
SWV_CHECK_SIZE(WPADDevConfig, 0x2E);
SWV_CHECK_SIZE(WPADExtConfig, 0x1A);
SWV_CHECK_SIZE(WPADControlBlock, 0x9C0);
SWV_CHECK_SIZE(WUDDevInfo, 0x60);
SWV_CHECK_SIZE(WUDDevInfoList, 0xC);
SWV_CHECK_SIZE(WUDCB, 0x750);
SWV_CHECK_SIZE(WUDWbcNandRec, 0xA0);
SWV_CHECK_SIZE(struct OSAlarm, 0x30);          /* s64 members: needs -malign-double */
SWV_CHECK_OFFSET(struct OSAlarm, period, 0x18);
SWV_CHECK_OFFSET(struct OSAlarm, userData, 0x28);

/* game classes */
SWV_CHECK_SIZE(GnkTask, 0x34);
SWV_CHECK_SIZE(IzHeap, 0x24);
SWV_CHECK_SIZE(AbsManager, 0x84);
SWV_CHECK_SIZE(GnuWipe, 0x74);
SWV_CHECK_SIZE(GnuWipeTexture, 0x694);
SWV_CHECK_SIZE(GnuWipeCircle, 0x94);
SWV_CHECK_SIZE(GnuWipeLine, 0x90);
SWV_CHECK_SIZE(SlgMain, 0xBC);
SWV_CHECK_SIZE(AbkPlayer, 0xD0);
SWV_CHECK_SIZE(AbkScene, 0xB4);
SWV_CHECK_SIZE(AbkObject, 0xDC);
SWV_CHECK_SIZE(AbkSprite, 0x34);
SWV_CHECK_SIZE(IzStrIter, 0x2DC);
SWV_CHECK_OFFSET(IzFile, f14, 0x14);           /* pointer-heavy view: 4-byte pointers */
SWV_CHECK_OFFSET(IzFile, f28, 0x28);
SWV_CHECK_OFFSET(IzFile, f64, 0x64);
