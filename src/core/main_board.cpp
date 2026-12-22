#include "core/main_board.h"

#include <chrono>

#include "core/protocol.h"

namespace bt {

namespace {

// ExchangeRaw(): how long to wait for the first byte, and the silence that ends the answer.
constexpr int kRawFirstByteMs = 500;
constexpr int kRawQuietMs = 80;
constexpr size_t kRawMaxSize = 4096;  // a line that never goes quiet must not keep us here

// Big-endian field readers; the caller has checked the payload size.
uint16_t ReadU16(const Bytes& data, size_t pos) { return static_cast<uint16_t>((data[pos] << 8) | data[pos + 1]); }

int16_t ReadI16(const Bytes& data, size_t pos) { return static_cast<int16_t>(ReadU16(data, pos)); }

int32_t ReadI32(const Bytes& data, size_t pos) {
    const uint32_t value = (static_cast<uint32_t>(data[pos]) << 24) | (static_cast<uint32_t>(data[pos + 1]) << 16) |
                           (static_cast<uint32_t>(data[pos + 2]) << 8) | static_cast<uint32_t>(data[pos + 3]);
    return static_cast<int32_t>(value);
}

Bytes TargetPayload(const I2cTarget& target) { return Bytes{target.bus, target.muxAddr, target.muxCh, target.addr}; }

// Decodes `frame` and checks that it answers `request`. Returns "" when it does, otherwise the reason.
std::string CheckReply(const Frame& frame, const Request& request, Response& response) {
    if (!DecodeResponseBody(frame.body, response)) {
        return "reply LEN " + std::to_string(frame.body.size()) + " is too short";
    }
    if (response.scmd != request.scmd) return "reply SCMD is " + HexByte(response.scmd);
    if (response.seq != request.seq) {
        return "reply SEQ is " + std::to_string(response.seq) + ", sent " + std::to_string(request.seq);
    }
    return "";
}

}  // namespace

MainBoard::MainBoard(std::unique_ptr<ITransport> transport, uint8_t slaveAddr)
    : transport_(std::move(transport)), slaveAddr_(slaveAddr) {}

Result<Response> MainBoard::ReceiveResponse(const Request& request) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs_);
    Bytes received;
    uint8_t chunk[256];

    while (true) {
        // The reply may follow noise, a broken frame or a late reply, so try every position that looks like a header.
        std::string problem;  // why the last complete frame was not accepted
        for (size_t start = 0; start + 1 < received.size(); ++start) {
            if (received[start] != slaveAddr_ || received[start + 1] != proto::kFuncFlowApp) continue;

            const Bytes candidate(received.begin() + static_cast<std::ptrdiff_t>(start), received.end());
            ScanResult scan = ScanFrame(candidate);
            if (scan.state == ScanState::NeedMore) continue;
            if (scan.state == ScanState::Bad) {
                problem = scan.error;
                continue;
            }
            Response response;
            const std::string mismatch = CheckReply(scan.frame, request, response);
            if (!mismatch.empty()) {
                problem = mismatch;
                continue;
            }
            if (trace_) {
                if (start > 0)
                    trace_("RX (dropped)",
                           Bytes(received.begin(), received.begin() + static_cast<std::ptrdiff_t>(start)));
                trace_("RX", Bytes(candidate.begin(), candidate.begin() + static_cast<std::ptrdiff_t>(scan.size)));
            }
            return Result<Response>::Success(response);
        }

        const long long remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0) {
            if (trace_ && !received.empty()) trace_("RX", received);
            std::string message = "no valid reply within " + std::to_string(timeoutMs_) + " ms";
            if (!problem.empty()) message += ", " + problem;
            if (!received.empty()) message += ", received " + ToHex(received);
            return Result<Response>::Fail(Err::Timeout, message);
        }

        Result<size_t> got = transport_->Read(chunk, sizeof(chunk), static_cast<int>(remaining));
        if (!got.Ok()) return Result<Response>::Fail(got.status);
        received.insert(received.end(), chunk, chunk + got.value);
    }
}

Result<Response> MainBoard::Transact(uint8_t scmd, const Bytes& payload) {
    if (proto::kRequestBodyMin + payload.size() > proto::kMaxBodySize) {
        return Result<Response>::Fail(Err::Protocol, "request payload too long");
    }

    Request request;
    request.scmd = scmd;
    request.seq = seq_++;
    request.payload = payload;

    Frame frame;
    frame.addr = slaveAddr_;
    frame.func = proto::kFuncFlowApp;
    frame.body = EncodeRequestBody(request);
    const Bytes bytes = EncodeFrame(frame);

    transport_->DiscardInput();
    if (trace_) trace_("TX", bytes);
    Status written = transport_->Write(bytes.data(), bytes.size());
    if (!written.Ok()) return Result<Response>::Fail(written);

    return ReceiveResponse(request);
}

Result<Bytes> MainBoard::ExchangeRaw(const Bytes& data) {
    transport_->DiscardInput();
    if (trace_) trace_("TX", data);
    Status written = transport_->Write(data.data(), data.size());
    if (!written.Ok()) return Result<Bytes>::Fail(written);

    Bytes received;
    uint8_t chunk[256];
    int waitMs = kRawFirstByteMs;
    while (received.size() < kRawMaxSize) {
        Result<size_t> got = transport_->Read(chunk, sizeof(chunk), waitMs);
        if (!got.Ok()) return Result<Bytes>::Fail(got.status);
        if (got.value == 0) break;
        received.insert(received.end(), chunk, chunk + got.value);
        waitMs = kRawQuietMs;
    }
    if (trace_ && !received.empty()) trace_("RX", received);
    return Result<Bytes>::Success(received);
}

Status MainBoard::Call(uint8_t scmd, const Bytes& request, size_t minResponseSize, Bytes& payload) {
    Result<Response> reply = Transact(scmd, request);
    if (!reply.Ok()) return reply.status;

    const Response& response = reply.value;
    if (response.status != proto::status::kOk) {
        std::string message = "STATUS " + HexByte(response.status) + " (" + proto::StatusName(response.status) + ")";
        if (!response.payload.empty()) message += ", payload " + ToHex(response.payload);
        return Status::Fail(Err::Device, message);
    }
    if (response.payload.size() < minResponseSize) {
        return Status::Fail(Err::Protocol, "expected at least " + std::to_string(minResponseSize) +
                                               " payload bytes, got " + std::to_string(response.payload.size()) + " (" +
                                               ToHex(response.payload) + ")");
    }
    payload = response.payload;
    return Status::Success();
}

Result<PowerReading> MainBoard::ReadPowerStatus() {
    Bytes payload;
    Status s = Call(proto::scmd::kPowerStatus, Bytes{}, proto::resp_size::kPowerStatus, payload);
    if (!s.Ok()) return Result<PowerReading>::Fail(s);
    PowerReading r;
    r.v24Mv = ReadU16(payload, 0);
    r.v12Mv = ReadU16(payload, 2);
    r.v5Mv = ReadU16(payload, 4);
    r.v3v3Mv = ReadU16(payload, 6);
    r.orinMv = ReadU16(payload, 8);
    r.orinOk = payload[10];
    return Result<PowerReading>::Success(r);
}

Result<uint8_t> MainBoard::I2cPing(const I2cTarget& target) {
    Bytes payload;
    Status s = Call(proto::scmd::kI2cPing, TargetPayload(target), proto::resp_size::kI2cPing, payload);
    if (!s.Ok()) return Result<uint8_t>::Fail(s);
    return Result<uint8_t>::Success(payload[0]);
}

Status MainBoard::GpioWrite(uint16_t mask, uint16_t value) {
    const Bytes request{static_cast<uint8_t>(mask >> 8), static_cast<uint8_t>(mask & 0xFF),
                        static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value & 0xFF)};
    Bytes payload;
    return Call(proto::scmd::kGpioWrite, request, proto::resp_size::kGpioWrite, payload);
}

Result<uint8_t> MainBoard::Pca9685Set(uint8_t bus, uint8_t addr, uint8_t channel, uint8_t dutyPercent) {
    Bytes payload;
    Status s =
        Call(proto::scmd::kPca9685Set, Bytes{bus, addr, channel, dutyPercent}, proto::resp_size::kPca9685Set, payload);
    if (!s.Ok()) return Result<uint8_t>::Fail(s);
    return Result<uint8_t>::Success(payload[0]);
}

Result<uint8_t> MainBoard::Mcp23017Set(uint8_t bus, uint8_t addr, uint8_t maskA, uint8_t valueA) {
    Bytes payload;
    Status s =
        Call(proto::scmd::kMcp23017Set, Bytes{bus, addr, maskA, valueA}, proto::resp_size::kMcp23017Set, payload);
    if (!s.Ok()) return Result<uint8_t>::Fail(s);
    return Result<uint8_t>::Success(payload[0]);
}

Result<uint8_t> MainBoard::Mcp23017ReadIn(uint8_t bus, uint8_t addr) {
    Bytes payload;
    Status s = Call(proto::scmd::kMcp23017ReadIn, Bytes{bus, addr}, proto::resp_size::kMcp23017ReadIn, payload);
    if (!s.Ok()) return Result<uint8_t>::Fail(s);
    return Result<uint8_t>::Success(payload[0]);
}

Result<MprlsReading> MainBoard::MprlsRead(const I2cTarget& target) {
    Bytes payload;
    Status s = Call(proto::scmd::kMprlsRead, TargetPayload(target), proto::resp_size::kMprlsRead, payload);
    if (!s.Ok()) return Result<MprlsReading>::Fail(s);
    MprlsReading r;
    r.psiX100 = ReadI32(payload, 0);
    r.status = payload[4];
    return Result<MprlsReading>::Success(r);
}

Result<Sht41Reading> MainBoard::Sht41Read(const I2cTarget& target) {
    Bytes payload;
    Status s = Call(proto::scmd::kSht41Read, TargetPayload(target), proto::resp_size::kSht41Read, payload);
    if (!s.Ok()) return Result<Sht41Reading>::Fail(s);
    Sht41Reading r;
    r.tempX100 = ReadI16(payload, 0);
    r.rhX100 = ReadU16(payload, 2);
    return Result<Sht41Reading>::Success(r);
}

Result<NpiReading> MainBoard::NpiRead(const I2cTarget& target) {
    Bytes payload;
    Status s = Call(proto::scmd::kNpiRead, TargetPayload(target), proto::resp_size::kNpiRead, payload);
    if (!s.Ok()) return Result<NpiReading>::Fail(s);
    NpiReading r;
    r.raw14 = ReadU16(payload, 0);
    r.bridgeStatus = payload[2];
    return Result<NpiReading>::Success(r);
}

Result<Tca9548Reading> MainBoard::Tca9548Test(uint8_t bus, uint8_t muxAddr) {
    Bytes payload;
    Status s = Call(proto::scmd::kTca9548Test, Bytes{bus, muxAddr}, proto::resp_size::kTca9548Test, payload);
    if (!s.Ok()) return Result<Tca9548Reading>::Fail(s);
    Tca9548Reading r;
    r.ok = payload[0];
    r.maskReadback = payload[1];
    return Result<Tca9548Reading>::Success(r);
}

Result<Ads1015Reading> MainBoard::Ads1015ReadChannel(const I2cTarget& target, uint8_t channel) {
    Bytes request = TargetPayload(target);
    request.push_back(channel);
    Bytes payload;
    Status s = Call(proto::scmd::kAds1015ReadCh, request, proto::resp_size::kAds1015ReadCh, payload);
    if (!s.Ok()) return Result<Ads1015Reading>::Fail(s);
    Ads1015Reading r;
    r.mv = ReadI16(payload, 0);
    r.raw12 = ReadI16(payload, 2);
    return Result<Ads1015Reading>::Success(r);
}

}  // namespace bt
