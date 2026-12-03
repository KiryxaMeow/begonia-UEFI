// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef BEGONIA_BOOT_MEMORY_H
#define BEGONIA_BOOT_MEMORY_H
#include <Base.h>

// One page in the unused gap between the SEC stack and FD. Written before
// PlatformAssemblyInitialize clobbers the Linux boot protocol's x0.
#define BEGONIA_HANDOFF_ADDRESS  0x40040000ULL
#define BEGONIA_HANDOFF_MAGIC    0x38475242U
#define BEGONIA_FDT_MAX_SIZE     0x200000U
#define BEGONIA_EXTRA_RAM_BASE   0x43E80000ULL
// User-requested cap: first 2 GiB of DRAM, starting at physical 0x40000000.
#define BEGONIA_EXTRA_RAM_LIMIT  0xC0000000ULL
#define BEGONIA_MAX_RAM_RANGES   80

typedef struct { UINT64 Base; UINT64 End; } BEGONIA_RAM_RANGE;
typedef struct {
  UINT32 Magic;
  UINT32 Status;
  UINT64 Dtb;
  UINT64 AddedBytes;
  UINT32 RangeCount;
  UINT32 Reserved;
  BEGONIA_RAM_RANGE Ranges[BEGONIA_MAX_RAM_RANGES];
} BEGONIA_BOOT_HANDOFF;
enum {
  BegoniaRamNoHandoff = 0,
  BegoniaRamExpanded,
  BegoniaRamBadPointer,
  BegoniaRamBadFdt,
  BegoniaRamNotLive,
  BegoniaRamBadLayout,
  BegoniaRamTooManyRanges,
  BegoniaRamNoExtra
};

// No allocation or hardware access; outputs are usable only on Expanded.
UINT32 BegoniaParseBootMemory (
  CONST VOID *Fdt, UINTN Available, UINT64 Physical,
  UINT64 FrameBase, UINT64 FrameSize,
  BEGONIA_RAM_RANGE *Output, UINTN *Count);
#endif
