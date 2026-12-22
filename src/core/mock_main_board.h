#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "core/frame.h"
#include "core/main_board.h"
#include "core/transport.h"

namespace bt {

// Simulated MB_MCU main board: decodes request frames and answers like the real firmware should,
// so the whole QC flow can run without hardware.
class MockMainBoard {
public:
    explicit MockMainBoard(uint8_t slaveAddr);

    // An I2C chip that answers. Commands to any other target fail like a missing chip.
    void AddChip(const I2cTarget& target);

    // Makes several commands answer wrongly (out-of-range value, bad CRC, ERR_HW, bad status byte, OK flag 0, no ACK).
    void SetInjectFault(bool on) { injectFault_ = on; }

    // One request frame in, the reply frame out (empty when the board would stay silent).
    Bytes HandleFrame(const Bytes& requestBytes);

private:
    Response Execute(const Request& request);
    bool HasChip(const I2cTarget& target) const;
    bool HasDirectChip(uint8_t bus, uint8_t addr) const;  // not behind a multiplexer

    uint8_t slaveAddr_;
    bool injectFault_ = false;
    std::vector<I2cTarget> chips_;
};

// ITransport whose other end is a MockMainBoard.
class MockTransport : public ITransport {
public:
    explicit MockTransport(std::shared_ptr<MockMainBoard> board);

    Status Write(const uint8_t* data, size_t len) override;
    Result<size_t> Read(uint8_t* buf, size_t maxLen, int timeoutMs) override;
    void DiscardInput() override {
        rx_.clear();
        pending_.clear();  // a new request starts here, whatever incomplete bytes were sent before
    }

private:
    std::shared_ptr<MockMainBoard> board_;
    Bytes pending_;           // written bytes not yet forming a complete frame
    std::deque<uint8_t> rx_;  // reply bytes waiting to be read
};

}  // namespace bt
