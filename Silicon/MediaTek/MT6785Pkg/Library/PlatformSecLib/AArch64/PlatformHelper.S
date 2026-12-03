//
// Copyright (c) 2012-2013, ARM Limited. All rights reserved.
// SPDX-License-Identifier: BSD-2-Clause-Patent
//

#include <AsmMacroLib.h>
#include <AArch64/AArch64.h>

ASM_FUNC (PlatformAssemblyInitialize)
  // Preserve LK's Linux boot-protocol DTB pointer before x0 is reused.
  // This page is outside the cleared SEC stack and reserved by MemoryMapLib.
  MOV64 (x9, 0x40040000)
  str x0, [x9, #8]
  MOV32 (w10, 0x38475242)
  str w10, [x9]
  str wzr, [x9, #4]
  str xzr, [x9, #16]
  msr daifset, #0xf
  EL1_OR_EL2 (x0)
1:ret
// Switch to EL1
2:mov x0, #(1 << 31)
  msr hcr_el2, x0
  isb

  // LK may enter at EL2 with EL1 control registers still uninitialized.
  // Configure lower-level access BEFORE eret: ArmEnableVFP at EL1 cannot
  // remove EL2 traps, and the UEFI timer library uses the physical counter.
  mov x0, #AARCH64_CPTR_DEFAULT
  msr cptr_el2, x0
  mrs x0, cnthctl_el2
  orr x0, x0, #(CNTHCTL_EL2_EL1PCTEN | CNTHCTL_EL2_EL1PCEN)
  msr cnthctl_el2, x0
  msr cntvoff_el2, xzr
  msr vttbr_el2, xzr

  // Permit the GICv3 system register interface from EL1.
  mrs x0, id_aa64pfr0_el1
  ubfx x0, x0, #24, #4
  cbz x0, 3f
  mrs x0, ICC_SRE_EL2
  orr x0, x0, #0x1
  orr x0, x0, #0x8
  msr ICC_SRE_EL2, x0
  isb
  mrs x0, ICC_SRE_EL2
  tbz x0, #0, 3f
  msr ICH_HCR_EL2, xzr
3:
  // EL1 sees these virtual identification registers while EL2 is present.
  mrs x0, midr_el1
  msr vpidr_el2, x0
  mrs x0, mpidr_el1
  msr vmpidr_el2, x0
  // ARMv8 SCTLR_EL1 RES1 bits; EL1 MMU and caches start disabled.
  MOV32 (x0, 0x30D00800)
  msr sctlr_el1, x0

  msr elr_el2, x30

  mov x0, #0x3C5 // EL1h
  msr spsr_el2, x0
  isb
  eret
