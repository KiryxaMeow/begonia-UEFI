// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef BEGONIA_READ_ONLY_MODE_SENSE_H
#define BEGONIA_READ_ONLY_MODE_SENSE_H
// Apply the firmware's write policy to a successfully completed MODE SENSE
// reply, after DMA unmap / bounce-buffer copy and before notifying its caller.
STATIC VOID MarkModeSenseReadOnly (EFI_EXT_SCSI_PASS_THRU_SCSI_REQUEST_PACKET *Packet)
{
  UINT8 *Cdb = Packet->Cdb;
  UINT8 *Data = Packet->InDataBuffer;
  if (Cdb == NULL || Data == NULL || Packet->HostAdapterStatus != 0 || Packet->TargetStatus != 0 ||
      Packet->DataDirection != EFI_EXT_SCSI_DATA_DIRECTION_READ) return;
  if (Packet->CdbLength >= 6 && Cdb[0] == 0x1a && Packet->InTransferLength >= 4) Data[2] |= 0x80;
  if (Packet->CdbLength >= 10 && Cdb[0] == 0x5a && Packet->InTransferLength >= 8) Data[3] |= 0x80;
}
#endif
