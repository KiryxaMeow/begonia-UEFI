// SPDX-License-Identifier: BSD-2-Clause-Patent
// Minimal MT6785 eMMC clock tree. Register facts verified with Xiaomi's
// begonia-r-oss drivers/clk/mediatek/clk-mt6785.c, not the MT6768 clock tree.
#include <Uefi.h>
#include <Library/ClockImplLib.h>

enum {
  CLK26M, MAINPLL, UNIV2PLL, MSDCPLL,
  MAINPLL_D4, MAINPLL_D6, UNIVPLL_D8, UNIVPLL_D16, MSDCPLL_D2,
  MSDC_HCLK, MSDC_CLK, INFRA_MSDC, INFRA_MSDC_SCK, INFRA_MSDC_SELF
};

STATIC CONST UINT32 mHclkParents[] = {CLK26M, MAINPLL_D4, MAINPLL_D6};
STATIC CONST UINT32 mMsdcParents[] = {
  CLK26M, MSDCPLL, MSDCPLL_D2, UNIVPLL_D16, MAINPLL_D6, UNIVPLL_D8
};

#define PLL_ENTRY(_Id, _Name, _Offset, _Reset) { \
  .Id = _Id, .Name = _Name, .Controller = ClkApMixed, .Type = ClockTypePll, \
  .Pll = {.BaseOffset = _Offset, .PowerOffset = _Offset + 12, \
    .EnMask = BIT0, .ResetBarMask = _Reset, \
    .PostDivOffset = _Offset + 4, .PostDivShift = 24, \
    .FMax = 3800000000ULL, .FMin = 1500000000ULL, \
    .PcwOffset = _Offset + 4, .PcwShift = 0, .PcwBits = 22, \
    .PcwiBits = 8, .Parent = CLK26M}}

#define FACTOR_ENTRY(_Id, _Name, _ParentId, _Divisor) { \
  .Id = _Id, .Name = _Name, .Type = ClockTypeFactors, \
  .Factor = {.Parent = _ParentId, .Mult = 1, .Div = _Divisor}}

#define MUX_ENTRY(_Id, _Name, _Shift, _Width, _Gate, _Update, _Parents) { \
  .Id = _Id, .Name = _Name, .Controller = ClkTopCkGen, .Type = ClockTypeMuxGate, \
  .MuxGate = {.MuxOffset = 0x70, .SetOffset = 0x74, .ClearOffset = 0x78, \
    .UpdateOffset = 0x4, .MuxShift = _Shift, .MuxWidth = _Width, \
    .GateShift = _Gate, .UpdateShift = _Update, \
    .Parents = _Parents, .ParentCount = ARRAY_SIZE (_Parents)}}

#define GATE_ENTRY(_Id, _Name, _ParentId, _Set, _Clear, _Status, _Shift) { \
  .Id = _Id, .Name = _Name, .Controller = ClkInfraCfgAo, .Type = ClockTypeGate, \
  .Gate = {.SetOffset = _Set, .ClearOffset = _Clear, .StatusOffset = _Status, \
    .GateShift = _Shift, .Inverted = FALSE, .Parent = _ParentId}}

MTK_CLOCK_DESC gClocks[] = {
  {.Id = CLK26M, .Name = "CLK26M", .Type = ClockTypeFixed, .Fixed = 26000000},
  PLL_ENTRY (MAINPLL, "MAINPLL", 0x230, BIT24),
  PLL_ENTRY (UNIV2PLL, "UNIV2PLL", 0x240, BIT24),
  PLL_ENTRY (MSDCPLL, "MSDCPLL", 0x260, 0),
  FACTOR_ENTRY (MAINPLL_D4, "MAINPLL_D4", MAINPLL, 4),
  FACTOR_ENTRY (MAINPLL_D6, "MAINPLL_D6", MAINPLL, 6),
  // univpll = univ2pll / 2; include that extra divider in these factors.
  FACTOR_ENTRY (UNIVPLL_D8, "UNIVPLL_D8", UNIV2PLL, 8),
  FACTOR_ENTRY (UNIVPLL_D16, "UNIVPLL_D16", UNIV2PLL, 16),
  FACTOR_ENTRY (MSDCPLL_D2, "MSDCPLL_D2", MSDCPLL, 2),
  MUX_ENTRY (MSDC_HCLK, "TOP_MSDC50_0_HCLK", 16, 2, 23, 22, mHclkParents),
  MUX_ENTRY (MSDC_CLK, "TOP_MSDC50_0", 24, 3, 31, 23, mMsdcParents),
  GATE_ENTRY (INFRA_MSDC, "INFRA_MSDC0", MSDC_HCLK, 0x88, 0x8C, 0x94, 2),
  GATE_ENTRY (INFRA_MSDC_SCK, "INFRA_MSDC0_SRC", MSDC_CLK, 0x88, 0x8C, 0x94, 6),
  GATE_ENTRY (INFRA_MSDC_SELF, "INFRA_MSDC0_SELF", MSDC_CLK, 0xC0, 0xC4, 0xC8, 0)
};

UINTN gClockCount = ARRAY_SIZE (gClocks);
