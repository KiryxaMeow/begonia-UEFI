// SPDX-License-Identifier: BSD-2-Clause-Patent
// Read-only MT6785 MSDC1 bring-up. Register sources are listed in SOURCES.md.
#include "SdStatus.h"
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/DebugLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>

#define MSDC 0x11240000U
#define TOP  0x11e10000U
#define GPIO 0x10005000U
#define PAD  0x11c20000U
#define INFRA 0x10001000U
#define CFG 0x00
#define INT 0x0c
#define FIFO 0x14
#define CMD_READY BIT8
#define CMD_TIMEOUT BIT9
#define CMD_CRC BIT10
#define DATA_DONE BIT12
#define DATA_TIMEOUT BIT14
#define DATA_CRC BIT15
#define ERRORS (CMD_TIMEOUT | CMD_CRC | DATA_TIMEOUT | DATA_CRC)
#define R1_ERRORS 0xfdffe008U

STATIC EFI_GUID mSdStatusGuid = BEGONIA_SD_STATUS_GUID;
STATIC BEGONIA_SD_STATUS mStatus = {1, L"not started", EFI_NOT_READY, 0, 0, 0, 0, 0};
STATIC EFI_BLOCK_IO_MEDIA mMedia = {.MediaId = 1, .RemovableMedia = TRUE,
  .ReadOnly = TRUE, .BlockSize = 512, .IoAlign = 1};
STATIC BOOLEAN mReading;
STATIC struct {
  VENDOR_DEVICE_PATH Host;
  SD_DEVICE_PATH Card;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof (VENDOR_DEVICE_PATH), 0}},
   {0x3d77b420,0x9ae9,0x4a5e,{0x88,0xeb,0x67,0xb0,0x0c,0x4e,0xd7,0x01}}},
  {{MESSAGING_DEVICE_PATH, MSG_SD_DP, {sizeof (SD_DEVICE_PATH), 0}}, 0},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {4, 0}}
};

STATIC UINT32 Read (UINTN Reg) { return MmioRead32 (MSDC + Reg); }
STATIC VOID Write (UINTN Reg, UINT32 Value) { MmioWrite32 (MSDC + Reg, Value); }
STATIC EFI_STATUS Wait (UINTN Reg, UINT32 Mask, UINT32 Expected)
{
  UINTN Retry;
  for (Retry = 0; Retry < 10000; Retry++) {
    if ((Read (Reg) & Mask) == Expected) return EFI_SUCCESS;
    MicroSecondDelay (10);
  }
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS ClearFifo (VOID)
{
  Write (FIFO, Read (FIFO) | BIT31);
  return Wait (FIFO, BIT31, 0);
}

STATIC EFI_STATUS SetClock (UINT32 Div)
{
  EFI_STATUS Status;
  // Only the MSDC1 source gate is changed; UFS and other clocks are untouched.
  MmioWrite32 (INFRA + 0x88, BIT16);
  Write (CFG, (Read (CFG) & ~(BIT1 | (3U << 20) | BIT22 | (0xfffU << 8))) | (Div << 8));
  MmioWrite32 (INFRA + 0x8c, BIT16);
  Status = Wait (CFG, BIT7, BIT7);
  if (!EFI_ERROR (Status)) {
    Write (CFG, Read (CFG) | BIT1);
    mStatus.ClockHz = 26000000U / (4 * Div);
  }
  return Status;
}

STATIC EFI_STATUS Command (UINT32 Number, UINT32 Argument, UINT32 ResponseType, BOOLEAN Data)
{
  EFI_STATUS Status;
  UINT32 Flags;
  UINTN Retry;
  mStatus.LastCommand = Number;
  mStatus.Response = 0;
  mStatus.Interrupts = 0;
  Status = Wait (0x3c, BIT0 | BIT1, 0);
  if (EFI_ERROR (Status)) return Status;
  if (Data) {
    Status = ClearFifo ();
    if (EFI_ERROR (Status)) return Status;
    Write (0x50, 1);
  }
  Write (INT, MAX_UINT32);
  Write (0x38, Argument);
  Write (0x34, Number | (((ResponseType == 6 || ResponseType == 8) ? 1 : ResponseType) << 7) |
         (Data ? BIT11 | (512U << 16) : 0));
  for (Retry = 0; Retry < 10000; Retry++) {
    Flags = Read (INT);
    mStatus.Interrupts = Flags;
    // Errors take priority even if the ready bit is also asserted.
    if (Flags & (CMD_TIMEOUT | CMD_CRC)) {
      Write (INT, Flags & (CMD_READY | CMD_TIMEOUT | CMD_CRC));
      return (Flags & CMD_TIMEOUT) ? EFI_TIMEOUT : EFI_CRC_ERROR;
    }
    if (Flags & CMD_READY) {
      Write (INT, CMD_READY);
      mStatus.Response = Read (0x40);
      if ((ResponseType == 1 || ResponseType == 7) && (mStatus.Response & R1_ERRORS) != 0) return EFI_DEVICE_ERROR;
      if (ResponseType == 7) return Wait (0x3c, BIT0 | BIT1, 0);
      return EFI_SUCCESS;
    }
    MicroSecondDelay (10);
  }
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS ReadSector (UINT32 Lba, UINT8 *Buffer)
{
  EFI_STATUS Status = Command (17, Lba, 1, TRUE);
  UINTN Retry, Offset = 0, Count, Index;
  UINT32 Flags, Word;
  if (EFI_ERROR (Status)) return Status;
  for (Retry = 0; Retry < 100000; Retry++) {
    Flags = Read (INT);
    mStatus.Interrupts = Flags;
    if (Flags & ERRORS) return (Flags & (CMD_TIMEOUT | DATA_TIMEOUT)) ? EFI_TIMEOUT : EFI_CRC_ERROR;
    Count = Read (FIFO) & 0xff;
    if (Count > 128 || Count > 512 - Offset) return EFI_DEVICE_ERROR;
    // Drain every available word, including the last FIFO contents after DONE.
    while (Count >= 4) {
      Word = Read (0x1c);
      for (Index = 0; Index < 4; Index++) Buffer[Offset++] = (UINT8)(Word >> (8 * Index));
      Count -= 4;
    }
    if ((Flags & DATA_DONE) && Offset == 512) {
      Write (INT, DATA_DONE);
      return EFI_SUCCESS;
    }
    MicroSecondDelay (10);
  }
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS DecodeCapacity (CONST UINT32 *Response, UINT64 *Blocks)
{
  // MSDC RESP0 is the low word of the complete 128-bit CSD (no SDHCI shift).
  if ((Response[3] >> 30) != 1) return EFI_UNSUPPORTED; // SDHC/SDXC, CSD v2
  *Blocks = ((((UINT64)Response[2] & 0x3f) << 16) | (Response[1] >> 16)) + 1;
  *Blocks *= 1024;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS InitializeCard (VOID)
{
  EFI_STATUS Status;
  UINT32 Rca, Csd[4];
  UINTN Retry, Index;
  UINT8 Sector[512], Check[512];
  mStatus.Stage = L"SD power (MT6360)";
  // Leave SD pads as inputs during the 3.0 V power cycle.
  MmioWrite32 (GPIO + 0x048, 0xfc0);
  MmioWrite32 (GPIO + 0x408, 0xff000000);
  MmioWrite32 (GPIO + 0x418, 0xffff);
  Status = SdPowerOn ();
  if (EFI_ERROR (Status)) return Status;
  mStatus.Stage = L"MSDC1 clocks/pads";
  MmioWrite32 (GPIO + 0x608, BIT9); // Use the GPIO134-139 bank, not alternate pads.
  MmioWrite32 (PAD + 0x34, 0x3f); // input enable
  MmioWrite32 (PAD + 0xb4, 7);    // Schmitt inputs
  MmioWrite32 (PAD + 0x68, 0x3f);
  MmioWrite32 (PAD + 0x64, 1);    // CLK pull-down, CMD/DAT pull-up
  MmioWrite32 (PAD + 0x88, 0x3f);
  MmioWrite32 (PAD + 0x94, 0x3f); // 50 kOhm pulls
  MmioAndThenOr32 (PAD, ~0x1ffU, 0xdb); // drive strength 3 for CLK/CMD/DAT
  MmioAnd32 (PAD + 0xa0, ~0x3ffffU);
  MmioAnd32 (PAD + 0xd0, ~0xfffU);
  MmioWrite32 (GPIO + 0x404, 0x11000000);
  MmioWrite32 (GPIO + 0x414, 0x1111);
  MmioWrite32 (INFRA + 0x88, BIT4 | BIT16);
  MmioWrite32 (0x10000088, 0x87); // MSDC30_1 parent 0 = 26 MHz, ungated
  MmioWrite32 (0x10000004, BIT24); // latch mux update
  MicroSecondDelay (10);
  MmioWrite32 (INFRA + 0x8c, BIT4 | BIT16);
  MmioWrite32 (INFRA + 0xc4, BIT1); // MSDC1 self clock
  if ((MmioRead32 (INFRA + 0x94) & (BIT4 | BIT16)) != 0 ||
      (MmioRead32 (INFRA + 0xc8) & BIT1) != 0 || (MmioRead32 (0x10000080) & 0x87) != 0) return EFI_NOT_READY;
  Write (CFG, BIT0 | BIT3 | BIT2);
  Status = Wait (CFG, BIT2, 0);
  if (EFI_ERROR (Status)) return Status;
  Status = ClearFifo ();
  if (EFI_ERROR (Status)) return Status;
  Write (0x10, 0);
  Write (INT, MAX_UINT32);
  Write (0x04, 0); // rising edge, no DDR
  Write (0x08, Read (0x08) & ~BIT0); // no controller card-detect interrupts
  Write (0x30, 0xff000000U | BIT19); // 1-bit bus; software timeout is bounded
  Write (0x64, 0); // no end-bit/index checking during SD identification
  Write (0xb0, 0x403c0446);
  Write (0xb4, 0xffff4309);
  Write (0xb8, (Read (0xb8) & ~(0xcU | BIT15)) | 0xcU | BIT28);
  Write (0x228, Read (0x228) & ~(BIT24 | BIT25));
  MmioWrite32 (TOP, BIT13 | BIT15);
  MmioWrite32 (TOP + 4, BIT11);
  Status = SetClock (17); // 382 kHz identification clock
  if (EFI_ERROR (Status)) return Status;
  MicroSecondDelay (1000); // >74 clocks after power is stable
  mStatus.Stage = L"CMD0 / CMD8";
  Status = Command (0, 0, 0, FALSE);
  if (EFI_ERROR (Status)) return Status;
  Status = Command (8, 0x1aa, 8, FALSE);
  if (EFI_ERROR (Status)) return Status;
  if ((mStatus.Response & 0xfff) != 0x1aa) return EFI_UNSUPPORTED;
  mStatus.Stage = L"ACMD41 card ready";
  for (Retry = 0; Retry < 200; Retry++) {
    Status = Command (55, 0, 1, FALSE);
    if (EFI_ERROR (Status)) return Status;
    if ((mStatus.Response & BIT5) == 0) return EFI_DEVICE_ERROR;
    Status = Command (41, 0x40ff8000, 3, FALSE); // HCS, 2.7-3.6 V; no 1.8 V switch
    if (EFI_ERROR (Status)) return Status;
    if (mStatus.Response & BIT31) break;
    MicroSecondDelay (10000);
  }
  if (Retry == 200) return EFI_TIMEOUT;
  if ((mStatus.Response & BIT30) == 0) return EFI_UNSUPPORTED;
  mStatus.Stage = L"CID / RCA / CSD";
  Status = Command (2, 0, 2, FALSE);
  if (EFI_ERROR (Status)) return Status;
  // R6 response includes the RCA in the high word, not R1 error flags.
  Status = Command (3, 0, 6, FALSE);
  if (EFI_ERROR (Status)) return Status;
  if ((mStatus.Response & 0xe000) != 0) return EFI_DEVICE_ERROR;
  Rca = mStatus.Response & 0xffff0000U;
  if (Rca == 0) return EFI_DEVICE_ERROR;
  Status = Command (9, Rca, 2, FALSE);
  if (EFI_ERROR (Status)) return Status;
  for (Index = 0; Index < 4; Index++) Csd[Index] = Read (0x40 + 4 * Index);
  Status = DecodeCapacity (Csd, &mStatus.Blocks);
  if (EFI_ERROR (Status)) return Status;
  mStatus.Stage = L"select card";
  Status = Command (7, Rca, 7, FALSE);
  if (EFI_ERROR (Status)) return Status;
  mStatus.Stage = L"read sector 0";
  Status = ReadSector (0, Sector);
  if (EFI_ERROR (Status)) return Status;
  // Default-speed SD supports this rate without CMD6/UHS or tuning.
  Status = SetClock (1); // 6.5 MHz, 1-bit PIO
  if (EFI_ERROR (Status)) return Status;
  Status = ReadSector (0, Check);
  if (!EFI_ERROR (Status) && CompareMem (Sector, Check, sizeof (Sector)) != 0) Status = EFI_DEVICE_ERROR;
  if (EFI_ERROR (Status)) {
    Write (CFG, Read (CFG) | BIT2);
    if (EFI_ERROR (Wait (CFG, BIT2, 0))) return EFI_TIMEOUT;
    Status = SetClock (17);
    if (!EFI_ERROR (Status)) Status = ReadSector (0, Check);
    if (!EFI_ERROR (Status) && CompareMem (Sector, Check, sizeof (Sector)) != 0) Status = EFI_DEVICE_ERROR;
  }
  return Status;
}

STATIC EFI_STATUS EFIAPI Reset (EFI_BLOCK_IO_PROTOCOL *This, BOOLEAN ExtendedVerification)
{
  // A reset must not power-cycle a published volume or silently change its card.
  if (mReading) return EFI_NOT_READY;
  return mMedia.MediaPresent ? EFI_SUCCESS : EFI_NO_MEDIA;
}
STATIC EFI_STATUS EFIAPI ReadBlocks (EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                                    EFI_LBA Lba, UINTN Size, VOID *Buffer)
{
  EFI_STATUS Status = EFI_SUCCESS;
  UINTN Index;
  if (This == NULL) return EFI_INVALID_PARAMETER;
  if (!mMedia.MediaPresent) return EFI_NO_MEDIA;
  if (MediaId != mMedia.MediaId) return EFI_MEDIA_CHANGED;
  if (Size == 0) return EFI_SUCCESS;
  if (Buffer == NULL) return EFI_INVALID_PARAMETER;
  if (Size % 512 != 0) return EFI_BAD_BUFFER_SIZE;
  if (Lba > mMedia.LastBlock || Size / 512 - 1 > mMedia.LastBlock - Lba) return EFI_INVALID_PARAMETER;
  if (mReading) return EFI_NOT_READY;
  mReading = TRUE;
  for (Index = 0; Index < Size / 512; Index++) {
    Status = ReadSector ((UINT32)(Lba + Index), (UINT8 *)Buffer + Index * 512);
    if (EFI_ERROR (Status)) {
      // Avoid retry storms on a removed/replaced card; reboot to rediscover it.
      mMedia.MediaPresent = FALSE;
      mMedia.MediaId++;
      mStatus.Stage = L"SD read failed; reboot to retry";
      mStatus.Status = Status;
      break;
    }
  }
  mReading = FALSE;
  return Status;
}
STATIC EFI_STATUS EFIAPI WriteBlocks (EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId,
                                     EFI_LBA Lba, UINTN Size, VOID *Buffer) { return EFI_WRITE_PROTECTED; }
STATIC EFI_STATUS EFIAPI FlushBlocks (EFI_BLOCK_IO_PROTOCOL *This) { return EFI_SUCCESS; }
STATIC EFI_BLOCK_IO_PROTOCOL mBlockIo = {EFI_BLOCK_IO_PROTOCOL_REVISION, &mMedia, Reset, ReadBlocks, WriteBlocks, FlushBlocks};

EFI_STATUS EFIAPI SdCardEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_HANDLE StatusHandle = NULL, CardHandle = NULL;
  EFI_STATUS Status;
  Status = gBS->InstallMultipleProtocolInterfaces (&StatusHandle, &mSdStatusGuid, &mStatus, NULL);
  if (EFI_ERROR (Status)) return Status;
  mStatus.Status = InitializeCard ();
  if (!EFI_ERROR (mStatus.Status)) {
    mMedia.LastBlock = mStatus.Blocks - 1;
    mMedia.MediaPresent = TRUE;
    mStatus.Stage = L"publish SD Block I/O";
    mStatus.Status = gBS->InstallMultipleProtocolInterfaces (&CardHandle,
                       &gEfiDevicePathProtocolGuid, &mPath, &gEfiBlockIoProtocolGuid, &mBlockIo, NULL);
    if (!EFI_ERROR (mStatus.Status)) mStatus.Stage = L"ready (read-only)";
    else mMedia.MediaPresent = FALSE;
  }
  DEBUG ((DEBUG_ERROR, "R7 SD: %s: %r CMD%u INT=%08x RESP=%08x clock=%u blocks=%Lu\n",
          mStatus.Stage, mStatus.Status, mStatus.LastCommand, mStatus.Interrupts,
          mStatus.Response, mStatus.ClockHz, mStatus.Blocks));
  // Keep the diagnostic protocol resident even when no card was found.
  return EFI_SUCCESS;
}
