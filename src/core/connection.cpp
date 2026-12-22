#include "core/connection.h"

#include <utility>

#include "core/mock_main_board.h"
#include "core/protocol.h"

namespace bt {

namespace {

std::unique_ptr<MainBoard> MakeMainBoard(std::unique_ptr<ITransport> transport, const Connection& conn) {
    std::unique_ptr<MainBoard> board =
        std::make_unique<MainBoard>(std::move(transport), proto::SlaveAddress(conn.modId, conn.mcuId));
    board->SetTimeoutMs(conn.timeoutMs);
    return board;
}

}  // namespace

Connection DefaultConnection(const TestConfig& config) {
    Connection conn;
    conn.serial.port = config.uart.port;
    conn.serial.baud = config.uart.baud;
    conn.modId = config.uart.modId;
    conn.mcuId = config.uart.mcuId;
    return conn;
}

Result<std::unique_ptr<MainBoard>> OpenMainBoard(const Connection& conn) {
    Result<std::unique_ptr<SerialPort>> port = SerialPort::Open(conn.serial);
    if (!port.Ok()) return Result<std::unique_ptr<MainBoard>>::Fail(port.status);
    return Result<std::unique_ptr<MainBoard>>::Success(MakeMainBoard(std::move(port.value), conn));
}

std::unique_ptr<MainBoard> OpenMockMainBoard(const Connection& conn, const TestConfig& config, bool injectFault) {
    std::shared_ptr<MockMainBoard> mock = std::make_shared<MockMainBoard>(proto::SlaveAddress(conn.modId, conn.mcuId));
    for (const Board& b : config.boards) {
        for (const Device& d : b.devices) {
            I2cTarget target;
            target.bus = d.busId;
            target.muxAddr = d.muxAddr;
            target.muxCh = d.muxCh;
            target.addr = d.addr;
            mock->AddChip(target);
        }
    }
    mock->SetInjectFault(injectFault);
    return MakeMainBoard(std::make_unique<MockTransport>(mock), conn);
}

}  // namespace bt
