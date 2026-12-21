#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/transport.h"

namespace bt {

struct SerialConfig {
    std::string port;        // "COM5" (COM10 and above are handled automatically)
    uint32_t baud = 921600;  // 8N1, no flow control
    // On MB_MCU the USB-UART bridge (FT232RL) uses DTR / RTS to enter the bootloader, so both stay
    // deasserted unless asked for (see docs/OPEN_ITEMS.md).
    bool dtr = false;
    bool rts = false;
};

// Win32 serial port. On non-Windows hosts Open() returns NotSupported (only so the code still builds).
class SerialPort : public ITransport {
public:
    static Result<std::unique_ptr<SerialPort>> Open(const SerialConfig& cfg);
    static std::vector<std::string> ListPorts();

    ~SerialPort() override;
    SerialPort(const SerialPort&) = delete;
    SerialPort& operator=(const SerialPort&) = delete;

    Status Write(const uint8_t* data, size_t len) override;
    Result<size_t> Read(uint8_t* buf, size_t maxLen, int timeoutMs) override;
    void DiscardInput() override;

private:
    SerialPort();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace bt
