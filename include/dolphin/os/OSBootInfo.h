#ifndef _DOLPHIN_OSBOOTINFO
#define _DOLPHIN_OSBOOTINFO

#include "dolphin/dvd/DVDPriv.h"
#include "dolphin/types.h"

typedef struct OSBootInfo {
    u32 DVDGameCode;        // 0x00
    u32 DVDCompanyCode;     // 0x04
    u8 diskNumber;          // 0x06
    u8 diskVersion;         // 0x07
    u8 streaming;           // 0x08
    u8 streamBufferSize;    // 0x09
    u8 pad[14];             // 0x0A-0x17
    u32 memorySize;         // 0x18 - main memory size (24MB or 48MB)
    u32 consoleType;        // 0x1C
    void* arenaLo;          // 0x20
    void* arenaHi;          // 0x24
    void* FSTLocation;      // 0x28
    u32 FSTMaxLength;       // 0x2C
} OSBootInfo;

typedef struct {
  BOOL valid;
  u32 restartCode;
  u32 bootDol;
  void* regionStart;
  void* regionEnd;
  BOOL argsUseDefault;
  void* argsAddr; // valid only when argsUseDefault = FALSE

} OSExecParams;

typedef struct BI2Debug {
  s32 debugMonSize;  // 0x0
  s32 simMemSize;    // 0x4
  u32 argOffset;     // 0x8
  u32 debugFlag;     // 0xC
  int trackLocation; // 0x10
  int trackSize;     // 0x14
  u32 countryCode;   // 0x18
  u8 unk[8];         // 0x1C
  u32 padSpec;       // 0x24
} BI2Debug;

// Magic number defines.
#define OS_BOOTINFO_MAGIC 0x0D15EA5E
#define OS_BOOTINFO_MAGIC_JTAG 0xE5207C22
#define OS_DVD_MAGIC_NINTENDO 0xC2339F3D
#define OS_THREAD_STACK_MAGIC 0xDEADBABE

#define OS_BOOTROM_ADDR ((void*)0x81300000)

// Access to boot info at fixed address
#define OS_BOOT_INFO ((OSBootInfo*)0x80000000)

#endif // _DOLPHIN_OSBOOTINFO
