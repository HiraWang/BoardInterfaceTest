#pragma once

#include <memory>
#include <string>

#include "core/hex.h"
#include "core/line_channel.h"
#include "core/protocol.h"
#include "core/status.h"

namespace bt {

// One board (Arduino or DUT) as seen from the PC. This is the API the CLI, the test runner and the
// future GUI all use; they never touch the transport or the command strings directly.
class DeviceNode {
public:
    DeviceNode(std::string label, std::unique_ptr<LineChannel> channel);

    const std::string& Label() const { return label_; }
    void SetTrace(LineChannel::Trace trace) { channel_->SetTrace(std::move(trace)); }

    // Time allowed for a command that has no waiting of its own.
    void SetCommandTimeoutMs(int ms) { cmdTimeoutMs_ = ms; }

    // Escape hatch: send any command line, get the reply payload.
    Result<std::string> Raw(const std::string& command, int extraTimeoutMs = 0);

    // --- common
    Result<std::string> Ping();  // firmware id string
    Status Reset();

    // --- I2C
    Status I2cSetSpeed(uint32_t hz);
    Status I2cSlaveArm(uint8_t addr7, const Bytes& readReply = {});
    Result<Bytes> I2cSlaveFetch(int timeoutMs);
    Status I2cMasterWrite(uint8_t addr7, const Bytes& data);  // Err::Nack when nobody answers
    Result<Bytes> I2cMasterRead(uint8_t addr7, size_t len);
    Result<Bytes> I2cMasterWriteRead(uint8_t addr7, const Bytes& data, size_t readLen);  // repeated start

    // --- RS485
    Status Rs485Config(uint32_t baud, const std::string& format = proto::kRs485DefaultFormat);
    Status Rs485Echo(bool on);
    Status Rs485RxArm();
    Status Rs485Send(const Bytes& data);
    Result<Bytes> Rs485RxFetch(int timeoutMs);

    // --- USB: not defined yet
    Status UsbSelfTest();

private:
    Result<Bytes> ToBytes(const Result<std::string>& r);

    std::string label_;
    std::unique_ptr<LineChannel> channel_;
    int cmdTimeoutMs_ = 500;
};

}  // namespace bt
