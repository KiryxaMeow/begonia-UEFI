// SPDX-License-Identifier: BSD-2-Clause-Patent
// Experimental takeover of an idle UFS controller initialized by LK.
// Cold PHY/power/link initialization is deliberately not assumed implemented.
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DmaLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/UfsHostController.h>
#include <Protocol/UfsHostControllerPlatform.h>

#define UFS_BASE 0x11270000U
#define UFS_SIZE 0x2300U
STATIC EFI_HANDLE mHandle;

STATIC EFI_STATUS EFIAPI GetBar (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This, UINTN *Bar)
{
  if (This == NULL || Bar == NULL) return EFI_INVALID_PARAMETER;
  *Bar = UFS_BASE;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI Allocate (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  EFI_ALLOCATE_TYPE Type, EFI_MEMORY_TYPE MemoryType, UINTN Pages,
  VOID **Address, UINT64 Attributes)
{
  if (This == NULL || Address == NULL || Pages == 0 ||
      (MemoryType != EfiBootServicesData && MemoryType != EfiRuntimeServicesData))
    return EFI_INVALID_PARAMETER;
  if (Attributes != 0) return EFI_UNSUPPORTED;
  return DmaAllocateBuffer (MemoryType, Pages, Address);
}

STATIC EFI_STATUS EFIAPI Free (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  UINTN Pages, VOID *Address)
{
  if (This == NULL || Address == NULL || Pages == 0) return EFI_INVALID_PARAMETER;
  return DmaFreeBuffer (Pages, Address);
}

STATIC EFI_STATUS EFIAPI Map (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  EDKII_UFS_HOST_CONTROLLER_OPERATION Operation, VOID *Address, UINTN *Length,
  EFI_PHYSICAL_ADDRESS *DeviceAddress, VOID **Mapping)
{
  if (This == NULL || Address == NULL || Length == NULL || *Length == 0 ||
      DeviceAddress == NULL || Mapping == NULL || Operation >= EdkiiUfsHcOperationMaximum)
    return EFI_INVALID_PARAMETER;
  return DmaMap ((DMA_MAP_OPERATION)Operation, Address, Length, 0, 0, DeviceAddress, Mapping);
}

STATIC EFI_STATUS EFIAPI Unmap (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This, VOID *Mapping)
{
  if (This == NULL) return EFI_INVALID_PARAMETER;
  return DmaUnmap (Mapping);
}

STATIC EFI_STATUS EFIAPI Flush (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This)
{
  if (This == NULL) return EFI_INVALID_PARAMETER;
  MemoryFence ();
  return EFI_SUCCESS;
}

STATIC EFI_STATUS Access (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH Width, UINT64 Offset,
  UINTN Count, VOID *Buffer, BOOLEAN Write)
{
  UINTN Index;
  UINT32 *Words = Buffer;
  // UFS HCI registers are 32-bit. Reject misalignment and overflow before MMIO.
  if (This == NULL || Buffer == NULL) return EFI_INVALID_PARAMETER;
  if (Width != EfiUfsHcWidthUint32 || (Offset & 3) != 0 ||
      ((UINTN)Buffer & 3) != 0 || Offset > UFS_SIZE || Count > (UFS_SIZE - Offset) / 4)
    return EFI_UNSUPPORTED;
  for (Index = 0; Index < Count; Index++) {
    if (Write) MmioWrite32 (UFS_BASE + (UINTN)Offset + Index * 4, Words[Index]);
    else Words[Index] = MmioRead32 (UFS_BASE + (UINTN)Offset + Index * 4);
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI Read (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH Width, UINT64 Offset, UINTN Count, VOID *Buffer)
{ return Access (This, Width, Offset, Count, Buffer, FALSE); }

STATIC EFI_STATUS EFIAPI Write (EDKII_UFS_HOST_CONTROLLER_PROTOCOL *This,
  EDKII_UFS_HOST_CONTROLLER_PROTOCOL_WIDTH Width, UINT64 Offset, UINTN Count, VOID *Buffer)
{ return Access (This, Width, Offset, Count, Buffer, TRUE); }

STATIC EDKII_UFS_HOST_CONTROLLER_PROTOCOL mHost = {
  GetBar, Allocate, Free, Map, Unmap, Flush, Read, Write
};

STATIC EFI_STATUS EFIAPI Phase (EFI_HANDLE Controller,
  EDKII_UFS_HC_PLATFORM_CALLBACK_PHASE PhaseId, VOID *Data)
{
  if (Controller != mHandle || Data == NULL) return EFI_INVALID_PARAMETER;
  DEBUG ((DEBUG_WARN, "R5 UFS phase %u HCE=%08x HCS=%08x\n", PhaseId,
    MmioRead32 (UFS_BASE + 0x34), MmioRead32 (UFS_BASE + 0x30)));
  if ((MmioRead32 (UFS_BASE + 0x34) & BIT0) == 0 ||
      (MmioRead32 (UFS_BASE + 0x30) & BIT0) == 0) return EFI_NOT_READY;
  if (PhaseId == EdkiiUfsHcPreHce) {
    // Never replace live bootloader DMA queues.
    if (MmioRead32 (UFS_BASE + 0x58) != 0 || MmioRead32 (UFS_BASE + 0x78) != 0)
      return EFI_NOT_READY;
    // Disable automatic hibernation, then stop the idle request lists before
    // the generic driver assigns its own noncoherent DMA buffers.
    MmioWrite32 (UFS_BASE + 0x18, 0);
    MmioWrite32 (UFS_BASE + 0x60, 0);
    MmioWrite32 (UFS_BASE + 0x80, 0);
    MemoryFence ();
  }
  return EFI_SUCCESS;
}

STATIC EDKII_UFS_HC_PLATFORM_PROTOCOL mPlatform = {
  EDKII_UFS_HC_PLATFORM_PROTOCOL_VERSION, NULL, Phase,
  EdkiiUfsCardRefClkFreqObsolete, TRUE, TRUE
};

STATIC struct {
  VENDOR_DEVICE_PATH Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} mPath = {
  {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, {sizeof (VENDOR_DEVICE_PATH), 0}},
   {0x79e3280e, 0xc542, 0x4191, {0x83,0x79,0xe8,0xb3,0x6a,0x99,0x42,0x05}}},
  {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, {sizeof (EFI_DEVICE_PATH_PROTOCOL), 0}}
};

EFI_STATUS EFIAPI UfsHostEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  UINT32 Gate2 = MmioRead32 (0x100010AC);
  UINT32 Gate3 = MmioRead32 (0x100010C8);
  UINT32 Version;
  DEBUG ((DEBUG_WARN, "R5 UFS clocks: infra2=%08x infra3=%08x\n", Gate2, Gate3));
  // Xiaomi MT6785 gates: UniPro=12, MP=13, UFS=28, AXI=5.
  // Do not access a gated controller or guess PLL/PHY/secure power settings.
  if ((Gate2 & (BIT12 | BIT13 | BIT28)) != 0 || (Gate3 & BIT5) != 0) {
    DEBUG ((DEBUG_WARN, "R5 UFS: LK clocks gated; takeover unavailable\n"));
    return EFI_NOT_READY;
  }
  Version = MmioRead32 (UFS_BASE + 8);
  DEBUG ((DEBUG_WARN, "R5 UFS: VER=%08x CAP=%08x HCE=%08x HCS=%08x\n",
    Version, MmioRead32 (UFS_BASE), MmioRead32 (UFS_BASE + 0x34), MmioRead32 (UFS_BASE + 0x30)));
  if (Version == 0 || Version == MAX_UINT32 ||
      (MmioRead32 (UFS_BASE + 0x34) & BIT0) == 0 ||
      (MmioRead32 (UFS_BASE + 0x30) & BIT0) == 0) return EFI_NOT_READY;
  return gBS->InstallMultipleProtocolInterfaces (&mHandle,
    &gEfiDevicePathProtocolGuid, &mPath,
    &gEdkiiUfsHostControllerProtocolGuid, &mHost,
    &gEdkiiUfsHcPlatformProtocolGuid, &mPlatform, NULL);
}
