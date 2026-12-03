// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PlatformBootOptionsLib.h>
#include <Library/UefiBootManagerLib.h>

STATIC EFI_GUID mLoaderGuid = { 0xB18C65B1, 0x9227, 0x4D7C,
  { 0x89, 0xF6, 0x78, 0xD4, 0x45, 0x4A, 0x24, 0xBE } };

VOID GetPlatformBootOptions (EFI_PLATFORM_BOOT_OPTION **BootOption, UINT8 *BootOptionCount)
{
  *BootOptionCount = 0;
  *BootOption = AllocateZeroPool (sizeof (**BootOption));
  if (*BootOption == NULL) {
    return;
  }
  (*BootOption)->AppName = L"EFI file loader / storage check";
  (*BootOption)->AppGuid = &mLoaderGuid;
  // Manual-only: diagnostics must not block unattended boot attempts.
  (*BootOption)->LoadAttribute = LOAD_OPTION_CATEGORY_APP;
  *BootOptionCount = 1;
}
