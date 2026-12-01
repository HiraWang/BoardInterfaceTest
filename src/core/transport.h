#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "core/status.h"

namespace bt {

// Byte pipe to one board. Implemented by SerialPort (real hardware) and MockTransport (no hardware).
class ITransport {
public:
    virtual ~ITransport() = default;

    virtual std::string Name() const = 0;

    virtual Status Write(const uint8_t* data, size_t len) = 0;

    // Waits up to timeoutMs for at least one byte. Value = number of bytes read, 0 means timeout.
    virtual Result<size_t> Read(uint8_t* buf, size_t maxLen, int timeoutMs) = 0;

    // Drops anything already received (boot banners, stale replies).
    virtual void DiscardInput() {}
};

}  // namespace bt
