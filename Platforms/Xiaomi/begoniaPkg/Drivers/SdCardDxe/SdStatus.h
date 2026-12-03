// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef BEGONIA_SD_STATUS_H
#define BEGONIA_SD_STATUS_H
#include <Uefi.h>
#define BEGONIA_SD_STATUS_GUID {0x14b81d87,0x5bf8,0x4e29,{0x91,0x3e,0x4b,0xa7,0xb3,0x32,0x07,0x01}}
typedef struct {
  UINT32 Revision;
  CONST CHAR16 *Stage;
  EFI_STATUS Status;
  UINT32 LastCommand;
  UINT32 Interrupts;
  UINT32 Response;
  UINT32 ClockHz;
  UINT64 Blocks;
} BEGONIA_SD_STATUS;
EFI_STATUS SdPowerOn (VOID);
#endif
