// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>
#include "StorageDiagnostics.h"
VOID DiagnoseMemory (VOID);

STATIC CHAR16 *mPaths[] = {
  L"\\EFI\\begonia\\grubaa64.efi",
  L"\\EFI\\BOOT\\BOOTAA64.EFI"
};

EFI_STATUS EFIAPI UefiMain (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_STATUS Status;
  EFI_STATUS WatchdogStatus;
  EFI_STATUS LastStatus = EFI_NOT_FOUND;
  EFI_HANDLE *Handles = NULL;
  EFI_HANDLE Child;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs;
  EFI_FILE_PROTOCOL *Root;
  EFI_FILE_PROTOCOL *File;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_INPUT_KEY Key;
  UINTN Count = 0;
  UINTN Index;
  UINTN PathIndex;
  UINTN EventIndex;
  UINTN Found = 0;

  gST->ConOut->ClearScreen (gST->ConOut);
  Print (L"Begonia R12 - EFI file loader / storage check\r\n\r\n");
  Print (L"Connecting storage...\r\n");
  EfiBootManagerConnectAll ();
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
  Print (L"Block I/O handles: %u (%r)\r\n", EFI_ERROR (Status) ? 0 : Count, Status);
  if (!EFI_ERROR (Status)) {
    DiagnoseStorage (Count, Handles);
    FreePool (Handles);
  } else {
    DiagnoseStorage (0, NULL);
  }
  Handles = NULL;
  Count = 0;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles);
  Print (L"UEFI filesystems: %u (%r)\r\n", EFI_ERROR (Status) ? 0 : Count, Status);
  DiagnoseMemory ();
  // The read-only 1-bit SD path can take over five minutes for a WIM/initrd.
  // BDS may have armed its 300-second image watchdog before launching us.
  WatchdogStatus = gBS->SetWatchdogTimer (0, 0, 0, NULL);
  if (EFI_ERROR (WatchdogStatus)) {
    Print (L"Disable boot watchdog: %r\r\n", WatchdogStatus);
  }
  if (!EFI_ERROR (Status)) {
    for (Index = 0; Index < Count; Index++) {
      Status = gBS->HandleProtocol (Handles[Index], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
      if (EFI_ERROR (Status)) {
        Print (L"FS%u: protocol unavailable: %r\r\n", Index, Status);
        LastStatus = Status;
        continue;
      }
      Status = Fs->OpenVolume (Fs, &Root);
      if (EFI_ERROR (Status)) {
        Print (L"FS%u: OpenVolume: %r\r\n", Index, Status);
        LastStatus = Status;
        continue;
      }
      for (PathIndex = 0; PathIndex < ARRAY_SIZE (mPaths); PathIndex++) {
        Status = Root->Open (Root, &File, mPaths[PathIndex], EFI_FILE_MODE_READ, 0);
        if (EFI_ERROR (Status)) {
          if (Status != EFI_NOT_FOUND) {
            Print (L"FS%u: %s: %r\r\n", Index, mPaths[PathIndex], Status);
            LastStatus = Status;
          }
          continue;
        }
        File->Close (File);
        Found++;
        Print (L"FS%u: %s\r\n", Index, mPaths[PathIndex]);
        Path = FileDevicePath (Handles[Index], mPaths[PathIndex]);
        if (Path == NULL) {
          LastStatus = EFI_OUT_OF_RESOURCES;
          continue;
        }
        Status = gBS->LoadImage (FALSE, ImageHandle, Path, NULL, 0, &Child);
        FreePool (Path);
        Print (L"LoadImage: %r\r\n", Status);
        if (!EFI_ERROR (Status)) {
          Status = gBS->StartImage (Child, NULL, NULL);
          Print (L"EFI application returned: %r\r\n", Status);
          gBS->UnloadImage (Child);
          // A deliberate GRUB exit should return to the firmware menu.
          if (!EFI_ERROR (Status)) {
            Root->Close (Root);
            FreePool (Handles);
            return EFI_SUCCESS;
          }
        } else if (Status == EFI_SECURITY_VIOLATION) {
          gBS->UnloadImage (Child);
        }
        LastStatus = Status;
      }
      Root->Close (Root);
    }
    FreePool (Handles);
  } else {
    LastStatus = Status;
  }
  if (Found == 0) {
    Print (L"\r\nNo ARM64 EFI loader found. Expected on a FAT filesystem:\r\n");
    Print (L"%s\r\nor %s\r\n", mPaths[0], mPaths[1]);
  }
  Print (L"\r\nR12: boot menu input reset; 2 GiB RAM cap.\r\n");
  Print (L"SD/UFS read-only; USB unsupported.\r\n");
  Print (L"Full WinPE/Linux boot still needs compatible platform support.\r\n");
  Print (L"\r\nTap power (Enter) or hold power (Esc) to return.\r\n");
  gST->ConIn->Reset (gST->ConIn, FALSE);
  do {
    Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &EventIndex);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
  } while (EFI_ERROR (Status) || (Key.UnicodeChar != CHAR_CARRIAGE_RETURN && Key.ScanCode != SCAN_ESC));
  return LastStatus;
}
