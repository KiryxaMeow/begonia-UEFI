// SPDX-License-Identifier: BSD-2-Clause-Patent
DefinitionBlock ("DSDT.aml", "DSDT", 2, "MTK   ", "MT6785  ", 0x6785)
{
    Scope (\_SB)
    {
        Device (CPU0)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
        }
    }
}
