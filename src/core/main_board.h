#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "core/frame.h"
#include "core/transport.h"

namespace bt {

// The I2C chip a command talks to. muxAddr 0x00 means the chip is not behind a TCA9548 multiplexer.
struct I2cTarget {
    uint8_t bus = 0;
    uint8_t muxAddr = 0;
    uint8_t muxCh = 0;
    uint8_t addr = 0;  // 7-bit
};

struct PowerReading {
    uint16_t v24Mv = 0;
    uint16_t v12Mv = 0;
    uint16_t v5Mv = 0;
    uint16_t v3v3Mv = 0;
    uint16_t orinMv = 0;
    uint8_t orinOk = 0;
};

struct MprlsReading {
    int32_t psiX100 = 0;
    uint8_t status = 0;
};

struct Sht41Reading {
    int16_t tempX100 = 0;
    uint16_t rhX100 = 0;
};

struct NpiReading {
    uint16_t raw14 = 0;
    uint8_t bridgeStatus = 0;
};

struct Tca9548Reading {
    uint8_t ok = 0;
    uint8_t maskReadback = 0;
};

struct Ads1015Reading {
    int16_t mv = 0;
    int16_t raw12 = 0;
};

// The only API to the main board (MB_MCU). One call = one request frame and one response frame.
// The typed calls fail with Err::Device when STATUS != OK and with Err::Protocol when the payload is too short.
class MainBoard {
public:
    using Trace = std::function<void(const std::string& dir, const Bytes& frame)>;

    MainBoard(std::unique_ptr<ITransport> transport, uint8_t slaveAddr);

    void SetTimeoutMs(int ms) { timeoutMs_ = ms; }
    void SetTrace(Trace trace) { trace_ = std::move(trace); }
    uint8_t SlaveAddr() const { return slaveAddr_; }

    // Raw exchange. Fails only on transport / framing errors; a STATUS != OK reply is returned as is.
    Result<Response> Transact(uint8_t scmd, const Bytes& payload);

    // Debugging only: writes `data` as is (no address, no CRC added) and returns whatever arrives, until the line has
    // been quiet for a moment. An empty value means no answer.
    Result<Bytes> ExchangeRaw(const Bytes& data);

    Result<PowerReading> ReadPowerStatus();
    Result<uint8_t> I2cPing(const I2cTarget& target);  // ACK_OK flag
    Status GpioWrite(uint16_t mask, uint16_t value);
    Result<uint8_t> Pca9685Set(uint8_t bus, uint8_t addr, uint8_t channel, uint8_t dutyPercent);  // OK flag
    Result<uint8_t> Mcp23017Set(uint8_t bus, uint8_t addr, uint8_t maskA, uint8_t valueA);        // OK flag
    Result<uint8_t> Mcp23017ReadIn(uint8_t bus, uint8_t addr);                                    // GPB value
    Result<MprlsReading> MprlsRead(const I2cTarget& target);
    Result<Sht41Reading> Sht41Read(const I2cTarget& target);
    Result<NpiReading> NpiRead(const I2cTarget& target);
    Result<Tca9548Reading> Tca9548Test(uint8_t bus, uint8_t muxAddr);
    Result<Ads1015Reading> Ads1015ReadChannel(const I2cTarget& target, uint8_t channel);

private:
    // Transact() plus the STATUS and minimum payload size checks; `payload` receives RESP_PAYLOAD.
    Status Call(uint8_t scmd, const Bytes& request, size_t minResponseSize, Bytes& payload);
    // Reads until the reply to `request` arrives. Anything else on the line is dropped, until the timeout.
    Result<Response> ReceiveResponse(const Request& request);

    std::unique_ptr<ITransport> transport_;
    uint8_t slaveAddr_;
    uint16_t seq_ = 0;
    int timeoutMs_ = 2000;
    Trace trace_;
};

}  // namespace bt
