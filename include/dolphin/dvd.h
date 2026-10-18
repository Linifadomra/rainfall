/**
 * @file dvd.h
 * @brief Interface with the console's input disk
 *
 * @todo Document all functions
 * @todo Move relevant declarations into dedicated dvd.c
 *
 * On the original console, this interacted directly with
 * the currently running disk. On PC, these instead redirect
 * directly to the filesystem or are stubbed entirely.
 */
#ifndef PC_DOLPHIN_DVD_H
#define PC_DOLPHIN_DVD_H

#include <dolphin/types.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @name DVD operation results
 * @{
 */

#define DVD_RESULT_GOOD        0   /**< Success! */
#define DVD_RESULT_FATAL_ERROR -1  /**< Something went very wrong */
#define DVD_RESULT_IGNORED     -2  /**< Operation was ignored */
#define DVD_RESULT_CANCELED    -6  /**< Operation was cancelled */

/** @} */

/**
 * @name DVD states
 * @brief Tells game code what the DVD system is doing
 * @{
 */

#define DVD_STATE_FATAL_ERROR   -1
#define DVD_STATE_END            0  /**< Operation complete */
#define DVD_STATE_BUSY           1  /**< Currently working */
#define DVD_STATE_WAITING        2
#define DVD_STATE_COVER_CLOSED   3
#define DVD_STATE_NO_DISK        4
#define DVD_STATE_COVER_OPEN     5
#define DVD_STATE_WRONG_DISK     6
#define DVD_STATE_MOTOR_STOPPED  7
#define DVD_STATE_PAUSING        8
#define DVD_STATE_IGNORED        9
#define DVD_STATE_CANCELED       10
#define DVD_STATE_RETRY          11

#define DVD_MIN_TRANSFER_SIZE    32

/** @} */

/**
 * @defgroup dvd_structs DVD Structures
 * @{
 */
 
/**
 * @brief Information about the running game disc.
 */
typedef struct DVDDiskID {
    char gameName[4];    /**< e.g., "GZ2E" for Zelda TP USA */
    char company[2];     /**< e.g., "01" for Nintendo */
    u8 diskNumber;
    u8 gameVersion;
    u8 streaming;
    u8 streamingBufSize;
    u8 padding[22];
} DVDDiskID;

typedef struct DVDCommandBlock DVDCommandBlock;
typedef void (*DVDCBCallback)(s32 result, DVDCommandBlock* block);
typedef void (*DVDLowCallback)(u32);

struct DVDCommandBlock {
    DVDCommandBlock* next;
    DVDCommandBlock* prev;
    u32 command;
    s32 state;
    u32 offset;
    u32 length;
    void* addr;
    u32 currTransferSize;
    u32 transferredSize;
    DVDDiskID* id;
    DVDCBCallback callback;
    void* userData;
};

typedef struct DVDFileInfo DVDFileInfo;
typedef void (*DVDCallback)(s32 result, DVDFileInfo* fileInfo);

struct DVDFileInfo {
    DVDCommandBlock cb;
    u32 startAddr;
    u32 length;
    DVDCallback callback;

    FILE* pcFileHandle;
};

typedef struct {
    u32 entryNum;
    u32 location;
    u32 next;
} DVDDir;

typedef struct {
    u32 entryNum;
    BOOL isDir;
    char* name;
} DVDDirEntry;

typedef struct DVDBB1 {
  u32 appLoaderLength;
  void* appLoaderFunc1;
  void* appLoaderFunc2;
  void* appLoaderFunc3;
} DVDBB1;

typedef struct DVDBB2 {
    u32 bootFilePosition;
    u32 FSTPosition;
    u32 FSTLength;
    u32 FSTMaxLength;
    void* FSTAddress;
    u32 userPosition;
    u32 userLength;
    u32 padding0;
} DVDBB2;

typedef struct DVDDriveInfo {
    u16 revisionLevel;
    u16 deviceCode;
    u32 releaseDate;
    u8 padding[24];
} DVDDriveInfo;

/** @} */

/**
 * @defgroup dvd_structs DVD Structures
 * @{
 */

// Initialize the DVD system
void DVDInit(void);

void DVDSetRoot(const char* rootPath);
void DVDSetPreferredRoot(const char* rootPath);

BOOL DVDOpen(const char* fileName, DVDFileInfo* fileInfo);

BOOL DVDFastOpen(s32 entrynum, DVDFileInfo* fileInfo);

BOOL DVDClose(DVDFileInfo* fileInfo);

s32 DVDReadPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset, s32 prio);

// Forwards to DVDReadPrio with prio set to 2
s32 DVDRead(DVDFileInfo* fileInfo, void* buffer, s32 length, s32 offset);

// Read data asynchronously (on PC, this is actually synchronous)
// The callback is called when complete
BOOL DVDReadAsyncPrio(DVDFileInfo* fileInfo, void* addr, s32 length, s32 offset,
                      DVDCallback callback, s32 prio);

s32 DVDSeekPrio(DVDFileInfo* fileInfo, s32 offset, s32 prio);
int DVDSeekAsyncPrio(DVDFileInfo* fileInfo, s32 offset, DVDCallback callback, s32 prio);

s32 DVDGetFileInfoStatus(const DVDFileInfo* fileInfo);
s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block);

s32 DVDGetTransferredSize(DVDFileInfo* fileinfo);

s32 DVDConvertPathToEntrynum(const char* pathPtr);

BOOL DVDOpenDir(const char* dirName, DVDDir* dir);
BOOL DVDFastOpenDir(s32 entrynum, DVDDir* dir);
int DVDReadDir(DVDDir* dir, DVDDirEntry* dirent);
int DVDCloseDir(DVDDir* dir);
void DVDRewindDir(DVDDir* dir);
BOOL DVDChangeDir(const char* dirName);
BOOL DVDGetCurrentDir(char* path, u32 maxlen);

void* DVDGetFSTLocation(void);

DVDDiskID* DVDGetCurrentDiskID(void);

// Drive status functions (mostly stubs on PC)
s32 DVDGetDriveStatus(void);
void DVDReset(void);
int DVDResetRequired(void);
BOOL DVDSetAutoInvalidation(BOOL autoInval);
void DVDPause(void);
void DVDResume(void);
int DVDSetAutoFatalMessaging(BOOL enable);
BOOL DVDCheckDisk(void);
BOOL DVDCheckDiskAsync(DVDCommandBlock* block, DVDCBCallback callback);

int DVDCancelAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDCancel(volatile DVDCommandBlock* block);
int DVDCancelAllAsync(DVDCBCallback callback);
s32 DVDCancelAll(void);

int DVDCompareDiskID(const DVDDiskID* id1, const DVDDiskID* id2);
DVDDiskID* DVDGenerateDiskID(DVDDiskID* id, const char* game, const char* company,
                             u8 diskNum, u8 version);

BOOL DVDLowRead(void* addr, u32 length, u32 offset, DVDLowCallback callback);
BOOL DVDLowSeek(u32 offset, DVDLowCallback callback);

// Streaming functions (stubs on PC - audio streaming from DVD)
int DVDPrepareStreamAbsAsync(DVDCommandBlock* block, u32 length, u32 offset,
                             DVDCBCallback callback);
s32 DVDPrepareStream(DVDFileInfo* fileInfo, u32 length, u32 offset);
BOOL DVDPrepareStreamAsync(DVDFileInfo* fileInfo, u32 length, u32 offset,
                           DVDCallback callback);
int DVDCancelStreamAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDCancelStream(DVDCommandBlock* block);
int DVDStopStreamAtEndAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDStopStreamAtEnd(DVDCommandBlock* block);
int DVDGetStreamErrorStatusAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDGetStreamErrorStatus(DVDCommandBlock* block);
int DVDGetStreamPlayAddrAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDGetStreamPlayAddr(DVDCommandBlock* block);
int DVDGetStreamStartAddrAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDGetStreamStartAddr(DVDCommandBlock* block);
int DVDGetStreamLengthAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDGetStreamLength(DVDCommandBlock* block);

int DVDChangeDiskAsyncForBS(DVDCommandBlock* block, DVDCBCallback callback);
int DVDChangeDiskAsync(DVDCommandBlock* block, DVDDiskID* id, DVDCBCallback callback);
s32 DVDChangeDisk(DVDCommandBlock* block, DVDDiskID* id);

int DVDStopMotorAsync(DVDCommandBlock* block, DVDCBCallback callback);
s32 DVDStopMotor(DVDCommandBlock* block);

int DVDInquiryAsync(DVDCommandBlock* block, DVDDriveInfo* info, DVDCBCallback callback);
s32 DVDInquiry(DVDCommandBlock* block, DVDDriveInfo* info);

int DVDReadAbsAsyncPrio(DVDCommandBlock* block, void* addr, s32 length, s32 offset,
                        DVDCBCallback callback, s32 prio);
int DVDSeekAbsAsyncPrio(DVDCommandBlock* block, s32 offset, DVDCBCallback callback,
                        s32 prio);
int DVDReadAbsAsyncForBS(DVDCommandBlock* block, void* addr, s32 length, s32 offset,
                         DVDCBCallback callback);
int DVDReadDiskID(DVDCommandBlock* block, DVDDiskID* diskID, DVDCBCallback callback);

#define DVDReadAsync(fileInfo, addr, length, offset, callback) \
    DVDReadAsyncPrio((fileInfo), (addr), (length), (offset), (callback), 2)

BOOL DVDLowWaitCoverClose(DVDLowCallback callback);
BOOL DVDLowReadDiskID(DVDDiskID* diskID, DVDLowCallback callback);
BOOL DVDLowStopMotor(DVDLowCallback callback);
BOOL DVDLowRequestError(DVDLowCallback callback);
BOOL DVDLowInquiry(DVDDriveInfo* info, DVDLowCallback callback);
BOOL DVDLowAudioStream(u32 subcmd, u32 length, u32 offset, DVDLowCallback callback);
BOOL DVDLowRequestAudioStatus(u32 subcmd, DVDLowCallback callback);
BOOL DVDLowAudioBufferConfig(BOOL enable, u32 size, DVDLowCallback callback);
void DVDLowReset(void);
DVDLowCallback DVDLowSetResetCoverCallback(DVDLowCallback callback);
BOOL DVDLowBreak(void);
u32 DVDLowGetCoverStatus(void);

void DVDDumpWaitingQueue(void);

/** @} */

#ifdef __cplusplus
}
#endif

#endif
