/**
  Copyright (c) 2011-2012, ARM Limited. All rights reserved.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/PlatformSecLib.h>
#include <Library/BegoniaDisplayLib.h>
#include <Library/DebugLib.h>

#include "PlatformRegisters.h"

VOID
DisableWatchDogTimer ()
{
  // Do this before any framebuffer probing or memory-map construction.
  MmioWrite32 (0x10007000, WDT_MODE_KEY);
}

VOID
EnableConstantBlending ()
{
  CONST BEGONIA_DISPLAY *Display = BegoniaGetDisplay ();
  if (Display != NULL) {
    MmioOr32 (Display->Ovl + OVL_PITCH_OFFSET (Display->Layer), OVL_CONST_BLEND);
    DEBUG ((EFI_D_WARN, "BEGONIA R4: 01 platform, OVL=%lx L%u base=%lx pitch=%u bpp=%u rotation=%u\n",
            Display->Ovl, Display->Layer, Display->Base, Display->Pitch,
            Display->BytesPerPixel * 8, Display->Rotated ? 180 : 0));
  } else {
    DEBUG ((EFI_D_ERROR, "BEGONIA R4: 01 platform, no supported framebuffer\n"));
  }
}

VOID
PlatformInitialize ()
{
  // Disable WatchDog Timer
  DisableWatchDogTimer ();

  // Enable Constant Blending
  EnableConstantBlending ();
}
