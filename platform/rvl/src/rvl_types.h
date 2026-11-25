/* Wii SDK structures the game allocates, embeds or reads, laid out exactly as
 * the game sees them (decomp include/revolution headers compiled with mwcc /
 * clang -malign-double, ILP32).
 *
 * The platform TUs are NOT compiled with -malign-double: glibc structs such as
 * struct stat would change layout. Instead every 8-byte member that the PPC
 * EABI aligns to 8 is marked SWV_A8 here, and layout_check.c (compiled with
 * -malign-double against the decomp headers) asserts the same offsets. */
#ifndef SWV_RVL_TYPES_H
#define SWV_RVL_TYPES_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#define SWV_A8 alignas(8)
#define SWV_SASSERT static_assert
extern "C" {
#else
#define SWV_A8 _Alignas(8)
#define SWV_SASSERT _Static_assert
#endif

typedef int8_t s8;
typedef uint8_t u8;
typedef int16_t s16;
typedef uint16_t u16;
typedef int32_t s32;
typedef uint32_t u32;
typedef int64_t s64;
typedef uint64_t u64;
typedef float f32;
typedef double f64;
typedef int BOOL;

typedef s64 OSTime;
typedef u32 OSTick;
typedef s32 OSPriority;

SWV_SASSERT(sizeof(void *) == 4, "platform/rvl must be built ILP32 (i686)");

/* ---- OS ---------------------------------------------------------------- */
typedef struct OSThread OSThread;
typedef struct OSMutex OSMutex;

typedef struct OSThreadQueue {
    OSThread *head;
    OSThread *tail;
} OSThreadQueue;
typedef OSThreadQueue OSCond;

typedef struct OSMutexQueue {
    OSMutex *head;
    OSMutex *tail;
} OSMutexQueue;

/* OSContext is opaque to the PC layer except for two words of gpr[]: we keep
 * a magic and the host-side record pointer there (see os_sched.cpp). */
typedef struct OSContext {
    SWV_A8 u32 gpr[32];
    u8 rest[0x2C8 - 0x80];
} OSContext;

struct OSThread {
    OSContext context;          /* 0x000 */
    u16 state;                  /* 0x2C8 */
    u16 attr;                   /* 0x2CA */
    s32 suspend;                /* 0x2CC */
    s32 priority;               /* 0x2D0 */
    s32 base;                   /* 0x2D4 */
    void *val;                  /* 0x2D8 */
    OSThreadQueue *queue;       /* 0x2DC */
    OSThread *next;             /* 0x2E0 */
    OSThread *prev;             /* 0x2E4 */
    OSThreadQueue joinQueue;    /* 0x2E8 */
    OSMutex *mutex;             /* 0x2F0 */
    OSMutexQueue mutexQueue;    /* 0x2F4 */
    OSThread *nextActive;       /* 0x2FC */
    OSThread *prevActive;       /* 0x300 */
    void *stackBegin;           /* 0x304 */
    void *stackEnd;             /* 0x308 */
    s32 error;                  /* 0x30C */
    void *specific[2];          /* 0x310 */
};

struct OSMutex {
    OSThreadQueue queue;        /* 0x00 */
    OSThread *thread;           /* 0x08 */
    s32 count;                  /* 0x0C */
    OSMutex *next;              /* 0x10 */
    OSMutex *prev;              /* 0x14 */
};

typedef void *OSMessage;
typedef struct OSMessageQueue {
    OSThreadQueue sendQueue;    /* 0x00 */
    OSThreadQueue recvQueue;    /* 0x08 */
    OSMessage *buffer;          /* 0x10 */
    s32 capacity;               /* 0x14 */
    s32 front;                  /* 0x18 */
    s32 size;                   /* 0x1C */
} OSMessageQueue;

typedef struct OSAlarm OSAlarm;
typedef void (*OSAlarmHandler)(OSAlarm *alarm, OSContext *context);
struct OSAlarm {
    OSAlarmHandler handler;     /* 0x00 */
    u32 tag;                    /* 0x04 */
    SWV_A8 s64 fire;            /* 0x08 */
    OSAlarm *prev;              /* 0x10 */
    OSAlarm *next;              /* 0x14 */
    SWV_A8 s64 period;          /* 0x18 */
    SWV_A8 s64 start;           /* 0x20 */
    void *userData;             /* 0x28 */
};

typedef struct OSCalendarTime {
    int sec, min, hour, mday, mon, year, wday, yday, msec, usec;
} OSCalendarTime;

/* OSFontHeader (IPL font), what OSInitFont fills in. */
typedef struct OSFontHeader {
    u16 fontType;               /* 0x00 */
    u16 firstChar;              /* 0x02 */
    u16 lastChar;               /* 0x04 */
    u16 invalChar;              /* 0x06 */
    u16 ascent;                 /* 0x08 */
    u16 descent;                /* 0x0A */
    u16 width;                  /* 0x0C */
    u16 leading;                /* 0x0E */
    u16 cellWidth;              /* 0x10 */
    u16 cellHeight;             /* 0x12 */
    u32 sheetSize;              /* 0x14 */
    u16 sheetFormat;            /* 0x18 */
    u16 sheetColumn;            /* 0x1A */
    u16 sheetRow;               /* 0x1C */
    u16 sheetWidth;             /* 0x1E */
    u16 sheetHeight;            /* 0x20 */
    u16 widthTable;             /* 0x22 */
    u32 sheetImage;             /* 0x24 */
    u32 sheetFullSize;          /* 0x28 */
    u8 c0, c1, c2, c3;          /* 0x2C */
} OSFontHeader;

SWV_SASSERT(sizeof(OSContext) == 0x2C8, "OSContext");
SWV_SASSERT(sizeof(OSThread) == 0x318, "OSThread");
SWV_SASSERT(offsetof(OSThread, state) == 0x2C8, "OSThread.state");
SWV_SASSERT(offsetof(OSThread, priority) == 0x2D0, "OSThread.priority");
SWV_SASSERT(offsetof(OSThread, joinQueue) == 0x2E8, "OSThread.joinQueue");
SWV_SASSERT(offsetof(OSThread, nextActive) == 0x2FC, "OSThread.nextActive");
SWV_SASSERT(offsetof(OSThread, specific) == 0x310, "OSThread.specific");
SWV_SASSERT(sizeof(OSMutex) == 0x18, "OSMutex");
SWV_SASSERT(sizeof(OSThreadQueue) == 0x8, "OSThreadQueue");
SWV_SASSERT(sizeof(OSMessageQueue) == 0x20, "OSMessageQueue");
SWV_SASSERT(sizeof(OSAlarm) == 0x30, "OSAlarm");
SWV_SASSERT(offsetof(OSAlarm, fire) == 0x08, "OSAlarm.fire");
SWV_SASSERT(offsetof(OSAlarm, period) == 0x18, "OSAlarm.period");
SWV_SASSERT(offsetof(OSAlarm, start) == 0x20, "OSAlarm.start");
SWV_SASSERT(offsetof(OSAlarm, userData) == 0x28, "OSAlarm.userData");
SWV_SASSERT(sizeof(OSFontHeader) == 0x30, "OSFontHeader");

/* ---- DVD --------------------------------------------------------------- */
typedef struct DVDDiskID {
    char gameName[4];
    char company[2];
    u8 diskNumber;
    u8 gameVersion;
    u8 streaming;
    u8 streamingBufSize;
    u8 padding[14];
    u32 rvlMagic;
    u32 gcMagic;
} DVDDiskID;

typedef struct DVDCommandBlock DVDCommandBlock;
typedef void (*DVDCBCallback)(s32 result, DVDCommandBlock *block);
struct DVDCommandBlock {
    DVDCommandBlock *next;      /* 0x00 */
    DVDCommandBlock *prev;      /* 0x04 */
    u32 command;                /* 0x08 */
    s32 state;                  /* 0x0C */
    u32 offset;                 /* 0x10 */
    u32 length;                 /* 0x14 */
    void *addr;                 /* 0x18 */
    u32 currTransferSize;       /* 0x1C */
    u32 transferredSize;        /* 0x20 */
    DVDDiskID *id;              /* 0x24 */
    DVDCBCallback callback;     /* 0x28 */
    void *userData;             /* 0x2C */
};

typedef struct DVDFileInfo DVDFileInfo;
typedef void (*DVDCallback)(s32 result, DVDFileInfo *fileInfo);
struct DVDFileInfo {
    DVDCommandBlock cb;         /* 0x00 */
    u32 startAddr;              /* 0x30: entry number on PC */
    u32 length;                 /* 0x34: file size */
    DVDCallback callback;       /* 0x38 */
};

typedef struct DVDDir {
    u32 entryNum;
    u32 location;
    u32 next;
} DVDDir;

typedef struct DVDDirEntry {
    u32 entryNum;
    BOOL isDir;
    char *name;
} DVDDirEntry;

SWV_SASSERT(sizeof(DVDDiskID) == 0x20, "DVDDiskID");
SWV_SASSERT(sizeof(DVDCommandBlock) == 0x30, "DVDCommandBlock");
SWV_SASSERT(sizeof(DVDFileInfo) == 0x3C, "DVDFileInfo (game layout, not aurora's 0x40)");
SWV_SASSERT(offsetof(DVDFileInfo, length) == 0x34, "DVDFileInfo.length (IzfsFile reads +0x34)");

#define DVD_STATE_FATAL_ERROR   -1
#define DVD_STATE_END           0
#define DVD_STATE_BUSY          1
#define DVD_STATE_WAITING       2
#define DVD_STATE_CANCELED      10
#define DVD_RESULT_FATAL_ERROR  -1
#define DVD_RESULT_CANCELED     -3

/* ---- NAND -------------------------------------------------------------- */
#define NAND_MAX_PATH 64
typedef struct NANDFileInfo {
    s32 fileDescriptor;
    s32 origFd;
    char origPath[NAND_MAX_PATH];
    char tmpPath[NAND_MAX_PATH];
    u8 accType;
    u8 stage;
    u8 mark;
} NANDFileInfo;

typedef struct NANDStatus {
    u32 ownerId;
    u16 groupId;
    u8 attribute;
    u8 permission;
} NANDStatus;

typedef struct NANDCommandBlock NANDCommandBlock;
typedef void (*NANDCallback)(s32 result, NANDCommandBlock *block);
struct NANDCommandBlock {
    void *userData;             /* 0x00 */
    NANDCallback callback;      /* 0x04 */
    u8 rest[0xBC - 8];          /* the SDK's private state; not touched on PC */
};

typedef struct NANDBanner {
    u32 signature;
    u32 flag;
    u16 iconSpeed;
    u8 reserved[22];
    u16 comment[2][32];
    u8 bannerTexture[192 * 64 * 2];
    u8 iconTexture[8][48 * 48 * 2];
} NANDBanner;

SWV_SASSERT(sizeof(NANDFileInfo) == 0x8C, "NANDFileInfo");
SWV_SASSERT(sizeof(NANDStatus) == 0x8, "NANDStatus");
SWV_SASSERT(sizeof(NANDBanner) == 0xF0A0, "NANDBanner");

#define NAND_RESULT_OK            0
#define NAND_RESULT_ACCESS       -1
#define NAND_RESULT_ALLOC_FAILED -2
#define NAND_RESULT_BUSY         -3
#define NAND_RESULT_CORRUPT      -4
#define NAND_RESULT_ECC_CRIT     -5
#define NAND_RESULT_EXISTS       -6
#define NAND_RESULT_INVALID      -8
#define NAND_RESULT_MAXBLOCKS    -9
#define NAND_RESULT_MAXFD        -10
#define NAND_RESULT_MAXFILES     -11
#define NAND_RESULT_NOEXISTS     -12
#define NAND_RESULT_NOTEMPTY     -13
#define NAND_RESULT_OPENFD       -14
#define NAND_RESULT_AUTHENTICATION -15
#define NAND_RESULT_MAXDEPTH     -16
#define NAND_RESULT_UNKNOWN      -64
#define NAND_RESULT_FATAL_ERROR  -128

#ifdef __cplusplus
}
#endif
#endif
