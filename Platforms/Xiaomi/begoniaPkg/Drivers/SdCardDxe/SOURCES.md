# R7 MSDC1 implementation references

This board driver implements a limited read-only SDHC/SDXC Block I/O device.
It does not use the inherited MSDC0/eMMC driver or its SD command negotiation.
There is no UHS/1.8 V switch, DMA, high-speed tuning, write/erase support or
hotplug rescan. Insert the card before boot; reboot to retry after a read error.

Hardware register definitions and board wiring were checked against Xiaomi's
`MiCode/Xiaomi_Kernel_OpenSource`, branch `begonia-r-oss`, and the supplied
stock device tree (`stock-analysis/begonia-stock.dts`). Local reference copies
are in the workspace's `downloads/` directory. The new driver is independently
written around those register/protocol definitions; the reference kernel files
retain their original licenses.

| Reference in that branch | Used for |
| --- | --- |
| `drivers/mmc/host/mediatek/ComboA/mt6785/msdc_cust.c` and `.h` | MSDC1 pads, GPIO134–139, 26 MHz source, 3.0 V card/I/O supplies |
| `drivers/mmc/host/mediatek/ComboA/sd.c` | Native response register order (RESP3 is the high CSD word), command/data polling |
| `drivers/mmc/host/mediatek/ComboA/msdc_tune.c` | Controller tuning initialization context |
| `drivers/clk/mediatek/clk-mt6785.c` | CLK_CFG_6 parent 0, update bit24, INFRA1 MSDC1 bits4/16, INFRA3 self bit1 |
| `drivers/pinctrl/mediatek/pinctrl-mt6785.c` and `pinctrl-mtk-mt6785.h` | GPIO register layout, pad banks, SCL5 GPIO28 / SDA5 GPIO29 |
| `drivers/misc/mediatek/dws/mt6785/k85v1_64.dws` | I2C5 pins and SUBPMIC_LDO address 0x64 |
| `drivers/misc/mediatek/pmic/mt6360/ldo/mt6360_ldo_i2c.c` | Chip identity at 0x34:0, CRC-8 polynomial 0x07, write padding, LDO selectors and enables |
| `drivers/misc/mediatek/pmic/mt6360/inc/mt6360_ldo.h` | LDO3/LDO5 register addresses |
| `arch/arm64/boot/dts/mediatek/cust_mt6785_msdc.dtsi` | MSDC1 board configuration and power supply relationships |

The SD power path uses open-drain software I2C, never drives either bus line
high, checks ACK/CRC and readback, and restores the original I2C pin
configuration on completion or error. Only LDO3 and LDO5 control/voltage
registers are changed. A failed transaction can leave the SD rails partially
configured; the driver reports failure and does not publish a disk.

Read bring-up starts at 26 MHz / (4 * 17), approximately 382 kHz, in one-bit
mode. After reading sector zero, it tries 6.5 MHz and compares another read
against the initial contents. On failure it makes one slow-clock retry. All
controller polls are bounded. Failed published-disk reads invalidate the
medium and require reboot rather than repeatedly probing an unresponsive card.

Host simulations test software behavior and protocol traffic. They cannot
prove the real MT6785 pad, power, clock or controller timing is correct.
