#pragma once

// Provisional text protocol between the PC and each board (Arduino / DUT).
// One command per line, one reply line per command. See docs/PROTOCOL.md.
// This is the single place on the PC side that knows the command spelling; firmware must mirror it.
//
//   request : <COMMAND> [arg ...]\n          numbers: decimal or 0x-hex, payload: hex string, "-" = empty
//   reply   : OK [payload]\n   |   ERR <CODE> [text]\n      (CODE: NACK, TIMEOUT, BAD_CMD, BAD_ARG, BUSY, ...)

#include <cstdint>
#include <cstdio>
#include <string>

#include "core/hex.h"

namespace bt {
namespace proto {

inline std::string num(uint32_t v) { return std::to_string(v); }

inline std::string addr(uint8_t a) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(a));
    return buf;
}

// --- common ---------------------------------------------------------------
inline std::string ping() { return "PING"; }    // -> OK <firmware id>
inline std::string reset() { return "RESET"; }  // clear armed slaves / buffers, keep nothing

// --- I2C ------------------------------------------------------------------
inline std::string i2cSpeed(uint32_t hz) { return "I2C_SPEED " + num(hz); }
// Listen on addr (7-bit). Optional bytes are what the slave answers when the master reads.
inline std::string i2cSlaveArm(uint8_t a, const Bytes& readReply) {
    return "I2C_SLAVE_ARM " + addr(a) + (readReply.empty() ? "" : " " + toHex(readReply));
}
// Returns the bytes the master wrote to us; ERR TIMEOUT if nothing arrived.
inline std::string i2cSlaveFetch(int timeoutMs) { return "I2C_SLAVE_FETCH " + num(static_cast<uint32_t>(timeoutMs)); }
inline std::string i2cMasterWrite(uint8_t a, const Bytes& data) {
    return "I2C_MASTER_WRITE " + addr(a) + " " + toHex(data);
}
inline std::string i2cMasterRead(uint8_t a, size_t len) {
    return "I2C_MASTER_READ " + addr(a) + " " + num(static_cast<uint32_t>(len));
}
// Write, then repeated START (no STOP in between), then read len bytes.
inline std::string i2cMasterWriteRead(uint8_t a, const Bytes& data, size_t len) {
    return "I2C_MASTER_WRITE_READ " + addr(a) + " " + toHex(data) + " " + num(static_cast<uint32_t>(len));
}

// --- RS485 ----------------------------------------------------------------
// Line settings a board uses after power-up and after RESET.
inline constexpr uint32_t kRs485DefaultBaud = 115200;
inline constexpr const char* kRs485DefaultFormat = "8N1";

// format = <data bits 5-9><parity N|E|O><stop bits 1|2>, e.g. "8N1"
inline std::string rs485Config(uint32_t baud, const std::string& format = kRs485DefaultFormat) {
    return "RS485_CONFIG " + num(baud) + " " + format;
}
// While on, the board retransmits every received frame bit-inverted at once (tests turnaround time).
inline std::string rs485Echo(bool on) { return std::string("RS485_ECHO ") + (on ? "1" : "0"); }
inline std::string rs485RxArm() { return "RS485_RX_ARM"; }
inline std::string rs485Send(const Bytes& data) { return "RS485_SEND " + toHex(data); }
inline std::string rs485RxFetch(int timeoutMs) { return "RS485_RX_FETCH " + num(static_cast<uint32_t>(timeoutMs)); }

// --- USB: not defined yet (waiting for the DUT USB role, see docs/OPEN_ITEMS.md) ---

}  // namespace proto
}  // namespace bt
