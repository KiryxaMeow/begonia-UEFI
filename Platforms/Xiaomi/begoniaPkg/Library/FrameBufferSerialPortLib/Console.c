// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Library/ArmLib.h>
#include <Library/IoLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/BegoniaDisplayLib.h>
#include <Library/SerialPortLib.h>
#include "Font.h"

STATIC UINT32 mColumn;
STATIC UINT32 mRow;
STATIC CONST UINT64 mFont[] = GLYPH_FONT;

STATIC VOID
WriteUart (CONST UINT8 *Buffer, UINTN Length)
{
  UINTN Index;
  UINTN Tries;
  // INFRACFG_AO_UART0_CG: leave disabled UARTs alone. DLAB must be clear
  // before offset zero can be used as the transmit holding register.
  if ((MmioRead32 (0x10001090) & BIT22) != 0 ||
      (MmioRead32 (0x1100200C) & BIT7) != 0) {
    return;
  }
  // Inherit LK's UART0 clock, pinmux and baud configuration. Never wait
  // indefinitely for an unavailable UART. This is an extra diagnostic sink.
  for (Index = 0; Index < Length; Index++) {
    for (Tries = 0; Tries < 10000; Tries++) {
      if ((MmioRead32 (0x11002014) & BIT5) != 0) {
        break;
      }
    }
    if (Tries == 10000) {
      return;
    }
    MmioWrite32 (0x11002000, Buffer[Index]);
  }
}

STATIC VOID
PutPixel (CONST BEGONIA_DISPLAY *Display, UINT32 X, UINT32 Y, BOOLEAN White)
{
  UINT8 *Pixel;
  UINT32 Byte;
  UINT32 Color;
  if (Display->Rotated) {
    X = Display->Width - 1 - X;
    Y = Display->Height - 1 - Y;
  }
  Pixel = (UINT8 *)(UINTN)Display->Base + Y * Display->Pitch + X * Display->BytesPerPixel;
  Color = White ? 0xFFFFFFFF : 0;
  // Keep alpha opaque even if LK ignores the constant-blend register update.
  if (!White && Display->BytesPerPixel == 4) {
    Color = ((Display->Control >> 12) & 0xF) == 2 ? 0xFF000000 : 0x000000FF;
  }
  for (Byte = 0; Byte < Display->BytesPerPixel; Byte++) {
    Pixel[Byte] = (UINT8)(Color >> (Byte * 8));
  }
}

STATIC VOID
DrawCharacter (CONST BEGONIA_DISPLAY *Display, UINT8 Character)
{
  UINT32 X;
  UINT32 Y;
  UINT32 RowBits;
  UINT32 GlyphRow;
  UINT64 Glyph;
  // 5x12 glyphs at scale 2, in a 12x32 cell. Includes blank cell margins.
  if (Character == '\r') {
    mColumn = 0;
    return;
  }
  if (Character == '\n') {
    mColumn = 0;
    mRow++;
    return;
  }
  if (Character < 32 || Character >= 127) {
    return;
  }
  if (mColumn >= Display->Width / 12) {
    mColumn = 0;
    mRow++;
  }
  if (mRow >= Display->Height / 32) {
    ZeroMem ((VOID *)(UINTN)Display->Base, Display->Pitch * Display->Height);
    mRow = 0;
  }
  Glyph = mFont[Character - 32];
  for (Y = 0; Y < 32; Y++) {
    GlyphRow = Y / 2;
    RowBits = GlyphRow < 6 ? (UINT32)(Glyph >> 32) : (UINT32)Glyph;
    RowBits >>= (GlyphRow % 6) * 5;
    for (X = 0; X < 12; X++) {
      PutPixel (Display, mColumn * 12 + X, mRow * 32 + Y,
                GlyphRow < 12 && X < 10 && ((RowBits >> (X / 2)) & 1) != 0);
    }
  }
  mColumn++;
}

UINTN EFIAPI
SerialPortWrite (IN UINT8 *Buffer, IN UINTN NumberOfBytes)
{
  CONST BEGONIA_DISPLAY *Display;
  UINTN Index;
  BOOLEAN InterruptState;
  if (Buffer == NULL || NumberOfBytes == 0) {
    return 0;
  }
  WriteUart (Buffer, NumberOfBytes);
  Display = BegoniaGetDisplay ();
  if (Display == NULL) {
    return NumberOfBytes;
  }
  InterruptState = ArmGetInterruptState ();
  ArmDisableInterrupts ();
  for (Index = 0; Index < NumberOfBytes; Index++) {
    DrawCharacter (Display, Buffer[Index]);
  }
  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)Display->Base, Display->Pitch * Display->Height);
  if (InterruptState) {
    ArmEnableInterrupts ();
  }
  return NumberOfBytes;
}

RETURN_STATUS EFIAPI SerialPortInitialize (VOID) { return RETURN_SUCCESS; }
UINTN EFIAPI SerialPortRead (OUT UINT8 *Buffer, IN UINTN NumberOfBytes) { return 0; }
BOOLEAN EFIAPI SerialPortPoll (VOID) { return FALSE; }
RETURN_STATUS EFIAPI SerialPortSetControl (IN UINT32 Control) { return RETURN_UNSUPPORTED; }
RETURN_STATUS EFIAPI SerialPortGetControl (OUT UINT32 *Control) { return RETURN_UNSUPPORTED; }
RETURN_STATUS EFIAPI
SerialPortSetAttributes (IN OUT UINT64 *BaudRate, IN OUT UINT32 *ReceiveFifoDepth,
  IN OUT UINT32 *Timeout, IN OUT EFI_PARITY_TYPE *Parity, IN OUT UINT8 *DataBits,
  IN OUT EFI_STOP_BITS_TYPE *StopBits) { return RETURN_UNSUPPORTED; }
