/* Home Button Menu: safe stubs. The PC has no HBM UI; opening it behaves as if
 * the player closed it at once: HBMCalc reports a finished menu and
 * HBMGetSelectBtnNum returns HBM_SELECT_HOMEBTN (0, "back to the game"), so
 * the game's GnkHbm code restores its volumes and pads and resumes
 * (auto/homebutton.cpp, "case 0"). */
#include "rvl_internal.h"

#define HBM_SELECT_HOMEBTN 0

static int g_hbmOpen;

void HBMCreate(const void *dataInfo) { (void)dataInfo; g_hbmOpen = 0; }
void HBMDelete(void) { g_hbmOpen = 0; }
void HBMInit(void) { g_hbmOpen = 1; }
s32 HBMCalc(const void *controllerData) {
    (void)controllerData;
    g_hbmOpen = 0;
    return HBM_SELECT_HOMEBTN;
}
void HBMDraw(void) {}
s32 HBMGetSelectBtnNum(void) { return HBM_SELECT_HOMEBTN; }
BOOL HBMIsReassignedControllers(void) { return 0; }
void HBMSetAdjustFlag(BOOL flag) { (void)flag; }
void HBMStartBlackOut(void) {}
void HBMCreateSound(void *soundData, void *memBuf, u32 memSize) { (void)soundData; (void)memBuf; (void)memSize; }
void HBMDeleteSound(void) {}
void HBMUpdateSound(void) {}
void HBMSetBlackOutColor(u8 r, u8 g, u8 b) { (void)r; (void)g; (void)b; }
u32 HBMGetBlackOutColor(void) { return 0; }
void HBMSetVIBlack(BOOL flag) { (void)flag; }
void HBMSetSoundVolume(f32 vol) { (void)vol; }
void HBMCancel(void) { g_hbmOpen = 0; }
BOOL HBMIsActive(void) { return g_hbmOpen; }
