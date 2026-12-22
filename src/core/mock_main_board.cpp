#include "core/mock_main_board.h"

#include <chrono>
#include <thread>

#include "core/protocol.h"

namespace bt {

namespace {

// Nominal readings of a healthy board.
constexpr uint16_t kRail24Mv = 24010;
constexpr uint16_t kRail12Mv = 12020;
constexpr uint16_t kRail12FaultMv = 10800;  // below the 11.4 V limit of the sample config
constexpr uint16_t kRail5Mv = 5010;
constexpr uint16_t kRail3v3Mv = 3300;
constexpr uint16_t kRailOrinMv = 19000;
constexpr int32_t kMprlsPsiX100 = 1470;  // about one atmosphere
constexpr int16_t kSht41TempX100 = 2510;
constexpr uint16_t kSht41RhX100 = 4820;
constexpr uint16_t kNpiRaw = 8192;
constexpr int16_t kAdsMv = 2500;
constexpr int16_t kAdsRaw = 1250;  // 2 mV per LSB at +-4.096 V
constexpr uint8_t kGpbValue = 0x00;
constexpr uint8_t kNackFaultAddr = 0x48;  // the ADS1015 of the sample config
constexpr uint8_t kPcaFaultChannel = 15;

void PushU16(Bytes& out, uint16_t value) {
    out.push_back(static_cast<uint8_t>(value >> 8));
    out.push_back(static_cast<uint8_t>(value & 0xFF));
}

void PushI32(Bytes& out, int32_t value) {
    const uint32_t bits = static_cast<uint32_t>(value);
    out.push_back(static_cast<uint8_t>(bits >> 24));
    out.push_back(static_cast<uint8_t>((bits >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((bits >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(bits & 0xFF));
}

I2cTarget TargetFrom(const Bytes& payload) {
    I2cTarget target;
    target.bus = payload[0];
    target.muxAddr = payload[1];
    target.muxCh = payload[2];
    target.addr = payload[3];
    return target;
}

}  // namespace

MockMainBoard::MockMainBoard(uint8_t slaveAddr) : slaveAddr_(slaveAddr) {}

void MockMainBoard::AddChip(const I2cTarget& target) { chips_.push_back(target); }

bool MockMainBoard::HasChip(const I2cTarget& target) const {
    for (const I2cTarget& chip : chips_) {
        if (chip.bus == target.bus && chip.muxAddr == target.muxAddr && chip.muxCh == target.muxCh &&
            chip.addr == target.addr) {
            return true;
        }
    }
    return false;
}

bool MockMainBoard::HasDirectChip(uint8_t bus, uint8_t addr) const {
    I2cTarget target;
    target.bus = bus;
    target.addr = addr;
    return HasChip(target);
}

Bytes MockMainBoard::HandleFrame(const Bytes& requestBytes) {
    ScanResult scan = ScanFrame(requestBytes);
    if (scan.state != ScanState::Complete) return {};
    if (scan.frame.addr != slaveAddr_ || scan.frame.func != proto::kFuncFlowApp) return {};
    Request request;
    if (!DecodeRequestBody(scan.frame.body, request)) return {};

    Frame reply;
    reply.addr = slaveAddr_;
    reply.func = proto::kFuncFlowApp;
    reply.body = EncodeResponseBody(Execute(request));
    Bytes bytes = EncodeFrame(reply);
    if (injectFault_ && request.scmd == proto::scmd::kSht41Read) bytes.back() ^= 0xFF;  // broken CRC
    return bytes;
}

Response MockMainBoard::Execute(const Request& request) {
    Response response;
    response.scmd = request.scmd;
    response.seq = request.seq;
    response.status = proto::status::kOk;
    const Bytes& in = request.payload;
    Bytes& out = response.payload;

    switch (request.scmd) {
        case proto::scmd::kPowerStatus:
            PushU16(out, kRail24Mv);
            PushU16(out, injectFault_ ? kRail12FaultMv : kRail12Mv);
            PushU16(out, kRail5Mv);
            PushU16(out, kRail3v3Mv);
            PushU16(out, kRailOrinMv);
            out.push_back(1);
            break;

        case proto::scmd::kGpioWrite:
            if (in.size() != 4) response.status = proto::status::kErrHw;
            break;

        case proto::scmd::kI2cPing: {
            if (in.size() != 4) {
                response.status = proto::status::kErrHw;
                break;
            }
            const bool faulty = injectFault_ && in[3] == kNackFaultAddr;
            const bool ack = HasChip(TargetFrom(in)) && !faulty;
            out.push_back(ack ? 1 : 0);
            break;
        }

        case proto::scmd::kPca9685Set: {
            if (in.size() != 4) {
                response.status = proto::status::kErrHw;
                break;
            }
            const bool faulty = injectFault_ && in[2] == kPcaFaultChannel;
            const bool ok = HasDirectChip(in[0], in[1]) && in[2] <= 15 && in[3] <= 100 && !faulty;
            out.push_back(ok ? 1 : 0);
            break;
        }

        case proto::scmd::kMcp23017Set:
            if (in.size() != 4) {
                response.status = proto::status::kErrHw;
                break;
            }
            out.push_back(HasDirectChip(in[0], in[1]) ? 1 : 0);
            break;

        case proto::scmd::kMcp23017ReadIn:
            if (in.size() != 2 || !HasDirectChip(in[0], in[1])) {
                response.status = proto::status::kErrHw;
                break;
            }
            out.push_back(kGpbValue);
            break;

        case proto::scmd::kMprlsRead:
            if (in.size() != 4 || !HasChip(TargetFrom(in)) || injectFault_) {
                response.status = proto::status::kErrHw;
                break;
            }
            PushI32(out, kMprlsPsiX100);
            out.push_back(proto::status::kOk);
            break;

        case proto::scmd::kSht41Read:
            if (in.size() != 4 || !HasChip(TargetFrom(in))) {
                response.status = proto::status::kErrHw;
                break;
            }
            PushU16(out, static_cast<uint16_t>(kSht41TempX100));
            PushU16(out, kSht41RhX100);
            break;

        case proto::scmd::kNpiRead:
            if (in.size() != 4 || !HasChip(TargetFrom(in))) {
                response.status = proto::status::kErrHw;
                break;
            }
            PushU16(out, kNpiRaw);
            out.push_back(injectFault_ ? proto::status::kErrHw : proto::status::kOk);
            break;

        case proto::scmd::kTca9548Test: {
            if (in.size() != 2) {
                response.status = proto::status::kErrHw;
                break;
            }
            const bool ok = HasDirectChip(in[0], in[1]) && !injectFault_;
            out.push_back(ok ? 1 : 0);
            out.push_back(0x00);
            break;
        }

        case proto::scmd::kAds1015ReadCh:
            if (in.size() != 5 || !HasChip(TargetFrom(in)) || in[4] > 3) {
                response.status = proto::status::kErrHw;
                break;
            }
            PushU16(out, static_cast<uint16_t>(kAdsMv));
            PushU16(out, static_cast<uint16_t>(kAdsRaw));
            break;

        default:
            // Commands the QC runner does not use are not simulated.
            response.status = proto::status::kErrHw;
            break;
    }
    return response;
}

MockTransport::MockTransport(std::shared_ptr<MockMainBoard> board) : board_(std::move(board)) {}

Status MockTransport::Write(const uint8_t* data, size_t len) {
    pending_.insert(pending_.end(), data, data + len);
    ScanResult scan = ScanFrame(pending_);
    if (scan.state == ScanState::NeedMore) return Status::Success();

    const Bytes frame(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(scan.size));
    pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(scan.size));
    const Bytes reply = board_->HandleFrame(frame);
    rx_.insert(rx_.end(), reply.begin(), reply.end());
    return Status::Success();
}

Result<size_t> MockTransport::Read(uint8_t* buf, size_t maxLen, int timeoutMs) {
    // A silent board: behave like a real port and wait out the timeout instead of returning at once.
    if (rx_.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(timeoutMs));
    size_t n = 0;
    while (n < maxLen && !rx_.empty()) {
        buf[n++] = rx_.front();
        rx_.pop_front();
    }
    return Result<size_t>::Success(n);
}

}  // namespace bt
