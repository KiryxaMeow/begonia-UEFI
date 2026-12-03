// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MsdcImplLib.h>
#include <Protocol/MtkClock.h>
#include <Protocol/MtkPmic.h>

MSDC_PLATFORM_INFO gPlatformInfo = {
  // Legacy MSDC0 implementation from the initial, incorrect eMMC assumption.
  // Begonia uses UFS internally. MsdcDxe is excluded from the board FV; this
  // library must be adapted for MSDC1 before enabling microSD support.
  // SD uses MT6360 LDO3/LDO5 and needs a separate I2C/regulator driver.
  .NumberOfHosts = 1,
  .UseTop = TRUE,
  .MsdcPadTuneReg = 0xF0,
  .TuningStep = {32, 64},
  .AsyncFifo = TRUE,
  .BusyCheck = TRUE,
  .StopClkFix = TRUE,
  .EnhanceRx = TRUE
};

STATIC MTK_CLOCK_PROTOCOL *mClock;
STATIC MTK_PMIC_PROTOCOL  *mPmic;

VOID GetSourceClockRate (UINT32 Index, UINTN *Hz)
{
  EFI_STATUS Status;
  UINT32 Id;
  *Hz = 0;
  if (Index != 0 || mClock == NULL) {
    return;
  }
  Status = mClock->GetId ("TOP_MSDC50_0", &Id);
  if (!EFI_ERROR (Status)) {
    Status = mClock->GetFrequency (Id, Hz);
  }
  ASSERT_EFI_ERROR (Status);
}

STATIC VOID EnableClock (CONST CHAR8 *Name, BOOLEAN Enable)
{
  EFI_STATUS Status;
  UINT32 Id;
  if (mClock == NULL) {
    return;
  }
  Status = mClock->GetId (Name, &Id);
  if (!EFI_ERROR (Status)) {
    Status = mClock->SetEnable (Id, Enable);
  }
  ASSERT_EFI_ERROR (Status);
}

VOID SourceClockControl (UINT32 Index, BOOLEAN Enable)
{
  if (Index == 0) {
    // Gate only the peripheral branches. The upstream ClockDxe disable path
    // recursively shuts down parent PLLs shared with the running display.
    MmioWrite32 (Enable ? 0x1000108C : 0x10001088, BIT6);
    MmioWrite32 (Enable ? 0x100010C4 : 0x100010C0, BIT0);
  }
}

VOID ClockControl (UINT32 Index, BOOLEAN Enable)
{
  if (Index == 0 && Enable) {
    EnableClock ("TOP_MSDC50_0_HCLK", TRUE);
    EnableClock ("TOP_MSDC50_0", TRUE);
    EnableClock ("INFRA_MSDC0", TRUE);
  }
}

VOID PowerControl (UINT32 Index, BOOLEAN Enable)
{
  EFI_STATUS Status;
  if (Index == 0 && mPmic != NULL) {
    Status = mPmic->RegulatorSetEnable ("ldo_vemc", Enable);
    ASSERT_EFI_ERROR (Status);
  }
}

VOID InitGpio (UINT32 Index)
{
  // Preserve LK's pinmux, pull resistors and pad drive strengths. MT6768's
  // GPIO 122..132 belong to other peripherals on this SoC.
}

EFI_STATUS EFIAPI MsdcLibConstructor (VOID)
{
  EFI_STATUS Status;
  Status = gBS->LocateProtocol (&gMediaTekClockProtocolGuid, NULL, (VOID **)&mClock);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  // Leave the stock VEMC voltage selection unchanged.
  return gBS->LocateProtocol (&gMediaTekPmicProtocolGuid, NULL, (VOID **)&mPmic);
}
