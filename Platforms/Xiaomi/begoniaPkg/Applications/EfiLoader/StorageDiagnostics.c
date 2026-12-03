// SPDX-License-Identifier: BSD-2-Clause-Patent
#include "StorageDiagnostics.h"
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DiskIo.h>
#include <Protocol/DriverBinding.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/UnicodeCollation.h>
#include "../../Drivers/SdCardDxe/SdStatus.h"

STATIC EFI_GUID mFatFileGuid = {0x961578fe, 0xb6b7, 0x44c3, {0xaf, 0x35, 0x6b, 0xc7, 0x05, 0xcd, 0x2b, 0x1f}};
STATIC EFI_GUID mSdStatusGuid = BEGONIA_SD_STATUS_GUID;

// A candidate, not a mount verdict: the FAT driver validates the full volume.
// Do not rely on the optional "FAT32" text label or confuse an MBR with a BPB.
STATIC BOOLEAN FatCandidate (CONST UINT8 *B)
{
  UINT32 Sector = B[11] | ((UINT32)B[12] << 8);
  UINT32 Reserved = B[14] | ((UINT32)B[15] << 8);
  UINT32 Total = B[19] | ((UINT32)B[20] << 8);
  UINT32 FatSize = B[22] | ((UINT32)B[23] << 8);
  if (Total == 0) {
    Total = B[32] | ((UINT32)B[33] << 8) | ((UINT32)B[34] << 16) | ((UINT32)B[35] << 24);
  }
  if (FatSize == 0) {
    FatSize = B[36] | ((UINT32)B[37] << 8) | ((UINT32)B[38] << 16) | ((UINT32)B[39] << 24);
  }
  return B[510] == 0x55 && B[511] == 0xaa &&
         (Sector == 512 || Sector == 1024 || Sector == 2048 || Sector == 4096) &&
         B[13] != 0 && B[13] <= 128 && (B[13] & (B[13] - 1)) == 0 &&
         Reserved != 0 && B[16] != 0 && FatSize != 0 &&
         (UINT64)Reserved + (UINT64)B[16] * FatSize < Total;
}

STATIC EFI_HANDLE FindFatDriver (VOID)
{
  EFI_HANDLE *Handles;
  EFI_HANDLE Result = NULL;
  UINTN Count, Index;
  EFI_DRIVER_BINDING_PROTOCOL *Binding;
  EFI_LOADED_IMAGE_PROTOCOL *Image;
  EFI_DEVICE_PATH_PROTOCOL *Node;
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiDriverBindingProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }
  for (Index = 0; Index < Count && Result == NULL; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiDriverBindingProtocolGuid, (VOID **)&Binding)) ||
        EFI_ERROR (gBS->HandleProtocol (Binding->ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image))) {
      continue;
    }
    for (Node = Image->FilePath; Node != NULL && !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
      if (DevicePathType (Node) == MEDIA_DEVICE_PATH && DevicePathSubType (Node) == MEDIA_PIWG_FW_FILE_DP &&
          DevicePathNodeLength (Node) == sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH) &&
          CompareGuid (&((MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Node)->FvFileName, &mFatFileGuid)) {
        Result = Binding->ImageHandle;
        break;
      }
    }
  }
  FreePool (Handles);
  return Result;
}

VOID DiagnoseStorage (UINTN Count, EFI_HANDLE *Handles)
{
  UINTN Index, Ufs = 0, Sd = 0, Other = 0, Partitions = 0;
  UINTN Readable = 0, Errors = 0, Missing = 0, NoMedia = 0, Candidates = 0, Mounted = 0;
  UINTN ReadOnly = 0, Unavailable = 0;
  UINT8 Sector[512];
  EFI_BLOCK_IO_PROTOCOL *Block;
  EFI_DISK_IO_PROTOCOL *Disk;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
  EFI_DEVICE_PATH_PROTOCOL *Node;
  EFI_HANDLE Drivers[2] = {FindFatDriver (), NULL};
  EFI_STATUS Status, FirstError = EFI_SUCCESS;
  VOID *Collation;
  BEGONIA_SD_STATUS *SdStatus;
  UINT8 Bus;

  Status = gBS->LocateProtocol (&mSdStatusGuid, NULL, (VOID **)&SdStatus);
  if (!EFI_ERROR (Status) && SdStatus->Revision == 1) {
    Print (L"SD init: %s: %r\r\n", SdStatus->Stage, SdStatus->Status);
    Print (L"SD CMD%u INT=%08x RESP=%08x\r\n", SdStatus->LastCommand, SdStatus->Interrupts, SdStatus->Response);
    Print (L"SD clock: %u Hz; sectors: %Lu\r\n", SdStatus->ClockHz, SdStatus->Blocks);
  } else Print (L"SD initialization report unavailable: %r\r\n", Status);

  Status = gBS->LocateProtocol (&gEfiUnicodeCollation2ProtocolGuid, NULL, &Collation);
  Print (L"FAT driver: %s; collation: %r\r\n", Drivers[0] == NULL ? L"missing" : L"loaded", Status);
  for (Index = 0; Index < Count; Index++) {
    Bus = 0;
    for (Node = DevicePathFromHandle (Handles[Index]); Node != NULL && !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
      if (DevicePathType (Node) == MESSAGING_DEVICE_PATH) {
        if (DevicePathSubType (Node) == MSG_UFS_DP) Bus = 1;
        if (DevicePathSubType (Node) == MSG_SD_DP) Bus = 2;
      }
    }
    if (Bus == 1) Ufs++;
    else if (Bus == 2) Sd++;
    else Other++;
    Status = gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&Block);
    if (EFI_ERROR (Status) || Block->Media == NULL) { Unavailable++; continue; }
    if (Block->Media->LogicalPartition) Partitions++;
    if (Block->Media->ReadOnly) ReadOnly++;
    if (!Block->Media->MediaPresent) { NoMedia++; continue; }

    // Retry binding on this existing handle, without disconnecting/resetting
    // the working UFS controller. This also installs DiskIo if it was missed.
    gBS->ConnectController (Handles[Index], NULL, NULL, FALSE);
    Status = gBS->HandleProtocol (Handles[Index], &gEfiDiskIoProtocolGuid, (VOID **)&Disk);
    if (EFI_ERROR (Status)) {
      Missing++;
      if (Missing <= 2) Print (L"Block %u missing DiskIo: block size %u, last LBA %Lu\r\n",
                              Index, Block->Media->BlockSize, Block->Media->LastBlock);
      continue;
    }
    // DiskIo handles the native block size and buffer alignment for us.
    Status = Disk->ReadDisk (Disk, Block->Media->MediaId, 0, sizeof (Sector), Sector);
    if (EFI_ERROR (Status)) {
      if (Errors == 0) FirstError = Status;
      Errors++;
      continue;
    }
    Readable++;
    if (!FatCandidate (Sector)) continue;
    Candidates++;
    Status = gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
    if (EFI_ERROR (Status) && Drivers[0] != NULL) {
      // Prioritize the packaged FAT driver on a recognizable FAT boot sector.
      Status = gBS->ConnectController (Handles[Index], Drivers, NULL, FALSE);
      if (Candidates <= 3) Print (L"Block %u: FAT connect: %r\r\n", Index, Status);
      Status = gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
    }
    if (!EFI_ERROR (Status)) Mounted++;
    if (Candidates <= 3) Print (L"Block %u: FAT candidate, filesystem: %r\r\n", Index, Status);
  }
  Print (L"Bus handles: UFS %u, SD %u, other %u\r\n", Ufs, Sd, Other);
  Print (L"Partitions: %u; read-only flag: %u\r\n", Partitions, ReadOnly);
  Print (L"Sector reads: %u OK, %u failed (%r)\r\n", Readable, Errors, FirstError);
  Print (L"Missing DiskIo: %u; no media: %u; unavailable: %u\r\n", Missing, NoMedia, Unavailable);
  Print (L"FAT candidates: %u; mounted: %u\r\n", Candidates, Mounted);
  if (Candidates == 0 && Readable != 0) {
    Print (L"No FAT boot sector on the readable volumes.\r\n");
  }
  if (Sd == 0) Print (L"SD card is not exposed by a storage driver.\r\n");
}
