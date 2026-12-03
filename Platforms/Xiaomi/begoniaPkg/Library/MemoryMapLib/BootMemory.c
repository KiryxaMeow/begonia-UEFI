// SPDX-License-Identifier: BSD-2-Clause-Patent
// Consume LK's final DT, never the unmodified DT packaged in boot.img.
#include <Library/BegoniaBootMemory.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BaseLib.h>
#include <Library/FdtLib.h>

#define MAX_BANKS 32
#define MAX_RESERVED 128
#define PAGE_MASK 4095ULL

STATIC UINT32 Be32 (CONST VOID *Pointer)
{
  CONST UINT8 *P = Pointer;
  return ((UINT32)P[0] << 24) | ((UINT32)P[1] << 16) | ((UINT32)P[2] << 8) | P[3];
}

STATIC UINT64 Be64 (CONST VOID *Pointer)
{
  CONST UINT8 *P = Pointer;
  return ((UINT64)Be32 (P) << 32) | Be32 (P + 4);
}

STATIC BOOLEAN AddRange (BEGONIA_RAM_RANGE *Ranges, UINTN *Count,
                        UINTN Limit, UINT64 Base, UINT64 Size)
{
  if (Size == 0 || Base > MAX_UINT64 - Size || *Count >= Limit) {
    return FALSE;
  }
  Ranges[*Count].Base = Base;
  Ranges[*Count].End = Base + Size;
  (*Count)++;
  return TRUE;
}

STATIC BOOLEAN StringIs (CONST VOID *P, INT32 Length, CONST CHAR8 *S)
{
  return P != NULL && Length == (INT32)AsciiStrLen (S) + 1 &&
         CompareMem (P, S, (UINTN)Length) == 0;
}

STATIC BOOLEAN Scalar (CONST VOID *Fdt, INT32 Node, CONST CHAR8 *Name, UINT64 *Value)
{
  INT32 Length;
  CONST VOID *P = FdtGetProp (Fdt, Node, Name, &Length);
  if (P == NULL || (Length != 4 && Length != 8)) {
    return FALSE;
  }
  *Value = Length == 8 ? Be64 (P) : Be32 (P);
  return TRUE;
}

STATIC BOOLEAN RegRanges (CONST VOID *Fdt, INT32 Node,
                          BEGONIA_RAM_RANGE *Ranges, UINTN *Count, UINTN Limit)
{
  INT32 Length;
  CONST UINT8 *P = FdtGetProp (Fdt, Node, "reg", &Length);
  INT32 Offset;
  if (P == NULL || Length <= 0 || Length % 16 != 0) {
    return FALSE;
  }
  for (Offset = 0; Offset < Length; Offset += 16) {
    if (!AddRange (Ranges, Count, Limit, Be64 (P + Offset), Be64 (P + Offset + 8))) {
      return FALSE;
    }
  }
  return TRUE;
}

UINT32 BegoniaParseBootMemory (
  CONST VOID *Fdt, UINTN Available, UINT64 Physical,
  UINT64 FrameBase, UINT64 FrameSize,
  BEGONIA_RAM_RANGE *Output, UINTN *Count)
{
  BEGONIA_RAM_RANGE Banks[MAX_BANKS], Reserved[MAX_RESERVED];
  UINTN BankCount = 0, ReservedCount = 0, FixedCount, I, J;
  UINT32 Total, Structure, StructureSize;
  INT32 Node, Depth, Length, ReservedNode, Chosen;
  INTN Number;
  CONST VOID *P;
  UINT64 Start, End, Base, Size, Cursor, Next, Stop;
  BOOLEAN Covered = FALSE;

  *Count = 0;
  // Header reads themselves must fit the caller's known accessible window.
  if (Fdt == NULL || Available < 40 || Be32 (Fdt) != 0xD00DFEED) {
    return BegoniaRamBadFdt;
  }
  Total = Be32 ((CONST UINT8 *)Fdt + 4);
  if (Total < 40 || Total > Available || Total > BEGONIA_FDT_MAX_SIZE ||
      Be32 ((CONST UINT8 *)Fdt + 20) != 17 ||
      FdtCheckHeader (Fdt) != 0 || FdtAddressCells (Fdt, 0) != 2 ||
      FdtSizeCells (Fdt, 0) != 2) {
    return BegoniaRamBadFdt;
  }
  // The shipped static tree has no initrd range. LK inserts both properties.
  Chosen = FdtPathOffset (Fdt, "/chosen");
  if (Chosen < 0 || !Scalar (Fdt, Chosen, "linux,initrd-start", &Start) ||
      !Scalar (Fdt, Chosen, "linux,initrd-end", &End) ||
      Start < BEGONIA_EXTRA_RAM_BASE || End <= Start || End > 0x100000000ULL) {
    return BegoniaRamNotLive;
  }

  Number = FdtGetNumberOfReserveMapEntries (Fdt);
  if (Number < 0 || Number > MAX_RESERVED - 3) {
    return BegoniaRamBadFdt;
  }
  for (I = 0; I < (UINTN)Number; I++) {
    if (FdtGetReserveMapEntry (Fdt, (INTN)I, &Base, &Size) != 0 ||
        !AddRange (Reserved, &ReservedCount, MAX_RESERVED, Base, Size)) {
      return BegoniaRamBadLayout;
    }
  }
  ReservedNode = FdtPathOffset (Fdt, "/reserved-memory");
  if (ReservedNode < 0 || FdtAddressCells (Fdt, ReservedNode) != 2 ||
      FdtSizeCells (Fdt, ReservedNode) != 2) {
    return BegoniaRamBadLayout;
  }
  P = FdtGetProp (Fdt, ReservedNode, "ranges", &Length);
  if (P == NULL || Length != 0) {
    return BegoniaRamBadLayout; // Do not guess translated reservation addresses.
  }
  Node = -1;
  Depth = -1;
  while ((Node = FdtNextNode (Fdt, Node, &Depth)) >= 0 && Depth >= 0) {
    if (Depth > 32) {
      return BegoniaRamBadFdt;
    }
    P = FdtGetProp (Fdt, Node, "device_type", &Length);
    if (Depth == 1 && StringIs (P, Length, "memory")) {
      P = FdtGetProp (Fdt, Node, "status", &Length);
      if (P != NULL && !StringIs (P, Length, "okay") && !StringIs (P, Length, "ok")) {
        continue;
      }
      if (!RegRanges (Fdt, Node, Banks, &BankCount, MAX_BANKS)) {
        return BegoniaRamBadLayout;
      }
    }
    if (Depth == 2 && FdtParentOffset (Fdt, Node) == ReservedNode) {
      P = FdtGetProp (Fdt, Node, "reg", &Length);
      if (P != NULL) {
        // Even disabled/reusable fixed reservations remain excluded.
        if (!RegRanges (Fdt, Node, Reserved, &ReservedCount, MAX_RESERVED - 3)) {
          return BegoniaRamBadLayout;
        }
      } else if (Length != -FDT_ERR_NOTFOUND) {
        return BegoniaRamBadFdt;
      }
      // size-only nodes request an allocation by the OS. They do not name
      // occupied physical memory; alloc-ranges is not a fixed reservation.
    }
  }
  if (Node < 0 && Node != -FDT_ERR_NOTFOUND) {
    return BegoniaRamBadFdt;
  }
  // fdt_next_node stops after END_NODE for the root. Require the final END
  // token as well, rather than accepting a second root or a truncated tree.
  Structure = Be32 ((CONST UINT8 *)Fdt + 8);
  StructureSize = Be32 ((CONST UINT8 *)Fdt + 36);
  if (Node < 0 || StructureSize < 4 || (UINT32)Node > StructureSize - 4) {
    return BegoniaRamBadFdt;
  }
  while (Be32 ((CONST UINT8 *)Fdt + Structure + (UINT32)Node) == 4 &&
         (UINT32)Node < StructureSize - 4) {
    Node += 4;
  }
  if (Be32 ((CONST UINT8 *)Fdt + Structure + (UINT32)Node) != 9) {
    return BegoniaRamBadFdt;
  }
  FixedCount = ReservedCount;
  if (FixedCount == 0 || BankCount == 0) {
    return BegoniaRamNotLive;
  }
  if (!AddRange (Reserved, &ReservedCount, MAX_RESERVED, Physical, Total) ||
      !AddRange (Reserved, &ReservedCount, MAX_RESERVED, Start, End - Start) ||
      (FrameSize != 0 && !AddRange (Reserved, &ReservedCount, MAX_RESERVED, FrameBase, FrameSize))) {
    return BegoniaRamBadLayout;
  }
  // Reject overlapping/duplicated banks and trees that do not describe the
  // already-running firmware. Keep the original SEC heap unchanged.
  for (I = 0; I < BankCount; I++) {
    if (Banks[I].Base <= 0x40000000ULL && Banks[I].End >= BEGONIA_EXTRA_RAM_BASE) {
      Covered = TRUE;
    }
    for (J = I + 1; J < BankCount; J++) {
      if (Banks[I].Base < Banks[J].End && Banks[J].Base < Banks[I].End) {
        return BegoniaRamBadLayout;
      }
    }
  }
  if (!Covered) {
    return BegoniaRamBadLayout;
  }
  for (I = 0; I < FixedCount; I++) {
    if (Reserved[I].Base < BEGONIA_EXTRA_RAM_BASE && Reserved[I].End > 0x40000000ULL) {
      return BegoniaRamBadLayout;
    }
  }
  // Sweep each bank against the union of reservations. No allocations, no
  // RAM probing, and no assumptions about the phone's 4/6/8 GB variant.
  for (I = 0; I < BankCount; I++) {
    Cursor = MAX (Banks[I].Base, BEGONIA_EXTRA_RAM_BASE);
    Stop = MIN (Banks[I].End, BEGONIA_EXTRA_RAM_LIMIT);
    while (Cursor < Stop) {
      Next = Stop;
      End = Cursor;
      for (J = 0; J < ReservedCount; J++) {
        if (Reserved[J].Base <= Cursor && Reserved[J].End > End) {
          End = Reserved[J].End;
        } else if (Reserved[J].Base > Cursor && Reserved[J].Base < Next) {
          Next = Reserved[J].Base;
        }
      }
      if (End > Cursor) {
        Cursor = End;
        continue;
      }
      Base = (Cursor + PAGE_MASK) & ~PAGE_MASK;
      End = Next & ~PAGE_MASK;
      if (Base < End && !AddRange (Output, Count, BEGONIA_MAX_RAM_RANGES, Base, End - Base)) {
        *Count = 0;
        return BegoniaRamTooManyRanges;
      }
      Cursor = Next;
    }
  }
  return *Count != 0 ? BegoniaRamExpanded : BegoniaRamNoExtra;
}
