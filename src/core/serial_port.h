#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/transport.h"

namespace bt {

struct SerialConfig {
    std::string port;          // "COM5" (COM10 and above are handled automatically)
    uint32_t baud = 115200;    // 8N1, no flow control
    // Opening the port toggles DTR, which resets most Arduino boards (Uno/Nano/Mega).
    // Wait this long after opening so the sketch is running before the first command.
    int resetDelayMs = 0;
    bool dtr = true;
};

// Win32 serial port. On non-Windows hosts open() returns NotSupported (only so the code still builds).
class SerialPort : public ITransport {
public:
    static Result<std::unique_ptr<SerialPort>> open(const SerialConfig& cfg);
    static std::vector<std::string> listPorts();

    ~SerialPort() override;
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    std::string name() const override;
    Status write(const uint8_t* data, size_t len) override;
    Result<size_t> read(uint8_t* buf, size_t maxLen, int timeoutMs) override;
    void discardInput() override;

private:
    SerialPort();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace bt
