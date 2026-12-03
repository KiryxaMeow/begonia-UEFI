// SPDX-License-Identifier: BSD-2-Clause-Patent
// Xiaomi begonia-r-oss: volume switches use KCOL0/1 on GPIO59/60.
// Read the physical inputs in GPIO mode; do not depend on LK's scanner state.
// Pad registers: pinctrl-mt6785.c, IOCFG_RT = stock DT reg_bases[5].
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/KeypadDeviceLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/MtkPmic.h>

#define GPIO_DIR1     0x10005010
#define GPIO_DIN1     0x10005210
#define GPIO_MODE7    0x10005370
#define IOCFG_RT_IES  0x11EA0050
#define IOCFG_RT_PUPD 0x11EA0090
#define IOCFG_RT_R0   0x11EA00C0
#define IOCFG_RT_R1   0x11EA00D0
#define REG_SET       0x04
#define REG_CLR       0x08
#define VOLUME_PINS   (BIT27 | BIT28)
#define VOLUME_MODES  ((0xFU << 12) | (0xFU << 16))
#define VOLUME_IES    (BIT14 | BIT15)
#define VOLUME_PULLS  (BIT0 | BIT1)
#define MS2NS(Ms)     ((UINT64)(Ms) * 1000000ULL)
#define KEY_UP        0
#define KEY_DOWN      1
#define KEY_POWER     2

typedef struct {
  BOOLEAN Candidate;
  BOOLEAN Pressed;
  BOOLEAN Armed;
  BOOLEAN Consumed;
  BOOLEAN Repeat;
  UINT64  DebounceTime;
  UINT64  HoldTime;
} BEGONIA_KEY;

STATIC MTK_PMIC_PROTOCOL *mPmic;
STATIC BEGONIA_KEY mKeys[3];
STATIC BOOLEAN mVolumeReady;
STATIC UINT32 mLastRaw = MAX_UINT32;
STATIC UINTN mLogCount;

STATIC VOID EmitKey (KEYPAD_RETURN_API *Api, UINT16 Scan, CHAR16 Unicode)
{
  EFI_KEY_DATA Key;
  ZeroMem (&Key, sizeof (Key));
  Key.Key.ScanCode = Scan;
  Key.Key.UnicodeChar = Unicode;
  Api->PushEfikeyBufTail (Api, &Key);
}

RETURN_STATUS EFIAPI KeypadDeviceConstructor (VOID)
{
  EFI_STATUS Status;

  mPmic = NULL;
  Status = gBS->LocateProtocol (&gMediaTekPmicProtocolGuid, NULL, (VOID **)&mPmic);
  if (EFI_ERROR (Status)) {
    mPmic = NULL;
    DEBUG ((DEBUG_WARN, "R4 keys: PMIC unavailable (%r); volume input remains enabled\n", Status));
  }
  DEBUG ((DEBUG_WARN, "R4 keys before: mode7=%08x dir1=%08x din1=%08x ies=%08x\n",
          MmioRead32 (GPIO_MODE7), MmioRead32 (GPIO_DIR1),
          MmioRead32 (GPIO_DIN1), MmioRead32 (IOCFG_RT_IES)));

  // MTK DIR=0 means input. Write only the selected bits to the SET/CLR
  // aliases: reading/modifying those aliases can change unrelated pins.
  // Make the pins inputs before selecting GPIO mode. PUPD=0 selects pull-up;
  // R1:R0=01 enables it, matching the stock driver's bias control encoding.
  MmioWrite32 (GPIO_DIR1 + REG_CLR, VOLUME_PINS);
  MmioWrite32 (IOCFG_RT_IES + REG_SET, VOLUME_IES);
  MmioWrite32 (IOCFG_RT_PUPD + REG_CLR, VOLUME_PULLS);
  MmioWrite32 (IOCFG_RT_R0 + REG_SET, VOLUME_PULLS);
  MmioWrite32 (IOCFG_RT_R1 + REG_CLR, VOLUME_PULLS);
  MmioWrite32 (GPIO_MODE7 + REG_CLR, VOLUME_MODES);

  mVolumeReady = ((MmioRead32 (GPIO_MODE7) & VOLUME_MODES) == 0 &&
                  (MmioRead32 (GPIO_DIR1) & VOLUME_PINS) == 0 &&
                  (MmioRead32 (IOCFG_RT_IES) & VOLUME_IES) == VOLUME_IES &&
                  (MmioRead32 (IOCFG_RT_PUPD) & VOLUME_PULLS) == 0 &&
                  (MmioRead32 (IOCFG_RT_R0) & VOLUME_PULLS) == VOLUME_PULLS &&
                  (MmioRead32 (IOCFG_RT_R1) & VOLUME_PULLS) == 0);
  DEBUG ((DEBUG_WARN, "R4 keys after: ready=%u mode7=%08x dir1=%08x din1=%08x\n",
          mVolumeReady, MmioRead32 (GPIO_MODE7), MmioRead32 (GPIO_DIR1),
          MmioRead32 (GPIO_DIN1)));
  return RETURN_SUCCESS;
}

EFI_STATUS EFIAPI KeypadDeviceReset (KEYPAD_DEVICE_PROTOCOL *This)
{
  // A key held through boot/reset must be released before generating input.
  ZeroMem (mKeys, sizeof (mKeys));
  return EFI_SUCCESS;
}

EFI_STATUS KeypadDeviceGetKeys (
  KEYPAD_DEVICE_PROTOCOL *This,
  KEYPAD_RETURN_API      *KeypadReturnApi,
  UINT64                 Delta)
{
  UINT32 Pins;
  UINT32 RawMask;
  BOOLEAN VolumeValid;
  BOOLEAN Raw[3];
  BOOLEAN Released[3] = { FALSE, FALSE, FALSE };
  UINTN Index;
  BEGONIA_KEY *Key;

  if (KeypadReturnApi == NULL || KeypadReturnApi->PushEfikeyBufTail == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  Pins = MmioRead32 (GPIO_DIN1);
  VolumeValid = mVolumeReady &&
                (MmioRead32 (GPIO_MODE7) & VOLUME_MODES) == 0 &&
                (MmioRead32 (GPIO_DIR1) & VOLUME_PINS) == 0;
  Raw[KEY_UP] = VolumeValid && (Pins & BIT27) == 0;
  Raw[KEY_DOWN] = VolumeValid && (Pins & BIT28) == 0;
  Raw[KEY_POWER] = FALSE;
  if (mPmic != NULL) {
    mPmic->PowerButtonPressed (&Raw[KEY_POWER]);
  }
  if (!VolumeValid) {
    // Discard pending volume taps without swallowing independent power input.
    ZeroMem (&mKeys[KEY_UP], sizeof (mKeys[KEY_UP]));
    ZeroMem (&mKeys[KEY_DOWN], sizeof (mKeys[KEY_DOWN]));
  }
  RawMask = Raw[KEY_UP] | (Raw[KEY_DOWN] << 1) | (Raw[KEY_POWER] << 2) |
            (VolumeValid << 3);
  if (RawMask != mLastRaw && mLogCount < 32) {
    DEBUG ((DEBUG_WARN, "R4 keys: din1=%08x up=%u down=%u power=%u gpio_ok=%u dt=%Lu\n",
            Pins, Raw[KEY_UP], Raw[KEY_DOWN], Raw[KEY_POWER], VolumeValid, Delta));
    mLastRaw = RawMask;
    mLogCount++;
  }
  // A delayed callback must not cause a repeat burst or instant long press.
  if (Delta > MS2NS (100)) {
    Delta = MS2NS (100);
  }
  // Debounce all keys before evaluating combinations, independently of order.
  for (Index = 0; Index < ARRAY_SIZE (mKeys); Index++) {
    Key = &mKeys[Index];
    if (Raw[Index] != Key->Candidate) {
      Key->Candidate = Raw[Index];
      Key->DebounceTime = 0;
    } else if (Key->DebounceTime < MS2NS (20)) {
      Key->DebounceTime += Delta;
    }
    if (Key->DebounceTime < MS2NS (20)) {
      continue;
    }
    if (!Key->Armed) {
      if (!Key->Candidate) {
        Key->Armed = TRUE;
      }
      continue;
    }
    if (Key->Pressed != Key->Candidate) {
      Released[Index] = Key->Pressed;
      Key->Pressed = Key->Candidate;
      if (Key->Pressed) {
        Key->HoldTime = 0;
        Key->Consumed = FALSE;
        Key->Repeat = FALSE;
      }
    } else if (Key->Pressed) {
      Key->HoldTime += Delta;
    }
  }
  // Power combos suppress the volume event, including on release.
  // Power alone: tap=Enter, hold=Escape.
  if (mKeys[KEY_POWER].Pressed) {
    for (Index = KEY_UP; Index <= KEY_DOWN; Index++) {
      if (mKeys[Index].Pressed || Released[Index]) {
        mKeys[Index].Consumed = TRUE;
        mKeys[Index].Repeat = FALSE;
      }
    }
    Key = &mKeys[KEY_POWER];
    if (!Key->Consumed && Key->HoldTime >= MS2NS (500)) {
      EmitKey (KeypadReturnApi,
               mKeys[KEY_DOWN].Pressed ? SCAN_RIGHT :
               (mKeys[KEY_UP].Pressed ? SCAN_LEFT : SCAN_ESC), 0);
      Key->Consumed = TRUE;
    }
  }
  for (Index = 0; Index < ARRAY_SIZE (mKeys); Index++) {
    Key = &mKeys[Index];
    if (Released[Index]) {
      if (!Key->Consumed) {
        EmitKey (KeypadReturnApi, Index == KEY_UP ? SCAN_UP :
                 (Index == KEY_DOWN ? SCAN_DOWN : SCAN_NULL),
                 Index == KEY_POWER ? CHAR_CARRIAGE_RETURN : 0);
      }
      Key->HoldTime = 0;
      Key->Repeat = FALSE;
      Key->Consumed = FALSE;
    } else if (Index != KEY_POWER && Key->Pressed &&
               !mKeys[KEY_POWER].Pressed && (!Key->Consumed || Key->Repeat) &&
               Key->HoldTime >= MS2NS (Key->Repeat ? 100 : 500)) {
      EmitKey (KeypadReturnApi, Index == KEY_UP ? SCAN_UP : SCAN_DOWN, 0);
      Key->HoldTime = 0;
      Key->Consumed = TRUE;
      Key->Repeat = TRUE;
    }
  }
  return EFI_SUCCESS;
}
