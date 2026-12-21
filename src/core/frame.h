#pragma once

// Byte-level framing shared by the PC side (MainBoard) and the simulated main board (MockMainBoard).

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/hex.h"

namespace bt {

// Standard Modbus RTU CRC16 (polynomial 0xA001, initial value 0xFFFF); sent low byte first.
uint16_t Crc16Modbus(const uint8_t* data, size_t len);

// [ADDR][FUNC][LEN][body][CRC16_L][CRC16_H]
struct Frame {
    uint8_t addr = 0;
    uint8_t func = 0;
    Bytes body;  // everything between LEN and the CRC
};

// The body must not be longer than proto::kMaxBodySize.
Bytes EncodeFrame(const Frame& frame);

enum class ScanState {
    NeedMore,  // the buffer holds the start of a frame, read more bytes
    Bad,       // the buffer starts with a complete frame whose CRC is wrong
    Complete   // `frame` is valid, `size` bytes of the buffer belong to it
};

struct ScanResult {
    ScanState state = ScanState::NeedMore;
    size_t size = 0;    // frame size in bytes (Bad / Complete)
    Frame frame;        // only for Complete
    std::string error;  // only for Bad
};

// Looks for one frame at the start of `buffer`.
ScanResult ScanFrame(const Bytes& buffer);

// Request body: [SCMD][SEQ_H][SEQ_L][PAYLOAD...]
struct Request {
    uint8_t scmd = 0;
    uint16_t seq = 0;
    Bytes payload;
};

// Response body: [SCMD][SEQ_H][SEQ_L][STATUS][RESP_PAYLOAD...]
struct Response {
    uint8_t scmd = 0;
    uint16_t seq = 0;
    uint8_t status = 0;
    Bytes payload;
};

Bytes EncodeRequestBody(const Request& request);
Bytes EncodeResponseBody(const Response& response);

// Return false when the body is shorter than the fixed fields.
bool DecodeRequestBody(const Bytes& body, Request& out);
bool DecodeResponseBody(const Bytes& body, Response& out);

}  // namespace bt
