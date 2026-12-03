// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Library/BegoniaBootMemory.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiLib.h>

VOID DiagnoseMemory (VOID)
{
  CONST volatile BEGONIA_BOOT_HANDOFF *H = (VOID *)(UINTN)BEGONIA_HANDOFF_ADDRESS;
  EFI_MEMORY_DESCRIPTOR *Map, *D;
  EFI_STATUS Status = EFI_OUT_OF_RESOURCES;
  UINTN Size, Capacity = 4096, Key, Stride = 0, Attempt, Offset;
  UINT32 Version;
  UINT64 Total = 0, Largest = 0;
  CONST CHAR16 *Reason;

  switch (H->Magic == BEGONIA_HANDOFF_MAGIC ? H->Status : BegoniaRamNoHandoff) {
    case BegoniaRamExpanded: Reason = L"live LK map accepted"; break;
    case BegoniaRamBadPointer: Reason = L"DTB pointer outside supported window"; break;
    case BegoniaRamBadFdt: Reason = L"invalid or unsupported DTB"; break;
    case BegoniaRamNotLive: Reason = L"missing live initrd/reservations"; break;
    case BegoniaRamBadLayout: Reason = L"inconsistent memory/reservations"; break;
    case BegoniaRamTooManyRanges: Reason = L"too many memory ranges"; break;
    case BegoniaRamNoExtra: Reason = L"no additional usable RAM"; break;
    default: Reason = L"no LK handoff captured"; break;
  }
  Print (L"RAM: %s\r\n", Reason);
  Print (L"RAM cap: %lu MiB physical window\r\n", (BEGONIA_EXTRA_RAM_LIMIT - 0x40000000ULL) >> 20);
  if (H->Magic == BEGONIA_HANDOFF_MAGIC) {
    Print (L"LK DTB: 0x%lx; added: %lu MiB\r\n", H->Dtb, H->AddedBytes >> 20);
  }
  for (Attempt = 0; Attempt < 4 && Capacity <= 0x100000; Attempt++) {
    Map = AllocatePool (Capacity);
    if (Map == NULL) { break; }
    Size = Capacity;
    Status = gBS->GetMemoryMap (&Size, Map, &Key, &Stride, &Version);
    if (!EFI_ERROR (Status)) {
      if (Size > Capacity || Stride < sizeof (*D) || Size % Stride != 0) {
        Status = EFI_DEVICE_ERROR;
      } else {
        for (Offset = 0; Offset < Size; Offset += Stride) {
          D = (VOID *)((UINT8 *)Map + Offset);
          if (D->Type == EfiConventionalMemory) {
            Total += D->NumberOfPages;
            Largest = MAX (Largest, D->NumberOfPages);
          }
        }
      }
    }
    FreePool (Map);
    if (Status != EFI_BUFFER_TOO_SMALL) { break; }
    // Headroom for the next pool allocation's map entries; bounded arithmetic.
    if (Size > 0xF0000) { break; }
    Capacity = Size + 4096;
  }
  if (EFI_ERROR (Status)) {
    Print (L"GetMemoryMap: %r\r\n", Status);
  } else {
    Print (L"Free RAM: %lu MiB; largest region: %lu MiB\r\n", Total >> 8, Largest >> 8);
  }
}
