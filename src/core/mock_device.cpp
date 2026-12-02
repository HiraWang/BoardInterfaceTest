#include "core/mock_device.h"

#include <algorithm>
#include <sstream>
#include <vector>

namespace bt {

void MockDevice::ResetState() {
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

bool MockDevice::BusI2cWrite(uint8_t addr, const Bytes& data) {
    if (!i2cArmed_ || addr != i2cAddr_) return false;  // NACK
    i2cRx_ = data;
    i2cHasRx_ = true;
    return true;
}

bool MockDevice::BusI2cRead(uint8_t addr, size_t len, Bytes& out) {
    if (!i2cArmed_ || addr != i2cAddr_) return false;  // NACK
    out = i2cReadReply_;
    out.resize(len, 0xFF);  // a real slave that runs out of data leaves the bus high
    return true;
}

void MockDevice::BusRs485Receive(const Bytes& data, uint32_t baud, const std::string& format) {
    // Different line settings: a real receiver sees garbage or framing errors; the mock just loses the frame.
    if (baud != rs485Baud_ || format != rs485Format_) return;

    if (rs485Echo_) {
        if (inEcho_ || !peer_) return;
        inEcho_ = true;
        peer_->BusRs485Receive(InvertBits(data), rs485Baud_, rs485Format_);
        inEcho_ = false;
        return;
    }
    if (!rs485Armed_) return;  // nobody listening, frame is lost
    rs485Rx_ = data;
    rs485HasRx_ = true;
}

// ---- command side ---------------------------------------------------------

namespace {

std::string OkReply(const std::string& payload = {}) { return payload.empty() ? "OK" : "OK " + payload; }
std::string ErrorReply(const char* code) { return std::string("ERR ") + code; }

bool ValidFormat(const std::string& f) {
    return f.size() == 3 && f[0] >= '5' && f[0] <= '9' && (f[1] == 'N' || f[1] == 'E' || f[1] == 'O') &&
           (f[2] == '1' || f[2] == '2');
}

// Fault injection: flip the lowest bit of the first byte.
void CorruptIf(bool enabled, Bytes& data) {
    if (enabled && !data.empty()) data[0] ^= 0x01;
}

// The words of one command line. Every accessor returns false when word i is missing or invalid.
class Words {
public:
    explicit Words(const std::string& line) {
        std::istringstream in(line);
        for (std::string w; in >> w;) words_.push_back(w);
    }

    bool Empty() const { return words_.empty(); }
    const std::string& Command() const { return words_[0]; }
    bool Has(size_t i) const { return i < words_.size(); }
    std::string Text(size_t i, const std::string& fallback) const { return Has(i) ? words_[i] : fallback; }

    bool Number(size_t i, uint32_t& out) const { return Has(i) && ParseUint(words_[i], out); }
    bool Payload(size_t i, Bytes& out) const { return Has(i) && FromHex(words_[i], out); }

    bool Addr7(size_t i, uint8_t& out) const {
        uint32_t v;
        if (!Number(i, v) || v > 0x7F) return false;
        out = static_cast<uint8_t>(v);
        return true;
    }

    // Read length of an I2C transfer: 1 .. 255 bytes.
    bool ReadLen(size_t i, size_t& out) const {
        uint32_t v;
        if (!Number(i, v) || v == 0 || v > 255) return false;
        out = v;
        return true;
    }

private:
    std::vector<std::string> words_;
};

}  // namespace

std::string MockDevice::Handle(const std::string& line) {
    using namespace proto::cmd;
    using namespace proto::errcode;

    const Words w(line);
    if (w.Empty()) return ErrorReply(kBadCmd);
    const std::string& command = w.Command();

    if (command == kPing) return OkReply(id_);

    if (command == kReset) {
        ResetState();
        return OkReply();
    }

    // ---- I2C
    if (command == kI2cSpeed) {
        uint32_t hz;
        if (!w.Number(1, hz) || hz == 0) return ErrorReply(kBadArg);
        return OkReply();
    }

    if (command == kI2cSlaveArm) {
        uint8_t addr;
        Bytes reply;
        if (!w.Addr7(1, addr)) return ErrorReply(kBadArg);
        if (w.Has(2) && !w.Payload(2, reply)) return ErrorReply(kBadArg);
        i2cArmed_ = true;
        i2cAddr_ = addr;
        i2cReadReply_ = reply;
        i2cHasRx_ = false;
        return OkReply();
    }

    if (command == kI2cSlaveFetch) {
        if (!i2cHasRx_) return ErrorReply(kTimeout);  // the mock does not really wait
        i2cHasRx_ = false;
        return OkReply(ToHex(i2cRx_));
    }

    if (command == kI2cMasterWrite) {
        uint8_t addr;
        Bytes data;
        if (!w.Addr7(1, addr) || !w.Payload(2, data)) return ErrorReply(kBadArg);
        if (!peer_) return ErrorReply(kNoPeer);
        CorruptIf(corruptI2c_, data);
        return peer_->BusI2cWrite(addr, data) ? OkReply() : ErrorReply(kNack);
    }

    if (command == kI2cMasterRead) {
        uint8_t addr;
        size_t len;
        if (!w.Addr7(1, addr) || !w.ReadLen(2, len)) return ErrorReply(kBadArg);
        if (!peer_) return ErrorReply(kNoPeer);
        Bytes got;
        return peer_->BusI2cRead(addr, len, got) ? OkReply(ToHex(got)) : ErrorReply(kNack);
    }

    if (command == kI2cMasterWriteRead) {
        uint8_t addr;
        Bytes data;
        size_t len;
        if (!w.Addr7(1, addr) || !w.Payload(2, data) || !w.ReadLen(3, len)) return ErrorReply(kBadArg);
        if (!peer_) return ErrorReply(kNoPeer);
        CorruptIf(corruptI2c_, data);
        if (!peer_->BusI2cWrite(addr, data)) return ErrorReply(kNack);
        Bytes got;
        return peer_->BusI2cRead(addr, len, got) ? OkReply(ToHex(got)) : ErrorReply(kNack);
    }

    // ---- RS485
    if (command == kRs485Config) {
        uint32_t baud;
        const std::string format = w.Text(2, proto::kRs485DefaultFormat);
        if (!w.Number(1, baud) || baud == 0 || !ValidFormat(format)) return ErrorReply(kBadArg);
        rs485Baud_ = baud;
        rs485Format_ = format;
        return OkReply();
    }

    if (command == kRs485Echo) {
        uint32_t on;
        if (!w.Number(1, on) || on > 1) return ErrorReply(kBadArg);
        rs485Echo_ = on == 1;
        return OkReply();
    }

    if (command == kRs485RxArm) {
        rs485Armed_ = true;
        rs485HasRx_ = false;
        return OkReply();
    }

    if (command == kRs485Send) {
        Bytes data;
        if (!w.Payload(1, data)) return ErrorReply(kBadArg);
        if (!peer_) return ErrorReply(kNoPeer);
        CorruptIf(corruptRs485_, data);
        peer_->BusRs485Receive(data, rs485Baud_, rs485Format_);
        return OkReply();
    }

    if (command == kRs485RxFetch) {
        if (!rs485HasRx_) return ErrorReply(kTimeout);
        rs485HasRx_ = false;
        return OkReply(ToHex(rs485Rx_));
    }

    return ErrorReply(kBadCmd);
}

// ---- transport ------------------------------------------------------------

Status MockTransport::Write(const uint8_t* data, size_t len) {
    in_.append(reinterpret_cast<const char*>(data), len);
    size_t nl;
    while ((nl = in_.find('\n')) != std::string::npos) {
        std::string line = in_.substr(0, nl);
        in_.erase(0, nl + 1);
        out_ += device_->Handle(line) + "\n";
    }
    return Status::Success();
}

Result<size_t> MockTransport::Read(uint8_t* buf, size_t maxLen, int) {
    size_t n = std::min(maxLen, out_.size());
    std::copy(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(n), buf);
    out_.erase(0, n);
    return Result<size_t>::Success(n);  // 0 = nothing to say, behaves like a timeout
}

}  // namespace bt
