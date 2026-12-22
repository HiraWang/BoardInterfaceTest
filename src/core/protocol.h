#pragma once

// IQC PCB component test protocol V1.0 (FUNC_FLOW_APP = 0x44), see docs/PROTOCOL.md.
// This is the only place on the PC side that defines command codes, status codes and payload sizes.

#include <cstddef>
#include <cstdint>

namespace bt::proto {

constexpr uint8_t kFuncFlowApp = 0x44;

// Sub-commands (SCMD).
namespace scmd {
constexpr uint8_t kPowerStatus = 0x10;
constexpr uint8_t kI2cTransfer = 0x11;
constexpr uint8_t kTecRead = 0x13;
constexpr uint8_t kGpioWrite = 0x14;
constexpr uint8_t kGpioRead = 0x15;
constexpr uint8_t kI2cScan = 0x17;
constexpr uint8_t kI2cPing = 0x18;
constexpr uint8_t kPca9685Set = 0x20;
constexpr uint8_t kMcp23017Set = 0x21;
constexpr uint8_t kMcp23017ReadIn = 0x22;
constexpr uint8_t kMprlsRead = 0x23;
constexpr uint8_t kSht41Read = 0x24;
constexpr uint8_t kNpiRead = 0x25;
constexpr uint8_t kTca9548Test = 0x26;
constexpr uint8_t kAds1015ReadCh = 0x27;
}  // namespace scmd

// STATUS byte of a response frame. Only kOk means success, any other value is a failure.
namespace status {
constexpr uint8_t kOk = 0x00;
constexpr uint8_t kErrHw = 0x02;
}  // namespace status

// RESP_PAYLOAD sizes of the commands the QC runner decodes. A longer reply is accepted, the extra bytes are ignored.
namespace resp_size {
constexpr size_t kPowerStatus = 11;  // V24 V12 V5 V3V3 ORIN_V (uint16 mV each), ORIN_OK (uint8)
constexpr size_t kGpioWrite = 0;
constexpr size_t kI2cPing = 1;         // ACK_OK flag
constexpr size_t kPca9685Set = 1;      // OK flag
constexpr size_t kMcp23017Set = 1;     // OK flag
constexpr size_t kMcp23017ReadIn = 1;  // GPB value
constexpr size_t kMprlsRead = 5;       // PSI_x100 (int32), STATUS (uint8, same codes as proto::status)
constexpr size_t kSht41Read = 4;       // TEMP_x100 (int16), RH_x100 (uint16)
constexpr size_t kNpiRead = 3;         // RAW14 (uint16), BRIDGE_ST (uint8, same codes as proto::status)
constexpr size_t kTca9548Test = 2;     // OK flag, MASK_RB
constexpr size_t kAds1015ReadCh = 4;   // MV (int16), RAW12 (int16)
}  // namespace resp_size

// Frame layout: [ADDR][FUNC][LEN][body: LEN bytes][CRC16_L][CRC16_H]
//   request body:  [SCMD][SEQ_H][SEQ_L][PAYLOAD...]
//   response body: [SCMD][SEQ_H][SEQ_L][STATUS][RESP_PAYLOAD...]
// LEN counts the body only, i.e. the bytes between LEN and the CRC.
constexpr size_t kHeaderSize = 3;  // ADDR FUNC LEN
constexpr size_t kCrcSize = 2;
constexpr size_t kRequestBodyMin = 3;   // SCMD SEQ_H SEQ_L
constexpr size_t kResponseBodyMin = 4;  // SCMD SEQ_H SEQ_L STATUS
constexpr size_t kMaxBodySize = 255;    // LEN is one byte

// Slave address of the main board: (1 + (MOD_ID % 7) * 31 + (MCU_ID % 31)) & 0xFF.
constexpr uint8_t SlaveAddress(uint8_t modId, uint8_t mcuId) {
    return static_cast<uint8_t>((1 + (modId % 7) * 31 + (mcuId % 31)) & 0xFF);
}

const char* CommandName(uint8_t scmd);  // "POWER_STATUS", or "?" for an unknown code
const char* StatusName(uint8_t code);   // "OK", "ERR_HW", or "?" for an unknown code

}  // namespace bt::proto
