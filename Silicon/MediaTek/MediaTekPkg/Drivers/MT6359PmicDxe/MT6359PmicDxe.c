// SPDX-License-Identifier: BSD-2-Clause-Patent
// Register addresses checked against Xiaomi begonia-r-oss upmu_hw.h.
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/MtkPmicWrapper.h>
#include <Protocol/MtkPmic.h>

#define MT6359_HWCID          0x0008
#define MT6359_TOPSTATUS      0x002A
#define MT6359_LDO_VEMC_CON0  0x1CB8

STATIC MTK_PMIC_WRAPPER_PROTOCOL *mWrapper;

STATIC VOID EFIAPI PowerButtonPressed (BOOLEAN *Pressed)
{
  UINT16 Value = MAX_UINT16;
  mWrapper->Read (MT6359_TOPSTATUS, &Value);
  *Pressed = (Value & BIT1) == 0;
}

STATIC VOID EFIAPI HomeButtonPressed (BOOLEAN *Pressed)
{
  UINT16 Value = MAX_UINT16;
  mWrapper->Read (MT6359_TOPSTATUS, &Value);
  *Pressed = (Value & BIT3) == 0;
}

STATIC BOOLEAN IsVemc (CONST CHAR8 *Name)
{
  return Name != NULL && AsciiStrCmp (Name, "ldo_vemc") == 0;
}

STATIC EFI_STATUS EFIAPI RegulatorSetEnable (CONST CHAR8 *Name, BOOLEAN Enable)
{
  UINT16 Value;
  UINT16 ReadBack;
  if (!IsVemc (Name)) {
    return EFI_UNSUPPORTED;
  }
  mWrapper->Read (MT6359_LDO_VEMC_CON0, &Value);
  if (Value == MAX_UINT16) {
    return EFI_DEVICE_ERROR;
  }
  Value = Enable ? (Value | BIT0) : (Value & ~BIT0);
  mWrapper->Write (MT6359_LDO_VEMC_CON0, Value);
  mWrapper->Read (MT6359_LDO_VEMC_CON0, &ReadBack);
  if (ReadBack == MAX_UINT16 || ((ReadBack ^ Value) & BIT0) != 0) {
    return EFI_DEVICE_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI RegulatorIsEnabled (CONST CHAR8 *Name, BOOLEAN *Enabled)
{
  UINT16 Value;
  if (!IsVemc (Name)) {
    return EFI_UNSUPPORTED;
  }
  if (Enabled == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  mWrapper->Read (MT6359_LDO_VEMC_CON0, &Value);
  if (Value == MAX_UINT16) {
    return EFI_DEVICE_ERROR;
  }
  *Enabled = (Value & BIT0) != 0;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI RegulatorSetVoltage (CONST CHAR8 *Name, UINT32 Voltage)
{
  // Preserve the bootloader's VEMC voltage and calibration. MT6358's voltage
  // register addresses and SD regulators are not compatible with MT6359.
  return EFI_UNSUPPORTED;
}

STATIC EFI_STATUS EFIAPI RegulatorGetVoltage (CONST CHAR8 *Name, UINT32 *Voltage)
{
  return EFI_UNSUPPORTED;
}

STATIC MTK_PMIC_PROTOCOL mPmic = {
  PowerButtonPressed, HomeButtonPressed,
  RegulatorSetEnable, RegulatorIsEnabled,
  RegulatorSetVoltage, RegulatorGetVoltage
};

EFI_STATUS EFIAPI InitPmic (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_STATUS Status;
  UINT16 ChipId;
  Status = gBS->LocateProtocol (&gMediaTekPmicWrapperProtocolGuid, NULL, (VOID **)&mWrapper);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  mWrapper->Read (MT6359_HWCID, &ChipId);
  DEBUG ((DEBUG_INFO, "MT6359 HWCID: 0x%04x\n", ChipId));
  if (ChipId == 0 || ChipId == MAX_UINT16) {
    return EFI_DEVICE_ERROR;
  }
  return gBS->InstallMultipleProtocolInterfaces (
    &ImageHandle, &gMediaTekPmicProtocolGuid, &mPmic, NULL);
}
