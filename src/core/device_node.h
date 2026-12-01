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

    const std::string& label() const { return label_; }
    void setTrace(LineChannel::Trace trace) { channel_->setTrace(std::move(trace)); }

    // Time allowed for a command that has no waiting of its own.
    void setCommandTimeoutMs(int ms) { cmdTimeoutMs_ = ms; }

    // Escape hatch: send any command line, get the reply payload.
    Result<std::string> raw(const std::string& command, int extraTimeoutMs = 0);

    // --- common
    Result<std::string> ping();  // firmware id string
    Status reset();

    // --- I2C
    Status i2cSetSpeed(uint32_t hz);
    Status i2cSlaveArm(uint8_t addr7, const Bytes& readReply = {});
    Result<Bytes> i2cSlaveFetch(int timeoutMs);
    Status i2cMasterWrite(uint8_t addr7, const Bytes& data);  // Err::Nack when nobody answers
    Result<Bytes> i2cMasterRead(uint8_t addr7, size_t len);
    Result<Bytes> i2cMasterWriteRead(uint8_t addr7, const Bytes& data, size_t readLen);  // repeated start

    // --- RS485
    Status rs485Config(uint32_t baud, const std::string& format = proto::kRs485DefaultFormat);
    Status rs485Echo(bool on);
    Status rs485RxArm();
    Status rs485Send(const Bytes& data);
    Result<Bytes> rs485RxFetch(int timeoutMs);

    // --- USB: not defined yet
    Status usbSelfTest();

private:
    Result<Bytes> toBytes(const Result<std::string>& r);

    std::string label_;
    std::unique_ptr<LineChannel> channel_;
    int cmdTimeoutMs_ = 500;
};

}  // namespace bt
