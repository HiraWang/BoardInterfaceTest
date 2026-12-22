#pragma once

#include <cstdint>
#include <memory>

#include "core/main_board.h"
#include "core/serial_port.h"
#include "core/test_config.h"

namespace bt {

constexpr int kDefaultTimeoutMs = 2000;  // wait for one reply frame

// How to reach the main board.
struct Connection {
    SerialConfig serial;
    uint8_t modId = 0;
    uint8_t mcuId = 0;
    int timeoutMs = kDefaultTimeoutMs;
};

// The connection given by uart_master of the config; the front end may override single fields afterwards.
Connection DefaultConnection(const TestConfig& config);

// Opens the serial port of `conn`.
Result<std::unique_ptr<MainBoard>> OpenMainBoard(const Connection& conn);

// A simulated main board on which every device of the config answers. The port settings of `conn` are not used.
std::unique_ptr<MainBoard> OpenMockMainBoard(const Connection& conn, const TestConfig& config, bool injectFault);

}  // namespace bt
