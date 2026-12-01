#pragma once

#include <memory>
#include <string>

#include "core/hex.h"
#include "core/protocol.h"
#include "core/transport.h"

namespace bt {

// Software model of a board that speaks the protocol, wired to one peer. Lets the whole PC side
// (CLI, runner, future GUI) be developed and tested without any hardware.
class MockDevice {
public:
    explicit MockDevice(std::string firmwareId) : id_(std::move(firmwareId)) {}

    void Connect(MockDevice* peer) { peer_ = peer; }

    // Fault injection: flip one bit in every frame / write this device transmits.
    void SetRs485Corruption(bool on) { corruptRs485_ = on; }
    void SetI2cCorruption(bool on) { corruptI2c_ = on; }

    // Executes one command line, returns the reply line (no newline).
    std::string Handle(const std::string& line);

private:
    void ResetState();

    // Called by the peer (the "bus").
    bool BusI2cWrite(uint8_t addr, const Bytes& data);
    bool BusI2cRead(uint8_t addr, size_t len, Bytes& out);
    void BusRs485Receive(const Bytes& data, uint32_t baud, const std::string& format);

    std::string id_;
    MockDevice* peer_ = nullptr;
    bool corruptRs485_ = false;
    bool corruptI2c_ = false;

    bool i2cArmed_ = false;
    uint8_t i2cAddr_ = 0;
    Bytes i2cReadReply_;
    bool i2cHasRx_ = false;
    Bytes i2cRx_;

    uint32_t rs485Baud_ = proto::kRs485DefaultBaud;
    std::string rs485Format_ = proto::kRs485DefaultFormat;
    bool rs485Armed_ = false;
    bool rs485Echo_ = false;
    bool inEcho_ = false;
    bool rs485HasRx_ = false;
    Bytes rs485Rx_;
};

// Transport that feeds lines to a MockDevice and queues its replies.
class MockTransport : public ITransport {
public:
    MockTransport(std::string name, std::shared_ptr<MockDevice> device)
        : name_(std::move(name)), device_(std::move(device)) {}

    std::string Name() const override { return name_; }
    Status Write(const uint8_t* data, size_t len) override;
    Result<size_t> Read(uint8_t* buf, size_t maxLen, int timeoutMs) override;
    void DiscardInput() override { out_.clear(); }

private:
    std::string name_;
    std::shared_ptr<MockDevice> device_;
    std::string in_;
    std::string out_;
};

}  // namespace bt
