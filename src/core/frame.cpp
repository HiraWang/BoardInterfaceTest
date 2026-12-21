#include "core/frame.h"

#include "core/protocol.h"

namespace bt {

uint16_t Crc16Modbus(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc = static_cast<uint16_t>(crc ^ data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            if ((crc & 0x0001) != 0) {
                crc = static_cast<uint16_t>((crc >> 1) ^ 0xA001);
            } else {
                crc = static_cast<uint16_t>(crc >> 1);
            }
        }
    }
    return crc;
}

Bytes EncodeFrame(const Frame& frame) {
    Bytes out;
    out.reserve(proto::kHeaderSize + frame.body.size() + proto::kCrcSize);
    out.push_back(frame.addr);
    out.push_back(frame.func);
    out.push_back(static_cast<uint8_t>(frame.body.size()));
    out.insert(out.end(), frame.body.begin(), frame.body.end());
    const uint16_t crc = Crc16Modbus(out.data(), out.size());
    out.push_back(static_cast<uint8_t>(crc & 0xFF));
    out.push_back(static_cast<uint8_t>(crc >> 8));
    return out;
}

ScanResult ScanFrame(const Bytes& buffer) {
    ScanResult result;
    if (buffer.size() < proto::kHeaderSize) return result;

    const size_t bodySize = buffer[2];
    const size_t frameSize = proto::kHeaderSize + bodySize + proto::kCrcSize;
    if (buffer.size() < frameSize) return result;

    result.size = frameSize;
    const size_t crcPos = proto::kHeaderSize + bodySize;
    const uint16_t expected = Crc16Modbus(buffer.data(), crcPos);
    const uint16_t received = static_cast<uint16_t>(buffer[crcPos] | (buffer[crcPos + 1] << 8));
    if (expected != received) {
        result.state = ScanState::Bad;
        result.error = "CRC mismatch (expected " + HexByte(static_cast<uint8_t>(expected & 0xFF)) + " " +
                       HexByte(static_cast<uint8_t>(expected >> 8)) + ")";
        return result;
    }

    result.state = ScanState::Complete;
    result.frame.addr = buffer[0];
    result.frame.func = buffer[1];
    result.frame.body.assign(buffer.begin() + proto::kHeaderSize, buffer.begin() + crcPos);
    return result;
}

Bytes EncodeRequestBody(const Request& request) {
    Bytes body;
    body.push_back(request.scmd);
    body.push_back(static_cast<uint8_t>(request.seq >> 8));
    body.push_back(static_cast<uint8_t>(request.seq & 0xFF));
    body.insert(body.end(), request.payload.begin(), request.payload.end());
    return body;
}

Bytes EncodeResponseBody(const Response& response) {
    Bytes body;
    body.push_back(response.scmd);
    body.push_back(static_cast<uint8_t>(response.seq >> 8));
    body.push_back(static_cast<uint8_t>(response.seq & 0xFF));
    body.push_back(response.status);
    body.insert(body.end(), response.payload.begin(), response.payload.end());
    return body;
}

bool DecodeRequestBody(const Bytes& body, Request& out) {
    if (body.size() < proto::kRequestBodyMin) return false;
    out.scmd = body[0];
    out.seq = static_cast<uint16_t>((body[1] << 8) | body[2]);
    out.payload.assign(body.begin() + proto::kRequestBodyMin, body.end());
    return true;
}

bool DecodeResponseBody(const Bytes& body, Response& out) {
    if (body.size() < proto::kResponseBodyMin) return false;
    out.scmd = body[0];
    out.seq = static_cast<uint16_t>((body[1] << 8) | body[2]);
    out.status = body[3];
    out.payload.assign(body.begin() + proto::kResponseBodyMin, body.end());
    return true;
}

}  // namespace bt
