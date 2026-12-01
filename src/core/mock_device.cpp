#include "core/mock_device.h"

#include <algorithm>
#include <sstream>
#include <vector>

namespace bt {

void MockDevice::resetState() {
    i2cArmed_ = false;
    i2cReadReply_.clear();
    i2cHasRx_ = false;
    i2cRx_.clear();
    rs485Baud_ = proto::kRs485DefaultBaud;
    rs485Format_ = proto::kRs485DefaultFormat;
    rs485Armed_ = false;
    rs485Echo_ = false;
    rs485HasRx_ = false;
    rs485Rx_.clear();
}

// ---- bus side (what the peer sees) ----------------------------------------

bool MockDevice::busI2cWrite(uint8_t addr, const Bytes& data) {
    if (!i2cArmed_ || addr != i2cAddr_) return false;  // NACK
    i2cRx_ = data;
    i2cHasRx_ = true;
    return true;
}

bool MockDevice::busI2cRead(uint8_t addr, size_t len, Bytes& out) {
    if (!i2cArmed_ || addr != i2cAddr_) return false;  // NACK
    out = i2cReadReply_;
    out.resize(len, 0xFF);  // a real slave that runs out of data leaves the bus high
    return true;
}

void MockDevice::busRs485Receive(const Bytes& data, uint32_t baud, const std::string& format) {
    // Different line settings: a real receiver sees garbage or framing errors; the mock just loses the frame.
    if (baud != rs485Baud_ || format != rs485Format_) return;

    if (rs485Echo_) {
        if (inEcho_ || !peer_) return;
        Bytes inverted(data);
        for (auto& b : inverted) b = static_cast<uint8_t>(~b);
        inEcho_ = true;
        peer_->busRs485Receive(inverted, rs485Baud_, rs485Format_);
        inEcho_ = false;
        return;
    }
    if (!rs485Armed_) return;  // nobody listening, frame is lost
    rs485Rx_ = data;
    rs485HasRx_ = true;
}

// ---- command side ---------------------------------------------------------

static std::string ok(const std::string& payload = {}) { return payload.empty() ? "OK" : "OK " + payload; }

static bool validFormat(const std::string& f) {
    return f.size() == 3 && f[0] >= '5' && f[0] <= '9' && (f[1] == 'N' || f[1] == 'E' || f[1] == 'O') &&
           (f[2] == '1' || f[2] == '2');
}

std::string MockDevice::handle(const std::string& line) {
    std::istringstream in(line);
    std::vector<std::string> t;
    for (std::string w; in >> w;) t.push_back(w);
    if (t.empty()) return "ERR BAD_CMD";
    const std::string& cmd = t[0];

    auto num = [&](size_t i, uint32_t& v) { return i < t.size() && parseUint(t[i], v); };

    if (cmd == "PING") return ok(id_);

    if (cmd == "RESET") {
        resetState();
        return ok();
    }

    if (cmd == "I2C_SPEED") {
        uint32_t v;
        return num(1, v) && v > 0 ? ok() : "ERR BAD_ARG";
    }

    if (cmd == "I2C_SLAVE_ARM") {
        uint32_t a;
        if (!num(1, a) || a > 0x7F) return "ERR BAD_ARG";
        Bytes reply;
        if (t.size() > 2 && !fromHex(t[2], reply)) return "ERR BAD_ARG";
        i2cArmed_ = true;
        i2cAddr_ = static_cast<uint8_t>(a);
        i2cReadReply_ = reply;
        i2cHasRx_ = false;
        return ok();
    }

    if (cmd == "I2C_SLAVE_FETCH") {
        if (!i2cHasRx_) return "ERR TIMEOUT";  // the mock does not really wait
        i2cHasRx_ = false;
        return ok(toHex(i2cRx_));
    }

    if (cmd == "I2C_MASTER_WRITE") {
        uint32_t a;
        Bytes data;
        if (!num(1, a) || a > 0x7F || t.size() < 3 || !fromHex(t[2], data)) return "ERR BAD_ARG";
        if (!peer_) return "ERR NO_PEER";
        if (corruptI2c_ && !data.empty()) data[0] ^= 0x01;
        return peer_->busI2cWrite(static_cast<uint8_t>(a), data) ? ok() : "ERR NACK";
    }

    if (cmd == "I2C_MASTER_READ") {
        uint32_t a, len;
        if (!num(1, a) || a > 0x7F || !num(2, len) || len == 0 || len > 255) return "ERR BAD_ARG";
        if (!peer_) return "ERR NO_PEER";
        Bytes out;
        return peer_->busI2cRead(static_cast<uint8_t>(a), len, out) ? ok(toHex(out)) : "ERR NACK";
    }

    if (cmd == "I2C_MASTER_WRITE_READ") {
        uint32_t a, len;
        Bytes data;
        if (!num(1, a) || a > 0x7F || t.size() < 4 || !fromHex(t[2], data) || !num(3, len) || len == 0 || len > 255)
            return "ERR BAD_ARG";
        if (!peer_) return "ERR NO_PEER";
        if (corruptI2c_ && !data.empty()) data[0] ^= 0x01;
        if (!peer_->busI2cWrite(static_cast<uint8_t>(a), data)) return "ERR NACK";
        Bytes out;
        return peer_->busI2cRead(static_cast<uint8_t>(a), len, out) ? ok(toHex(out)) : "ERR NACK";
    }

    if (cmd == "RS485_CONFIG") {
        uint32_t v;
        const std::string fmt = t.size() > 2 ? t[2] : proto::kRs485DefaultFormat;
        if (!num(1, v) || v == 0 || !validFormat(fmt)) return "ERR BAD_ARG";
        rs485Baud_ = v;
        rs485Format_ = fmt;
        return ok();
    }

    if (cmd == "RS485_ECHO") {
        uint32_t v;
        if (!num(1, v) || v > 1) return "ERR BAD_ARG";
        rs485Echo_ = v == 1;
        return ok();
    }

    if (cmd == "RS485_RX_ARM") {
        rs485Armed_ = true;
        rs485HasRx_ = false;
        return ok();
    }

    if (cmd == "RS485_SEND") {
        Bytes data;
        if (t.size() < 2 || !fromHex(t[1], data)) return "ERR BAD_ARG";
        if (!peer_) return "ERR NO_PEER";
        if (corruptRs485_ && !data.empty()) data[0] ^= 0x01;
        peer_->busRs485Receive(data, rs485Baud_, rs485Format_);
        return ok();
    }

    if (cmd == "RS485_RX_FETCH") {
        if (!rs485HasRx_) return "ERR TIMEOUT";
        rs485HasRx_ = false;
        return ok(toHex(rs485Rx_));
    }

    return "ERR BAD_CMD";
}

// ---- transport ------------------------------------------------------------

Status MockTransport::write(const uint8_t* data, size_t len) {
    in_.append(reinterpret_cast<const char*>(data), len);
    size_t nl;
    while ((nl = in_.find('\n')) != std::string::npos) {
        std::string line = in_.substr(0, nl);
        in_.erase(0, nl + 1);
        out_ += device_->handle(line) + "\n";
    }
    return Status::success();
}

Result<size_t> MockTransport::read(uint8_t* buf, size_t maxLen, int) {
    size_t n = std::min(maxLen, out_.size());
    std::copy(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(n), buf);
    out_.erase(0, n);
    return Result<size_t>::success(n);  // 0 = nothing to say, behaves like a timeout
}

}  // namespace bt
