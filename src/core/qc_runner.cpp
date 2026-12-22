#include "core/qc_runner.h"

#include <cstdio>

#include "core/hex.h"
#include "core/protocol.h"

namespace bt {

const char* ToString(Outcome o) {
    switch (o) {
        case Outcome::Pass:
            return "PASS";
        case Outcome::Fail:
            return "FAIL";
        case Outcome::Skip:
            return "SKIP";
    }
    return "?";
}

namespace {

std::string FormatFixed(double value, int decimals) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", decimals, value);
    return text;
}

// "[22.8, 25.2]"
std::string FormatLimits(double min, double max) {
    char text[96];
    std::snprintf(text, sizeof(text), "[%g, %g]", min, max);
    return text;
}

bool InRange(double value, double min, double max) { return value >= min && value <= max; }

void Fail(ItemResult& r, const std::string& why) {
    r.outcome = Outcome::Fail;
    if (!r.detail.empty()) r.detail += "; ";
    r.detail += why;
}

// "00000101"
std::string Binary8(uint8_t value) {
    std::string bits;
    for (int i = 7; i >= 0; --i) bits.push_back(((value >> i) & 1) != 0 ? '1' : '0');
    return bits;
}

I2cTarget TargetOf(const Device& d) {
    I2cTarget target;
    target.bus = d.busId;
    target.muxAddr = d.muxAddr;
    target.muxCh = d.muxCh;
    target.addr = d.addr;
    return target;
}

bool IsManual(ComponentKind kind) {
    return kind == ComponentKind::ManualGpio || kind == ComponentKind::ManualPca || kind == ComponentKind::ManualMcpOut;
}

}  // namespace

QcRunner::QcRunner(MainBoard& board, const TestConfig& config, Prompt prompt)
    : board_(board), prompt_(std::move(prompt)) {
    for (const Board& b : config.boards) {
        for (const Device& d : b.devices) {
            if (b.IsI2c()) {
                TestItem ackCheck;
                ackCheck.id.board = b.name;
                ackCheck.id.device = d.role;
                ackCheck.id.component = kAckCheckName;
                ackCheck.device = &d;
                ackCheck.enabled = b.enabled && d.enabled;
                items_.push_back(ackCheck);
            }
            for (const Component& c : d.components) {
                TestItem item;
                item.id.board = b.name;
                item.id.device = d.role;
                item.id.component = c.name;
                item.device = &d;
                item.component = &c;
                item.enabled = b.enabled && d.enabled;
                items_.push_back(item);
            }
        }
    }
}

std::vector<ItemResult> QcRunner::Run(const Logger& onResult) {
    std::vector<ItemResult> results;
    const Device* deadDevice = nullptr;  // the last device whose ACK check failed
    for (const TestItem& item : items_) {
        ItemResult r;
        if (item.component != nullptr && item.device == deadDevice) {
            r.id = item.id;
            r.outcome = Outcome::Skip;
            r.detail = "not tested, the IC did not pass I2C_PING";
        } else {
            r = RunItem(item);
        }
        if (item.component == nullptr && r.outcome == Outcome::Fail) deadDevice = item.device;
        if (onResult) onResult(r);
        results.push_back(r);
    }
    return results;
}

ItemResult QcRunner::RunItem(const TestItem& item) {
    ItemResult r;
    r.id = item.id;
    if (!item.enabled) {
        r.outcome = Outcome::Skip;
        r.detail = "disabled in the config";
        return r;
    }

    const Device& d = *item.device;
    if (item.component == nullptr) {
        RunAckCheck(d, r);
        return r;
    }
    const Component& c = *item.component;
    if (IsManual(c.kind)) {
        RunManual(item, r);
        return r;
    }
    switch (c.kind) {
        case ComponentKind::AdcPower:
            RunAdcPower(c, r);
            break;
        case ComponentKind::McpReadGpb:
            RunMcpReadGpb(d, r);
            break;
        case ComponentKind::Mprls:
            RunMprls(d, c, r);
            break;
        case ComponentKind::Sht41:
            RunSht41(d, c, r);
            break;
        case ComponentKind::Npi:
            RunNpi(d, c, r);
            break;
        case ComponentKind::Tca9548Init:
            RunTca9548Init(d, r);
            break;
        case ComponentKind::Ads1015Channel:
            RunAds1015Channel(d, c, r);
            break;
        case ComponentKind::ManualGpio:
        case ComponentKind::ManualPca:
        case ComponentKind::ManualMcpOut:
            break;  // handled above
    }
    return r;
}

void QcRunner::RunAckCheck(const Device& d, ItemResult& r) {
    Result<uint8_t> ack = board_.I2cPing(TargetOf(d));
    if (!ack.Ok()) {
        Fail(r, ack.status.Describe());
        return;
    }
    r.measured = "ACK_OK=" + std::to_string(ack.value);
    if (ack.value != 1) Fail(r, "no I2C ACK from the IC");
}

void QcRunner::RunAdcPower(const Component& c, ItemResult& r) {
    Result<PowerReading> reading = board_.ReadPowerStatus();
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    const PowerReading& p = reading.value;
    uint16_t mv = 0;
    if (c.key == "v24") {
        mv = p.v24Mv;
    } else if (c.key == "v12") {
        mv = p.v12Mv;
    } else if (c.key == "v5") {
        mv = p.v5Mv;
    } else if (c.key == "v3v3") {
        mv = p.v3v3Mv;
    } else {
        mv = p.orinMv;  // "orin_v", the only other key the config loader accepts
    }
    const double volts = mv / 1000.0;
    const std::string unit = c.unit.empty() ? "V" : c.unit;
    r.measured = FormatFixed(volts, 3) + " " + unit + " " + FormatLimits(c.min, c.max);
    if (!InRange(volts, c.min, c.max)) Fail(r, "out of range");
}

Status QcRunner::SetManualOutput(const Device& d, const Component& c, bool on) {
    if (c.kind == ComponentKind::ManualGpio) {
        const uint16_t mask = static_cast<uint16_t>(1u << c.bit);
        return board_.GpioWrite(mask, on ? mask : 0);
    }

    Result<uint8_t> okFlag;
    if (c.kind == ComponentKind::ManualPca) {
        const uint8_t duty = on ? static_cast<uint8_t>(c.duty) : 0;
        okFlag = board_.Pca9685Set(d.busId, d.addr, static_cast<uint8_t>(c.channel), duty);
    } else {
        const uint8_t mask = static_cast<uint8_t>(1u << c.bit);
        okFlag = board_.Mcp23017Set(d.busId, d.addr, mask, on ? mask : 0);
    }
    if (!okFlag.Ok()) return okFlag.status;
    if (okFlag.value != 1) return Status::Fail(Err::Device, "board answered OK=" + std::to_string(okFlag.value));
    return Status::Success();
}

void QcRunner::RunManual(const TestItem& item, ItemResult& r) {
    const Device& d = *item.device;
    const Component& c = *item.component;
    if (c.kind == ComponentKind::ManualGpio) {
        r.measured = "GPIO bit " + std::to_string(c.bit);
    } else if (c.kind == ComponentKind::ManualPca) {
        r.measured =
            "PCA9685 " + HexByte(d.addr) + " CH" + std::to_string(c.channel) + " " + std::to_string(c.duty) + "%";
    } else {
        r.measured = "MCP23017 " + HexByte(d.addr) + " GPA" + std::to_string(c.bit);
    }

    Status on = SetManualOutput(d, c, true);
    if (!on.Ok()) {
        Fail(r, "turning on failed: " + on.Describe());
        return;
    }

    const bool confirmed = prompt_ ? prompt_(item.id, c.prompt) : false;
    r.measured += confirmed ? ", operator: YES" : ", operator: NO";
    if (!confirmed) Fail(r, "operator did not confirm the action");

    Status off = SetManualOutput(d, c, false);
    if (!off.Ok()) Fail(r, "turning off failed: " + off.Describe());
}

void QcRunner::RunMcpReadGpb(const Device& d, ItemResult& r) {
    Result<uint8_t> gpb = board_.Mcp23017ReadIn(d.busId, d.addr);
    if (!gpb.Ok()) {
        Fail(r, gpb.status.Describe());
        return;
    }
    r.measured = "GPB=" + HexByte(gpb.value) + " (" + Binary8(gpb.value) + ")";
}

void QcRunner::RunMprls(const Device& d, const Component& c, ItemResult& r) {
    Result<MprlsReading> reading = board_.MprlsRead(TargetOf(d));
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    const double psi = reading.value.psiX100 / 100.0;
    r.measured =
        FormatFixed(psi, 2) + " psi " + FormatLimits(c.min, c.max) + ", status " + HexByte(reading.value.status);
    if (!InRange(psi, c.min, c.max)) Fail(r, "pressure out of range");
    if (reading.value.status != proto::status::kOk) Fail(r, "status is not 0x00");
}

void QcRunner::RunSht41(const Device& d, const Component& c, ItemResult& r) {
    Result<Sht41Reading> reading = board_.Sht41Read(TargetOf(d));
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    const double celsius = reading.value.tempX100 / 100.0;
    const double humidity = reading.value.rhX100 / 100.0;
    r.measured = FormatFixed(celsius, 2) + " C " + FormatLimits(c.min, c.max) + ", " + FormatFixed(humidity, 2) +
                 " %RH " + FormatLimits(c.rhMin, c.rhMax);
    if (!InRange(celsius, c.min, c.max)) Fail(r, "temperature out of range");
    if (!InRange(humidity, c.rhMin, c.rhMax)) Fail(r, "humidity out of range");
}

void QcRunner::RunNpi(const Device& d, const Component& c, ItemResult& r) {
    Result<NpiReading> reading = board_.NpiRead(TargetOf(d));
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    r.measured = "raw " + std::to_string(reading.value.raw14) + " " + FormatLimits(c.min, c.max) + ", bridge " +
                 HexByte(reading.value.bridgeStatus);
    if (!InRange(reading.value.raw14, c.min, c.max)) Fail(r, "raw value out of range");
    if (reading.value.bridgeStatus != proto::status::kOk) Fail(r, "bridge status is not 0x00");
}

void QcRunner::RunTca9548Init(const Device& d, ItemResult& r) {
    Result<Tca9548Reading> reading = board_.Tca9548Test(d.busId, d.addr);
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    r.measured = "OK=" + std::to_string(reading.value.ok) + ", mask read-back " + HexByte(reading.value.maskReadback);
    if (reading.value.ok != 1) Fail(r, "board answered OK=" + std::to_string(reading.value.ok));
}

void QcRunner::RunAds1015Channel(const Device& d, const Component& c, ItemResult& r) {
    Result<Ads1015Reading> reading = board_.Ads1015ReadChannel(TargetOf(d), static_cast<uint8_t>(c.channel));
    if (!reading.Ok()) {
        Fail(r, reading.status.Describe());
        return;
    }
    r.measured = std::to_string(reading.value.mv) + " mV " + FormatLimits(c.min, c.max) + ", raw " +
                 std::to_string(reading.value.raw12);
    if (!InRange(reading.value.mv, c.min, c.max)) Fail(r, "voltage out of range");
}

}  // namespace bt
