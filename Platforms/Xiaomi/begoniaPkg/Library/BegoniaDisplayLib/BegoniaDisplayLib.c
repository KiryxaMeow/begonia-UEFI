// SPDX-License-Identifier: BSD-2-Clause-Patent
// Register layout: Xiaomi begonia-r-oss mt6785 ddp_reg_ovl.h and clk-mt6785.c.
#include <Library/BegoniaDisplayLib.h>
#include <Library/IoLib.h>

STATIC BEGONIA_DISPLAY mDisplay;
STATIC BOOLEAN mProbed;

CONST BEGONIA_DISPLAY *
BegoniaGetDisplay (VOID)
{
  UINT32 Gates;
  UINT32 Engine;
  UINT32 Layer;
  UINT32 LayerCount;
  UINT32 Active;
  UINT32 Control;
  UINT32 Format;
  UINT32 Bpp;
  UINT32 Pitch;
  UINT32 Size;
  UINT32 Flips;
  UINT64 Base;
  UINT64 Length;
  UINT64 Offset;
  UINTN  Ovl;
  UINTN  Reg;

  if (mProbed) {
    return mDisplay.Base != 0 ? &mDisplay : NULL;
  }
  mProbed = TRUE;
  Gates = MmioRead32 (0x14000100);
  for (Engine = 0; Engine < 3; Engine++) {
    // Do not touch an overlay engine whose MM clock is gated.
    if ((Gates & (1U << (20 + Engine))) != 0) {
      continue;
    }
    Ovl = 0x14008000 + Engine * 0x1000;
    Active = MmioRead32 (Ovl + 0x2C);
    LayerCount = Engine == 0 ? 4 : 2;
    // Prefer the highest enabled physical layer (top of this composition).
    for (Layer = LayerCount; Layer-- > 0;) {
      if ((Active & (1U << Layer)) == 0) {
        continue;
      }
      Reg = Ovl + Layer * 0x20;
      Control = MmioRead32 (Reg + 0x30);
      Format = (Control >> 12) & 0xF;
      Flips = Control & (BIT9 | BIT10);
      Bpp = Format == 0 ? 2 : (Format == 1 ? 3 : 4);
      Pitch = MmioRead32 (Reg + 0x44) & 0xFFFF;
      Size = MmioRead32 (Reg + 0x38);
      // Only linear RGB memory. Never mistake compressed, secure, clipped,
      // high-bit-depth, or DIM layers for a CPU-accessible framebuffer.
      if (Format > 3 ||
          (Control & (BIT25 | BIT28 | BIT29 | BIT30 | BIT31)) != 0 ||
          (Flips != 0 && Flips != (BIT9 | BIT10)) ||
          (MmioRead32 (Ovl + 0x24) & ((1U << (4 + Layer)) | (1U << (8 + Layer)))) != 0 ||
          (MmioRead32 (Ovl + 0xFC0) & (1U << Layer)) != 0 ||
          (MmioRead32 (Ovl + 0x2D0) & (3U << (4 * Layer))) != 0 ||
          (MmioRead32 (Reg + 0x40) & 0xF) != 0 ||
          MmioRead32 (Reg + 0x48) != 0 || MmioRead32 (Reg + 0x4C) != 0 ||
          MmioRead32 (Reg + 0x3C) != 0 ||
          (Size & 0x1FFF) != 1080 || ((Size >> 16) & 0x1FFF) != 2340 ||
          Pitch < 1080 * Bpp || Pitch > 8192 || Pitch % Bpp != 0) {
        continue;
      }
      Base = MmioRead32 (Reg + 0xF40);
      if (Flips != 0) {
        // MTK stores the LAST BYTE of the rectangle for 180-degree scanout.
        Offset = (UINT64)(2340 - 1) * Pitch + 1080 * Bpp - 1;
        if (Base < Offset) {
          continue;
        }
        Base -= Offset;
      }
      Length = ALIGN_VALUE ((UINT64)Pitch * 2340, 4096);
      if (Base < 0x44000000 || (Base & 4095) != 0 || Base + Length > 0xC0000000) {
        continue;
      }
      mDisplay.Base = Base;
      mDisplay.Length = Length;
      mDisplay.Ovl = Ovl;
      mDisplay.Layer = Layer;
      mDisplay.Pitch = Pitch;
      mDisplay.Width = 1080;
      mDisplay.Height = 2340;
      mDisplay.BytesPerPixel = Bpp;
      mDisplay.Control = Control;
      mDisplay.Rotated = Flips != 0;
      return &mDisplay;
    }
  }
  return NULL;
}
