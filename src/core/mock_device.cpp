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
        inEcho_ = true;
        peer_->busRs485Receive(invertBits(data), rs485Baud_, rs485Format_);
        inEcho_ = false;
        return;
    }
    if (!rs485Armed_) return;  // nobody listening, frame is lost
    rs485Rx_ = data;
    rs485HasRx_ = true;
}

// ---- command side ---------------------------------------------------------

namespace {

std::string ok(const std::string& payload = {}) { return payload.empty() ? "OK" : "OK " + payload; }
std::string err(const char* code) { return std::string("ERR ") + code; }

bool validFormat(const std::string& f) {
    return f.size() == 3 && f[0] >= '5' && f[0] <= '9' && (f[1] == 'N' || f[1] == 'E' || f[1] == 'O') &&
           (f[2] == '1' || f[2] == '2');
}

// Fault injection: flip the lowest bit of the first byte.
void corruptIf(bool enabled, Bytes& data) {
    if (enabled && !data.empty()) data[0] ^= 0x01;
}

// The words of one command line. Every accessor returns false when word i is missing or invalid.
class Words {
public:
    explicit Words(const std::string& line) {
        std::istringstream in(line);
        for (std::string w; in >> w;) words_.push_back(w);
    }

    bool empty() const { return words_.empty(); }
    const std::string& command() const { return words_[0]; }
    bool has(size_t i) const { return i < words_.size(); }
    std::string text(size_t i, const std::string& fallback) const { return has(i) ? words_[i] : fallback; }

    bool number(size_t i, uint32_t& out) const { return has(i) && parseUint(words_[i], out); }
    bool bytes(size_t i, Bytes& out) const { return has(i) && fromHex(words_[i], out); }

    bool addr7(size_t i, uint8_t& out) const {
        uint32_t v;
        if (!number(i, v) || v > 0x7F) return false;
        out = static_cast<uint8_t>(v);
        return true;
    }

    // Read length of an I2C transfer: 1 .. 255 bytes.
    bool readLen(size_t i, size_t& out) const {
        uint32_t v;
        if (!number(i, v) || v == 0 || v > 255) return false;
        out = v;
        return true;
    }

private:
    std::vector<std::string> words_;
};

}  // namespace

std::string MockDevice::handle(const std::string& line) {
    using namespace proto::cmd;
    using namespace proto::errcode;

    const Words w(line);
    if (w.empty()) return err(kBadCmd);
    const std::string& command = w.command();

    if (command == kPing) return ok(id_);

    if (command == kReset) {
        resetState();
        return ok();
    }

    // ---- I2C
    if (command == kI2cSpeed) {
        uint32_t hz;
        return w.number(1, hz) && hz > 0 ? ok() : err(kBadArg);
    }

    if (command == kI2cSlaveArm) {
        uint8_t addr;
        Bytes reply;
        if (!w.addr7(1, addr)) return err(kBadArg);
        if (w.has(2) && !w.bytes(2, reply)) return err(kBadArg);
        i2cArmed_ = true;
        i2cAddr_ = addr;
        i2cReadReply_ = reply;
        i2cHasRx_ = false;
        return ok();
    }

    if (command == kI2cSlaveFetch) {
        if (!i2cHasRx_) return err(kTimeout);  // the mock does not really wait
        i2cHasRx_ = false;
        return ok(toHex(i2cRx_));
    }

    if (command == kI2cMasterWrite) {
        uint8_t addr;
        Bytes data;
        if (!w.addr7(1, addr) || !w.bytes(2, data)) return err(kBadArg);
        if (!peer_) return err(kNoPeer);
        corruptIf(corruptI2c_, data);
        return peer_->busI2cWrite(addr, data) ? ok() : err(kNack);
    }

    if (command == kI2cMasterRead) {
        uint8_t addr;
        size_t len;
        if (!w.addr7(1, addr) || !w.readLen(2, len)) return err(kBadArg);
        if (!peer_) return err(kNoPeer);
        Bytes got;
        return peer_->busI2cRead(addr, len, got) ? ok(toHex(got)) : err(kNack);
    }

    if (command == kI2cMasterWriteRead) {
        uint8_t addr;
        Bytes data;
        size_t len;
        if (!w.addr7(1, addr) || !w.bytes(2, data) || !w.readLen(3, len)) return err(kBadArg);
        if (!peer_) return err(kNoPeer);
        corruptIf(corruptI2c_, data);
        if (!peer_->busI2cWrite(addr, data)) return err(kNack);
        Bytes got;
        return peer_->busI2cRead(addr, len, got) ? ok(toHex(got)) : err(kNack);
    }

    // ---- RS485
    if (command == kRs485Config) {
        uint32_t baud;
        const std::string format = w.text(2, proto::kRs485DefaultFormat);
        if (!w.number(1, baud) || baud == 0 || !validFormat(format)) return err(kBadArg);
        rs485Baud_ = baud;
        rs485Format_ = format;
        return ok();
    }

    if (command == kRs485Echo) {
        uint32_t on;
        if (!w.number(1, on) || on > 1) return err(kBadArg);
        rs485Echo_ = on == 1;
        return ok();
    }

    if (command == kRs485RxArm) {
        rs485Armed_ = true;
        rs485HasRx_ = false;
        return ok();
    }

    if (command == kRs485Send) {
        Bytes data;
        if (!w.bytes(1, data)) return err(kBadArg);
        if (!peer_) return err(kNoPeer);
        corruptIf(corruptRs485_, data);
        peer_->busRs485Receive(data, rs485Baud_, rs485Format_);
        return ok();
    }

    if (command == kRs485RxFetch) {
        if (!rs485HasRx_) return err(kTimeout);
        rs485HasRx_ = false;
        return ok(toHex(rs485Rx_));
    }

    return err(kBadCmd);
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
