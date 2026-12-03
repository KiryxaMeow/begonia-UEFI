// SPDX-License-Identifier: BSD-2-Clause-Patent
// MT6785 addresses come from the supplied begonia stock DTB.
#include <Library/MemoryMapLib.h>
#include <Library/IoLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BegoniaDisplayLib.h>
#include <Library/BegoniaBootMemory.h>

STATIC CONST EFI_MEMORY_REGION_DESCRIPTOR mTemplate[] = {
  // Retain the proven SEC heap; append RAM from LK's live DT below.
  {"UEFI Stack",         0x40000000, 0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"Boot handoff",       0x40040000, 0x00001000, AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_BACK},
  {"UEFI FD",            0x40080000, 0x00200000, AddMem, SYS_MEM, SYS_MEM_CAP, BsData, WRITE_BACK},
  {"DXE Heap",           0x40280000, 0x03C00000, AddMem, SYS_MEM, SYS_MEM_CAP, Conv,   WRITE_BACK},
  {"GIC Distributor",    0x0C000000, 0x00040000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"GIC Redistributors", 0x0C040000, 0x00200000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Top Ck Gen",         0x10000000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Infra Cfg AO",       0x10001000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Pinctrl",            0x10005000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"WatchDog Timer",     0x10007000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"AP Mixed",           0x1000C000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"PMIC Wrapper",       0x1000D000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Keypad",             0x10010000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"EMI",                0x10219000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"UART0",              0x11002000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"MSDC-0",             0x11230000, 0x00010000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"UFS HCI",            0x11270000, 0x00003000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"MSDC-1",             0x11240000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"MSDC Top-1",         0x11E10000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"IOCFG RM",           0x11C20000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"IOCFG LT",           0x11F20000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"IOCFG RT",           0x11EA0000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"MSDC Top-0",         0x11F50000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display Clocks",     0x14000000, 0x00001000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display OVL",        0x14008000, 0x00003000, AddDev, MMAP_IO, UNCACHEABLE, MmIO, NS_DEVICE},
  {"Display Reserved",   0,          0,          AddMem, MEM_RES, SYS_MEM_CAP, Reserv, WRITE_THROUGH}
};

// SEC executes in place without a PE loader to materialize a large BSS tail.
// Force this array into initialized raw data; replace the placeholder before
// use. check_sec_state.py checks all SEC state against the packaged FD.
STATIC EFI_MEMORY_REGION_DESCRIPTOR gMemoryDescriptor[ARRAY_SIZE (mTemplate) + BEGONIA_MAX_RAM_RANGES] = {
  { .Name = "SEC XIP storage" }
};
STATIC BOOLEAN mInitialized;
STATIC UINT8 mCount;

VOID
GetMemoryMap (
  OUT EFI_MEMORY_REGION_DESCRIPTOR **MemoryDescriptor,
  OUT UINT8                         *MemoryDescriptorCount)
{
  CONST BEGONIA_DISPLAY *Display;
  UINTN  Index;
  UINTN  Count = ARRAY_SIZE (mTemplate);
  UINTN  ExtraCount = 0;
  BEGONIA_RAM_RANGE Extra[BEGONIA_MAX_RAM_RANGES];
  volatile BEGONIA_BOOT_HANDOFF *Handoff = (VOID *)(UINTN)BEGONIA_HANDOFF_ADDRESS;
  UINT64 Dtb;
  UINT32 Status;

  // Keep a stable map: MemoryPeim sorts it, and DEBUG logging may look up
  // regions while the caller is walking that sorted array.
  if (mInitialized) {
    *MemoryDescriptor = gMemoryDescriptor;
    *MemoryDescriptorCount = mCount;
    return;
  }
  CopyMem (gMemoryDescriptor, mTemplate, sizeof (mTemplate));

  // LK initialized the panel. Discover its scanout buffer rather than copying
  // lancelot's fixed framebuffer, which can overlap begonia's secure memory.
  Display = BegoniaGetDisplay ();
  for (Index = 0; Index < Count; Index++) {
    if (AsciiStrCmp (gMemoryDescriptor[Index].Name, "Display Reserved") == 0) {
      break;
    }
  }

  if (Display != NULL) {
    gMemoryDescriptor[Index].Address = Display->Base;
    gMemoryDescriptor[Index].Length  = Display->Length;
  } else if (Index + 1 == Count) {
    // The omitted entry stays last when MemoryPeim sorts the returned entries.
    Count--;
  }
  if (Handoff->Magic == BEGONIA_HANDOFF_MAGIC) {
    Dtb = Handoff->Dtb;
    Status = Handoff->Status;
    // MemoryMapLib is linked independently into SEC and some DXE modules.
    // Cache the accepted ranges in the reserved handoff page: later modules
    // must never dereference the now-unmapped original LK DTB.
    if (Status == BegoniaRamNoHandoff) {
      Status = BegoniaRamBadPointer;
      Handoff->AddedBytes = 0;
      Handoff->RangeCount = 0;
      // LK normally puts the tree at 0x4BC80000. Accept its actual x0 only
      // inside the low DRAM window before enabling the MMU. Never scan RAM.
      if ((Dtb & 7) == 0 && Dtb >= BEGONIA_EXTRA_RAM_BASE && Dtb <= 0x80000000ULL - BEGONIA_FDT_MAX_SIZE) {
        Status = Display == NULL ? BegoniaRamBadLayout :
          BegoniaParseBootMemory ((VOID *)(UINTN)Dtb, BEGONIA_FDT_MAX_SIZE, Dtb,
                                 Display->Base, Display->Length, Extra, &ExtraCount);
        if (Status == BegoniaRamExpanded) {
          CopyMem ((VOID *)Handoff->Ranges, Extra, ExtraCount * sizeof (Extra[0]));
          Handoff->RangeCount = (UINT32)ExtraCount;
          for (Index = 0; Index < ExtraCount; Index++) {
            Handoff->AddedBytes += Extra[Index].End - Extra[Index].Base;
          }
        }
      }
      Handoff->Status = Status;
    }
    if (Status == BegoniaRamExpanded && Handoff->RangeCount <= BEGONIA_MAX_RAM_RANGES) {
      ExtraCount = Handoff->RangeCount;
      CopyMem (Extra, (CONST VOID *)Handoff->Ranges, ExtraCount * sizeof (Extra[0]));
      for (Index = 0; Index < ExtraCount; Index++) {
        // Copy the descriptor's full fixed-size name and WB attributes.
        CopyMem (&gMemoryDescriptor[Count], &mTemplate[3], sizeof (mTemplate[3]));
        AsciiStrCpyS (gMemoryDescriptor[Count].Name, MAX_MEMORY_REGION_NAME_LENGTH, "LK usable RAM");
        gMemoryDescriptor[Count].Address = Extra[Index].Base;
        gMemoryDescriptor[Count].Length = Extra[Index].End - Extra[Index].Base;
        Count++;
      }
    }
  }
  mCount = (UINT8)Count;
  mInitialized = TRUE;
  *MemoryDescriptor      = gMemoryDescriptor;
  *MemoryDescriptorCount = (UINT8)Count;
}
