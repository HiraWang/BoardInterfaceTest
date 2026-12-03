#pragma once

// Provisional text protocol between the PC and each board (Arduino / DUT).
// One command per line, one reply line per command. See docs/PROTOCOL.md.
// This is the single place on the PC side that knows the command spelling; firmware must mirror it.
//
//   request : <COMMAND> [arg ...]\n          numbers: decimal or 0x-hex, payload: hex string, "-" = empty
//   reply   : OK [payload]\n   |   ERR <CODE> [text]\n      (CODE: NACK, TIMEOUT, BAD_CMD, BAD_ARG, BUSY, ...)

#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>

#include "core/hex.h"

namespace bt {
namespace proto {

// --- spelling -------------------------------------------------------------
// Shared by the request builders below, the reply parser (LineChannel) and the simulated board (MockDevice).
namespace cmd {
inline constexpr const char* kPing = "PING";
inline constexpr const char* kReset = "RESET";
inline constexpr const char* kI2cSpeed = "I2C_SPEED";
inline constexpr const char* kI2cSlaveArm = "I2C_SLAVE_ARM";
inline constexpr const char* kI2cSlaveFetch = "I2C_SLAVE_FETCH";
inline constexpr const char* kI2cMasterWrite = "I2C_MASTER_WRITE";
inline constexpr const char* kI2cMasterRead = "I2C_MASTER_READ";
inline constexpr const char* kI2cMasterWriteRead = "I2C_MASTER_WRITE_READ";
inline constexpr const char* kRs485Config = "RS485_CONFIG";
inline constexpr const char* kRs485Echo = "RS485_ECHO";
inline constexpr const char* kRs485RxArm = "RS485_RX_ARM";
inline constexpr const char* kRs485Send = "RS485_SEND";
inline constexpr const char* kRs485RxFetch = "RS485_RX_FETCH";
}  // namespace cmd

// Codes after "ERR". The PC only tells NACK and TIMEOUT apart; any other code is a device error.
namespace errcode {
inline constexpr const char* kNack = "NACK";
inline constexpr const char* kTimeout = "TIMEOUT";
inline constexpr const char* kBadCmd = "BAD_CMD";
inline constexpr const char* kBadArg = "BAD_ARG";
inline constexpr const char* kHwError = "HW_ERROR";  // firmware: any other hardware failure (bus error, overflow)
inline constexpr const char* kNoPeer = "NO_PEER";    // MockDevice only: no board on the other end of the bus
}  // namespace errcode

// --- argument formatting ----------------------------------------------------
inline std::string Num(uint32_t v) { return std::to_string(v); }

inline std::string Addr(uint8_t a) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "0x%02X", static_cast<unsigned>(a));
    return buf;
}

// The words of one command line joined with single spaces.
inline std::string Line(std::initializer_list<std::string> words) {
    std::string text;
    for (const std::string& word : words) {
        if (!text.empty()) text += ' ';
        text += word;
    }
    return text;
}

// --- common ---------------------------------------------------------------
inline std::string Ping() { return cmd::kPing; }    // -> OK <firmware id>
inline std::string Reset() { return cmd::kReset; }  // clear armed slaves / buffers, keep nothing

// --- I2C ------------------------------------------------------------------
inline std::string I2cSpeed(uint32_t hz) { return Line({cmd::kI2cSpeed, Num(hz)}); }
// Listen on addr (7-bit). Optional bytes are what the slave answers when the master reads.
inline std::string I2cSlaveArm(uint8_t a, const Bytes& readReply) {
    if (readReply.empty()) return Line({cmd::kI2cSlaveArm, Addr(a)});
    return Line({cmd::kI2cSlaveArm, Addr(a), ToHex(readReply)});
}
// Returns the bytes the master wrote to us; ERR TIMEOUT if nothing arrived.
inline std::string I2cSlaveFetch(int timeoutMs) {
    return Line({cmd::kI2cSlaveFetch, Num(static_cast<uint32_t>(timeoutMs))});
}
inline std::string I2cMasterWrite(uint8_t a, const Bytes& data) {
    return Line({cmd::kI2cMasterWrite, Addr(a), ToHex(data)});
}
inline std::string I2cMasterRead(uint8_t a, size_t len) {
    return Line({cmd::kI2cMasterRead, Addr(a), Num(static_cast<uint32_t>(len))});
}
// Write, then repeated START (no STOP in between), then read len bytes.
inline std::string I2cMasterWriteRead(uint8_t a, const Bytes& data, size_t len) {
    return Line({cmd::kI2cMasterWriteRead, Addr(a), ToHex(data), Num(static_cast<uint32_t>(len))});
}

// --- RS485 ----------------------------------------------------------------
// Line settings a board uses after power-up and after RESET.
inline constexpr uint32_t kRs485DefaultBaud = 115200;
inline constexpr const char* kRs485DefaultFormat = "8N1";

// format = <data bits 5-9><parity N|E|O><stop bits 1|2>, e.g. "8N1"
inline std::string Rs485Config(uint32_t baud, const std::string& format = kRs485DefaultFormat) {
    return Line({cmd::kRs485Config, Num(baud), format});
}
// While on, the board retransmits every received frame bit-inverted at once (tests turnaround time).
inline std::string Rs485Echo(bool on) { return Line({cmd::kRs485Echo, on ? "1" : "0"}); }
inline std::string Rs485RxArm() { return cmd::kRs485RxArm; }
inline std::string Rs485Send(const Bytes& data) { return Line({cmd::kRs485Send, ToHex(data)}); }
inline std::string Rs485RxFetch(int timeoutMs) {
    return Line({cmd::kRs485RxFetch, Num(static_cast<uint32_t>(timeoutMs))});
}

// --- USB: not defined yet (waiting for the DUT USB role, see docs/OPEN_ITEMS.md) ---

}  // namespace proto
}  // namespace bt
