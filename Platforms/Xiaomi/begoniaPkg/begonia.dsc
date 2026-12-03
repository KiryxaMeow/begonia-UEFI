##
#  Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
#  Copyright (c) 2014, Linaro Limited. All rights reserved.
#  Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
#  Copyright (c) 2018, Bingxing Wang. All rights reserved.
#  Copyright (c) Microsoft Corporation.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################
[Defines]
  PLATFORM_NAME                  = begonia
  PLATFORM_GUID                  = 49E4534D-96AE-57F9-A7EB-14D2FE8D7572
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/begoniaPkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = begoniaPkg/begonia.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 1

  #
  # Begonia uses MT6785 with an MT6359 PMIC.

!include MT6785Pkg/MT6785Pkg.dsc.inc

[PcdsFixedAtBuild]
  gSiliciumPkgTokenSpaceGuid.PcdEnableFfu|FALSE
  # Allow time to release startup-held buttons and enter the boot menu.
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|10
  # Must match BegoniaAcpiTables FILE_GUID so AcpiPlatformDxe finds the tables.
  gEfiMdeModulePkgTokenSpaceGuid.PcdAcpiTableStorageFile|{ 0xBB, 0x04, 0x82, 0xD7, 0xB8, 0x73, 0x82, 0x55, 0x9B, 0x20, 0x94, 0x15, 0x6A, 0x97, 0xDD, 0x67 }
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0x40000000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"Xiaomi"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Note 8 Pro"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"begonia"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"Redmi_Note_8_Pro_begonia"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"Redmi Note 8 Pro"

  #
  # Simple Frame Buffer
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1080
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|2340
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # Storage
  #
  # Begonia uses UFS internally; its removable SD host is MSDC1.
  gMediaTekPkgTokenSpaceGuid.PcdStorageIsEMMC|FALSE

[LibraryClasses]
  PlatformBootOptionsLib|begoniaPkg/Library/PlatformBootOptionsLib/PlatformBootOptionsLib.inf
  BegoniaDisplayLib|begoniaPkg/Library/BegoniaDisplayLib/BegoniaDisplayLib.inf
!if $(TARGET) == DEBUG
  SerialPortLib|begoniaPkg/Library/FrameBufferSerialPortLib/FrameBufferSerialPortLib.inf
!endif
  #
  # Memory Libraries
  #
  MemoryMapLib|begoniaPkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # Input Libraries
  #
  KeypadDeviceLib|begoniaPkg/Library/KeypadDeviceLib/KeypadDeviceLib.inf

[Components]
  begoniaPkg/Applications/EfiLoader/EfiLoader.inf
  #
  # ACPI Tables
  #
  begoniaPkg/AcpiTables/AcpiTables.inf

  begoniaPkg/Drivers/FrameBufferDxe/FrameBufferDxe.inf

  #
  # Input
  #
  SiliciumPkg/Drivers/KeypadDxe/KeypadDxe.inf
  SiliciumPkg/Drivers/KeypadDeviceDxe/KeypadDeviceDxe.inf

[LibraryClasses]
  UefiScsiLib|MdePkg/Library/UefiScsiLib/UefiScsiLib.inf

[PcdsFixedAtBuild]
  gEmbeddedTokenSpaceGuid.PcdDmaDeviceLimit|0xFFFFFFFF

[Components]
  begoniaPkg/Drivers/UfsHostDxe/UfsHostDxe.inf {
    <LibraryClasses>
      DmaLib|EmbeddedPkg/Library/NonCoherentDmaLib/NonCoherentDmaLib.inf
  }
  begoniaPkg/Drivers/UfsReadOnlyPassThruDxe/UfsPassThruDxe.inf
  begoniaPkg/Drivers/SdCardDxe/SdCardDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiBusDxe/ScsiBusDxe.inf
  MdeModulePkg/Bus/Scsi/ScsiDiskDxe/ScsiDiskDxe.inf
