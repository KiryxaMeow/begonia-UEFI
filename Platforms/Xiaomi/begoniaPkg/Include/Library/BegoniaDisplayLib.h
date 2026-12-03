// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef BEGONIA_DISPLAY_LIB_H
#define BEGONIA_DISPLAY_LIB_H
#include <Base.h>

typedef struct {
  UINT64 Base;
  UINT64 Length;
  UINTN  Ovl;
  UINT32 Layer;
  UINT32 Pitch;
  UINT32 Width;
  UINT32 Height;
  UINT32 BytesPerPixel;
  UINT32 Control;
  BOOLEAN Rotated;
} BEGONIA_DISPLAY;

// No allocation, logging, register writes, or dependency on the memory map.
// NULL means no supported live scanout was found. Cached for each module.
CONST BEGONIA_DISPLAY *BegoniaGetDisplay (VOID);
#endif
