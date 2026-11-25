/* The CRI API surface the game calls (ADX 9.44 / Sofdec, Wii build of 2009), implemented by swv_cri.
 *
 * Names and argument order follow the CRI SDK. Functions the decompilation still calls by address keep
 * that name (fn_XXXXXXXX) as the linked symbol; the comment gives the CRI name they correspond to.
 * Handles are opaque: the game only stores them (as s32) and passes them back, it never reads their fields.
 * The game declares these functions locally with s32 for handles/pointers; with C linkage and ILP32 that is
 * ABI-identical to the declarations here.
 *
 * Struct layouts match the decomp's include/cri/mwsfd.h (sizes the game allocates: MWSFD_CRPRM 0x4C,
 * MWSFD_HDRINF 0x48, MWS_FRM 0xA8, MWSFD_INIT_PRM 0x20). */
#ifndef SWV_CRI_API_H
#define SWV_CRI_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct swv_adxt_obj *ADXT;
typedef struct swv_adxf_obj *ADXF;
typedef struct swv_mwply_obj *MWPLY;

/* ADXT_GetStat */
#define ADXT_STAT_STOP 0
#define ADXT_STAT_DECINFO 1
#define ADXT_STAT_PREP 2
#define ADXT_STAT_PLAYING 3
#define ADXT_STAT_DECEND 4
#define ADXT_STAT_PLAYEND 5
#define ADXT_STAT_ERROR 6
/* ADXF_GetStat / ADXF_GetPtStat */
#define ADXF_STAT_STOP 1
#define ADXF_STAT_READING 2
#define ADXF_STAT_READEND 3
#define ADXF_STAT_ERROR 4
/* mwPlyGetStat */
#define MWE_PLY_STAT_STOP 0
#define MWE_PLY_STAT_PREP 1
#define MWE_PLY_STAT_PLAYING 2
#define MWE_PLY_STAT_PLAYEND 3
#define MWE_PLY_STAT_ERROR 4

#define ADXT_PAN_AUTO (-128)

/* ------------------------------------------------------------------------------ ADXM / setup */
void ADXM_SetCbErr(void (*fn)(void *obj, int32_t msg), int32_t obj); /* msg: char * as s32 */
void fn_80248F78(void);                      /* ADXM_WaitVsync */
void fn_80248F7C(void);                      /* ADXM_ExecMain: one main-thread server step */
void fn_80248F80(void);                      /* ADXM_Lock (SVM_Lock): blocks the CRI server */
void fn_80248F84(void);                      /* ADXM_Unlock */
int32_t fn_80249700(int32_t mode, void *prm); /* ADXM_SetupThrd: start the CRI server threads */
void fn_80249608(void);                      /* ADXM_ShutdownThrd */
void fn_80249794(int32_t *prm);              /* ADXWII_SetupDvdFs: register the disc file devices */
void fn_8022FEB0(int32_t v);                 /* stores an ADXT global (set to -1 at init; role unknown) */

/* CRI ROFS (CVM-style volume images). The Wii disc uses plain directories, so volumes are not supported:
 * mounting fails (as for a missing image) and plain paths keep working. */
void fn_8028C410(void *cfg);                 /* ROFS_Init (wrapper) */
void fn_8028B574(void);                      /* ROFS_Finish */
void fn_80229AA0(void);                      /* ADXWII_SetupRofs: add the ROFS device */
void fn_80229AB8(void);                      /* ADXWII_ShutdownRofs */
int32_t fn_80229AC4(const char *volname, const char *imgpath, void *work); /* add volume: <0 = error */
void fn_80229B9C(const char *volname);       /* delete volume */
int32_t ROFS_IsExistFile(const char *fname);

/* ------------------------------------------------------------------------------------- ADXT */
void ADXT_Init(void);
void ADXT_Finish(void);
ADXT ADXT_Create(int32_t maxnch, void *work, int32_t worksize);
int32_t ADXT_CalcWorkSize(int32_t maxnch, int32_t sj_bufsize, int32_t svrfreq);
void ADXT_Destroy(ADXT adxt);
void ADXT_DestroyAll(void);
void ADXT_StartFname(ADXT adxt, const char *fname);
void ADXT_StartFnameRange(ADXT adxt, const char *fname);   /* the game's BGM/voice start */
void ADXT_StartFnameRangeLp(ADXT adxt, const char *fname); /* same, looping the whole file */
void ADXT_StartFnameLp(ADXT adxt, const char *fname);
void ADXT_StartAfs(ADXT adxt, int32_t ptid, int32_t flid);
void fn_8022FEF4(ADXT adxt, int32_t ptid, int32_t flid);  /* ADXT_StartAfs (called by address) */
void ADXT_StartAfsLp(ADXT adxt, int32_t ptid, int32_t flid);
void ADXT_StartMem(ADXT adxt, void *adxdat, int32_t datlen);
void ADXT_StartMem2(ADXT adxt, void *adxdat, int32_t datlen);
void ADXT_Stop(ADXT adxt);
int32_t ADXT_GetStat(ADXT adxt);
void ADXT_GetTime(ADXT adxt, int32_t *ncount, int32_t *tscale);
int32_t ADXT_GetTimeSfreq(ADXT adxt);
int32_t ADXT_GetNumSmpl(ADXT adxt);
int32_t ADXT_GetSfreq(ADXT adxt);
int32_t ADXT_GetNumChan(ADXT adxt);
int32_t ADXT_GetDecNumSmpl(ADXT adxt);
void ADXT_SetOutVol(ADXT adxt, int32_t vol);                 /* 0.1 dB: 0 .. -960 */
int32_t ADXT_GetOutVol(ADXT adxt);
void ADXT_SetOutPan(ADXT adxt, int32_t ch, int32_t pan);      /* -15 .. 15, ADXT_PAN_AUTO */
int32_t ADXT_GetOutPan(ADXT adxt, int32_t ch);
void ADXT_SetOutBalance(ADXT adxt, int32_t bal);
void ADXT_Pause(ADXT adxt, int32_t sw);
int32_t ADXT_GetStatPause(ADXT adxt);
void ADXT_SetLpFlg(ADXT adxt, int32_t flg);                   /* honour the header loop points */
int32_t ADXT_GetLpCnt(ADXT adxt);
void ADXT_SetSvrFreq(ADXT adxt, int32_t freq);
void ADXT_SetDefSvrFreq(int32_t freq);
void ADXT_SetLnkSw(ADXT adxt, int32_t sw);
void ADXT_SetReloadSct(ADXT adxt, int32_t nsct);
void ADXT_SetAutoRcvr(ADXT adxt, int32_t rcvr);
int32_t ADXT_IsCompleted(ADXT adxt);
int32_t ADXT_IsReadyPlyStart(ADXT adxt);
int32_t ADXT_GetErrCode(ADXT adxt);
void ADXT_ClearErrCode(ADXT adxt);
void ADXT_ExecServer(void);
void ADXT_ExecFsSvr(void);
void ADXT_ExecHndl(ADXT adxt);
void ADXT_TermSupply(ADXT adxt);

/* ------------------------------------------------------------------------------------- ADXF */
ADXF ADXF_Open(const char *fname, void *atr);
ADXF ADXF_OpenAfs(int32_t ptid, int32_t flid);
void ADXF_Close(ADXF adxf);
void ADXF_CloseAll(void);
int32_t fn_8022B43C(ADXF adxf);              /* ADXF_IsOpened (asynchronous open finished) */
int32_t ADXF_ReadNw(ADXF adxf, int32_t nsct, void *buf);
int32_t fn_8022BEFC(ADXF adxf, int32_t nsct, void *buf); /* ADXF_ReadNw32 (buf 32-byte aligned) */
int32_t ADXF_ReadNw32(ADXF adxf, int32_t nsct, void *buf);
void ADXF_Stop(ADXF adxf);
int32_t ADXF_GetStat(ADXF adxf);
int32_t ADXF_Seek(ADXF adxf, int32_t pos, int32_t type);   /* sectors; type 0 set, 1 cur, 2 end */
int32_t ADXF_Tell(ADXF adxf);
int32_t ADXF_GetFsizeSct(ADXF adxf);
int32_t ADXF_GetFsizeByte(ADXF adxf);
int32_t ADXF_GetNumReqSct(ADXF adxf, int32_t *seekpos);
int32_t ADXF_GetNumReadSct(ADXF adxf);
int32_t ADXF_LoadPartitionNw(int32_t ptid, const char *fname, void *dir, void *ptinfo);
int32_t ADXF_LoadPartition(int32_t ptid, const char *fname, void *dir, void *ptinfo);
int32_t ADXF_LoadPartitionFromAfsNw(int32_t set_ptid, int32_t rd_ptid, int32_t rd_flid, void *ptinfo);
int32_t ADXF_GetPtStat(int32_t ptid);
int32_t ADXF_GetPtinfoSize(int32_t ptid);   /* files in the partition (this implementation) */
void ADXF_StopPtLd(void);
int32_t ADXF_GetFnameRange(int32_t ptid, int32_t flid, char *fname, int32_t *ofst, int32_t *fnsct);
int32_t ADXF_GetFnameRangeEx(int32_t ptid, int32_t flid, char *fname, void **dir, int32_t *ofst, int32_t *fnsct);

/* ------------------------------------------------------------------------------------ Sofdec */
#ifndef CRI_MWSFD_H
typedef struct MWSFD_CRPRM {
    int32_t mode;          /* file type (MWSFD_HDRINF.mode) */
    int32_t max_bps;
    int32_t max_width;
    int32_t max_height;
    int32_t nfrm_pool_wk;
    int32_t nsec;
    void *work;            /* work area from mwPlyCalcWorkCprmSfd (unused by this implementation) */
    int32_t wksize;
    int32_t compo;
    int32_t buffmt;
    int32_t x28, x2C;
    int32_t *x30;
    int32_t x34, x38;
    float x3C;
    int32_t x40, x44, x48;
} MWSFD_CRPRM;

typedef struct MWSFD_INIT_PRM {
    float vfreq;
    int32_t x04;
    int32_t nfrm_pool;
    int32_t x0C, x10, x14, x18, x1C;
} MWSFD_INIT_PRM;

typedef struct MWSFD_HDRINF {
    int32_t valid;
    int32_t mode;          /* 1 video+audio, 2 audio only, 3 video only (0 = not an SFD) */
    int32_t width;
    int32_t height;
    int32_t picrate;       /* frames per 1000 s */
    int32_t maxfrm;
    int32_t fxtype;
    int32_t numelem_vid;
    int32_t numelem_aud;
    int32_t afreq;
    int32_t ach;
    int32_t x2C, x30, x34, x38, x3C;
    uint64_t x40;
} MWSFD_HDRINF;

typedef struct MWS_FRM {
    void *bufadr;          /* non-NULL when a frame is held (opaque; pass the MWS_FRM to fn_80255344) */
    int32_t fmt;
    int32_t width;
    int32_t height;
    int32_t x10, x14;
    int32_t pstruct;
    int32_t fps;           /* frames per 1000 s */
    int32_t time;          /* time / tunit seconds */
    int32_t x24;
    int32_t tunit;
    int32_t frmno;
    int32_t tblsrc;
    int32_t x34, x38, x3C;
    void *usrdat;
    int32_t usrlen;
    int32_t ftype;
    int32_t x4C, x50, x54, x58, x5C, x60, x64;
    int32_t ext[14];
    int32_t xA0, xA4;
} MWS_FRM;
#endif

void mwPlyInitSfdFx(MWSFD_INIT_PRM *iprm);
void mwPlyFinishSfdFx(void);
void fn_80253774(int32_t v);                 /* SFD_SetCond(0, 0x3D, v) */
int32_t fn_80253784(void);                   /* SFD_GetCond(0, 0x3D) */
int32_t mwPlyCalcWorkCprmSfd(MWSFD_CRPRM *cprm);
void fn_80251710(void (*mallocfn)(void *obj, void *size), void (*freefn)(void *obj, void *ptr), void *obj);
MWPLY fn_80250A2C(MWSFD_CRPRM *cprm);        /* mwPlyCreateSfd */
MWPLY mwPlyCreateSfd(MWSFD_CRPRM *cprm);
void mwSfdDestroy(MWPLY ply);
void mwPlyDestroy(MWPLY ply);
void mwPlyStartFname(MWPLY ply, const char *fname);
void mwPlyStartFnameLp(MWPLY ply, const char *fname);
void mwPlyStartAfs(MWPLY ply, int32_t ptid, int32_t flid);
void fn_8024DB5C(MWPLY ply, int32_t ptid, int32_t flid); /* mwPlyStartAfsLp */
void fn_80252708(MWPLY ply, void *addr, int32_t size);  /* mwPlyStartMem */
void mwPlyEntryFname(MWPLY ply, const char *fname);
void mwPlyEntryAfs(MWPLY ply, int32_t ptid, int32_t flid);
void mwPlyStartSeamless(MWPLY ply);
void mwPlyReleaseSeamless(MWPLY ply);
void mwPlySetLpFlg(MWPLY ply, int32_t sw);
void mwPlyStop(MWPLY ply);
void fn_80252AF8(MWPLY ply);                 /* mwPlyRequestStop */
int32_t mwPlyGetStat(MWPLY ply);
int32_t fn_80253370(MWPLY ply);              /* mwPlyGetStat with the seamless-entry adjustment */
void mwPlyPause(MWPLY ply, int32_t sw);
void mwPlyGetTime(MWPLY ply, int32_t *ncount, int32_t *tscale);
void mwPlySetOutVol(MWPLY ply, int32_t vol);
int32_t mwPlyGetOutVol(MWPLY ply);
void mwPlySetAudioCh(MWPLY ply, int32_t ch);
void mwPlySetVideoCh(MWPLY ply, int32_t ch);
void fn_802551EC(MWPLY ply, int32_t ch);     /* AHX audio channel (treated as the ADX channel) */
void fn_80254798(MWPLY ply, int32_t ch);     /* sub-stream audio channel (treated as the ADX channel) */
void fn_802536D4(MWPLY ply, float nsec);     /* input buffering (flow limit) in seconds: no-op */
void fn_80255130(MWPLY ply, void *work, int32_t wksize, int32_t ch); /* attach AHX decoder: no-op */
void fn_802551AC(MWPLY ply);                 /* detach AHX: no-op */
int32_t fn_802551E0(void);                   /* AHX work size (0x2CEA0) */
void mwPlyGetHdrInf(const void *buf, int32_t bsize, MWSFD_HDRINF *hdrinf);
void mwPlyGetPlayingHdrInf(MWPLY ply, MWSFD_HDRINF *hdrinf);
void mwPlyGetCurFrm(MWPLY ply, MWS_FRM *frm);
void mwPlyRelCurFrm(MWPLY ply);
void MWSFSFX_SetOutBufSize(MWPLY ply, int32_t pitch, int32_t height);
void fn_80255344(MWPLY ply, MWS_FRM *frm, void *outbuf); /* convert the held frame (GX RGBA8 tiles) */
void fn_8024D4C4(void);                      /* mwPly vsync wait (ADXM_WaitVsync) */
int32_t mwPlyGetNumTotalFrm(MWPLY ply);      /* frames decoded so far */

#ifdef __cplusplus
}
#endif

#endif
