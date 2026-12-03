// SPDX-License-Identifier: BSD-2-Clause-Patent
// MT6785 GPIO28/29 and MT6360 LDO protocol: see SOURCES.md.
// Open-drain software I2C avoids depending on LK's I2C clock/timing setup.
#include "SdStatus.h"
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

#define GPIO 0x10005000U
#define PAD  0x11F20000U
#define SCL BIT28
#define SDA BIT29
#define PINS (SCL | SDA)
#define PAD_BITS (BIT24 | BIT25)
#define MODES (0xffU << 16)

STATIC VOID Release (UINT32 Pins) { MmioWrite32 (GPIO + 0x008, Pins); }
STATIC VOID Low (UINT32 Pins) { MmioWrite32 (GPIO + 0x004, Pins); }
STATIC BOOLEAN High (UINT32 Pins) { return (MmioRead32 (GPIO + 0x200) & Pins) == Pins; }
STATIC VOID Tick (VOID) { MicroSecondDelay (5); }

STATIC EFI_STATUS ClockHigh (VOID)
{
  UINTN Retry;
  Release (SCL);
  for (Retry = 0; Retry < 1000; Retry++) {
    if (High (SCL)) { Tick (); return EFI_SUCCESS; }
    Tick ();
  }
  return EFI_TIMEOUT;
}

STATIC EFI_STATUS Start (VOID)
{
  EFI_STATUS Status;
  Release (SDA);
  Tick ();
  Status = ClockHigh ();
  if (EFI_ERROR (Status)) return Status;
  if (!High (SDA)) return EFI_NOT_READY;
  Low (SDA); Tick (); Low (SCL); Tick ();
  return EFI_SUCCESS;
}

STATIC VOID Stop (VOID)
{
  Low (SCL); Low (SDA); Tick ();
  ClockHigh ();
  Release (SDA); Tick ();
}

STATIC EFI_STATUS PutByte (UINT8 Value)
{
  UINTN Bit;
  EFI_STATUS Status;
  BOOLEAN Ack;
  for (Bit = 0; Bit < 8; Bit++) {
    if (Value & 0x80) Release (SDA); else Low (SDA);
    Tick ();
    Status = ClockHigh ();
    if (EFI_ERROR (Status)) return Status;
    Low (SCL); Tick ();
    Value <<= 1;
  }
  Release (SDA); Tick ();
  Status = ClockHigh ();
  if (EFI_ERROR (Status)) return Status;
  Ack = !High (SDA);
  Low (SCL); Tick ();
  return Ack ? EFI_SUCCESS : EFI_NO_RESPONSE;
}

STATIC EFI_STATUS GetByte (UINT8 *Value, BOOLEAN Last)
{
  UINTN Bit;
  EFI_STATUS Status;
  *Value = 0;
  Release (SDA);
  for (Bit = 0; Bit < 8; Bit++) {
    Tick ();
    Status = ClockHigh ();
    if (EFI_ERROR (Status)) return Status;
    *Value = (UINT8)((*Value << 1) | (High (SDA) ? 1 : 0));
    Low (SCL); Tick ();
  }
  if (Last) Release (SDA); else Low (SDA);
  Tick ();
  Status = ClockHigh ();
  Low (SCL); Release (SDA); Tick ();
  return Status;
}

STATIC UINT8 Crc8 (CONST UINT8 *Data, UINTN Length)
{
  UINT8 Crc = 0;
  UINTN Index, Bit;
  for (Index = 0; Index < Length; Index++) {
    Crc ^= Data[Index];
    for (Bit = 0; Bit < 8; Bit++) Crc = (UINT8)((Crc << 1) ^ ((Crc & 0x80) ? 7 : 0));
  }
  return Crc;
}

STATIC EFI_STATUS ReadRegister (UINT8 Address, UINT8 Register, UINT8 *Value, BOOLEAN CrcEnabled)
{
  EFI_STATUS Status;
  UINT8 Crc, Frame[3] = {(UINT8)((Address << 1) | 1), Register, 0};
  Status = Start ();
  if (!EFI_ERROR (Status)) Status = PutByte ((UINT8)(Address << 1));
  if (!EFI_ERROR (Status)) Status = PutByte (Register);
  if (!EFI_ERROR (Status)) Status = Start ();
  if (!EFI_ERROR (Status)) Status = PutByte (Frame[0]);
  if (!EFI_ERROR (Status)) Status = GetByte (&Frame[2], !CrcEnabled);
  if (!EFI_ERROR (Status) && CrcEnabled) {
    Status = GetByte (&Crc, TRUE);
    if (!EFI_ERROR (Status) && Crc != Crc8 (Frame, sizeof (Frame))) Status = EFI_CRC_ERROR;
  }
  Stop ();
  if (!EFI_ERROR (Status)) *Value = Frame[2];
  return Status;
}

STATIC EFI_STATUS WriteRegister (UINT8 Register, UINT8 Value)
{
  UINT8 Frame[5] = {0xc8, Register, Value, 0, 0};
  UINTN Index;
  EFI_STATUS Status;
  Frame[3] = Crc8 (Frame, 3);
  // MT6360 requires one padding byte after the CRC on writes.
  Status = Start ();
  for (Index = 0; Index < sizeof (Frame) && !EFI_ERROR (Status); Index++) Status = PutByte (Frame[Index]);
  Stop ();
  return Status;
}

STATIC EFI_STATUS UpdateLdo (UINT8 Register, UINT8 Mask, UINT8 Value)
{
  UINT8 Before, After;
  EFI_STATUS Status = ReadRegister (0x64, Register, &Before, TRUE);
  if (EFI_ERROR (Status)) return Status;
  Value = (UINT8)((Before & ~Mask) | (Value & Mask));
  Status = WriteRegister (Register, Value);
  if (EFI_ERROR (Status)) return Status;
  Status = ReadRegister (0x64, Register, &After, TRUE);
  if (!EFI_ERROR (Status) && (After & Mask) != (Value & Mask)) Status = EFI_DEVICE_ERROR;
  return Status;
}

STATIC VOID RestoreBits (UINTN Address, UINT32 Mask, UINT32 Value)
{
  MmioWrite32 (Address + 8, Mask & ~Value);
  MmioWrite32 (Address + 4, Mask & Value);
}

EFI_STATUS SdPowerOn (VOID)
{
  UINT32 Mode, Dir, Out, Ies, Pu, Pd;
  UINT8 Id, Vmc, Vmch;
  EFI_STATUS Status;
  Mode = MmioRead32 (GPIO + 0x330);
  Dir = MmioRead32 (GPIO);
  Out = MmioRead32 (GPIO + 0x100);
  Ies = MmioRead32 (PAD + 0x40);
  Pu = MmioRead32 (PAD + 0x80);
  Pd = MmioRead32 (PAD + 0x60);
  Release (PINS);
  MmioWrite32 (GPIO + 0x108, PINS); // Output latch always zero; never drive high.
  MmioWrite32 (PAD + 0x44, PAD_BITS);
  MmioWrite32 (PAD + 0x68, PAD_BITS);
  MmioWrite32 (PAD + 0x84, PAD_BITS);
  MmioWrite32 (GPIO + 0x338, MODES);
  MicroSecondDelay (100);
  Status = High (PINS) ? EFI_SUCCESS : EFI_NOT_READY;
  if (!EFI_ERROR (Status)) Status = ReadRegister (0x34, 0, &Id, FALSE);
  if (!EFI_ERROR (Status) && (Id & 0xf0) != 0x50) Status = EFI_UNSUPPORTED;
  // Only the two SD rails are changed, after verifying chip identity and CRC.
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x05, 0x40, 0);
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x0b, 0x40, 0);
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x0c, 0x40, 0);
  if (!EFI_ERROR (Status)) {
    MicroSecondDelay (5000);
    Status = UpdateLdo (0x09, 0xff, 0xaa); // LDO3 VMC: 3.0 V
  }
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x0f, 0x7f, 0x2a); // LDO5 VMCH: 3.0 V
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x0b, 0x40, 0x40);
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x0c, 0x40, 0x40); // SD detection
  if (!EFI_ERROR (Status)) Status = UpdateLdo (0x05, 0x40, 0x40);
  if (!EFI_ERROR (Status)) {
    MicroSecondDelay (10000);
    Status = ReadRegister (0x64, 0x05, &Vmc, TRUE);
    if (!EFI_ERROR (Status)) Status = ReadRegister (0x64, 0x0b, &Vmch, TRUE);
    if (!EFI_ERROR (Status) && ((Vmc & 4) == 0 || (Vmch & 4) == 0)) Status = EFI_NOT_READY;
  }
  Release (PINS);
  RestoreBits (GPIO + 0x100, PINS, Out);
  RestoreBits (GPIO + 0x330, MODES, Mode);
  RestoreBits (GPIO, PINS, Dir);
  RestoreBits (PAD + 0x40, PAD_BITS, Ies);
  RestoreBits (PAD + 0x80, PAD_BITS, Pu);
  RestoreBits (PAD + 0x60, PAD_BITS, Pd);
  return Status;
}
