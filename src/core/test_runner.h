#pragma once

#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "core/device_node.h"

namespace bt {

enum class Iface { I2C, RS485, USB };
enum class Outcome { Pass, Fail, Skip };

const char* ToString(Iface i);
const char* ToString(Outcome o);

// Nothing here depends on the DUT's real specification: every value is a default that the command line can override.
struct TestOptions {
    int iterations = 20;      // random payloads per case
    uint32_t seed = 1;        // same seed -> same payload sequence
    size_t maxPayload = 32;   // random payload length is in [1, maxPayload]
    int timeoutMs = 500;      // wait for slave-side data

    // I2C
    uint8_t arduinoI2cAddr = 0x30;  // address the Arduino answers to when it is the slave
    uint8_t dutI2cAddr = 0x42;      // address the DUT answers to when it is the slave
    uint8_t absentI2cAddr = 0x6B;   // nobody answers here -> expect NACK
    std::vector<uint8_t> i2cSweepAddrs = {0x08, 0x2A, 0x55, 0x77};  // slave addresses tried in the address sweep
    std::vector<uint32_t> i2cSpeeds = {100000, 400000};
    std::vector<size_t> i2cLengths = {1, 2, 7, 8, 9, 15, 16, 17, 31, 32};

    // RS485
    uint32_t rs485Baud = 115200;  // used by every RS485 case that is not a baud sweep
    std::vector<uint32_t> rs485Bauds = {9600, 115200};
    std::vector<std::string> rs485Formats = {"8N1", "8E1", "8O1", "8N2"};
    std::vector<size_t> rs485Lengths = {1, 8, 32, 64, 128, 255};

    // both
    size_t patternLen = 16;  // length of the fixed test patterns (00, FF, 55, AA, incrementing, walking 1/0)
    int burstCount = 100;    // back-to-back transactions in the burst case
};

// A test case is identified by four fields so that reports can print them as aligned columns.
struct CaseId {
    std::string iface;    // "i2c", "rs485", "usb", "ping"
    std::string item;     // "write", "read", "echo", ...
    std::string dir;      // "arduino->dut", or the board name for ping
    std::string setting;  // "@100k", "@115200", ...
};

struct TestResult {
    CaseId id;
    std::string name;  // the four fields joined with spaces
    Outcome outcome = Outcome::Pass;
    int iterations = 0;
    int failures = 0;
    std::string detail;  // first failure, or the reason for a skip
};

// Runs every interface in both directions: Arduino master -> DUT slave, then DUT master -> Arduino slave.
class TestRunner {
public:
    using Logger = std::function<void(const std::string&)>;

    TestRunner(DeviceNode& arduino, DeviceNode& dut, TestOptions options, Logger log = {});

    std::vector<TestResult> Run(const std::vector<Iface>& interfaces);

private:
    using Iteration = std::function<Status(int)>;  // one iteration of a case, gets its index
    using Setup = std::function<Status()>;         // runs before every iteration of a case

    class CaseGroup;  // cases that share report columns, boards and setup (defined in test_runner.cpp)

    // One direction of a bus: who drives it and who answers.
    struct I2cLink {
        DeviceNode& master;
        DeviceNode& slave;
        uint8_t slaveAddr;
    };
    struct Rs485Link {
        DeviceNode& tx;
        DeviceNode& rx;
    };

    struct Pattern {
        std::string name;
        Bytes data;
    };

    void RunI2c(std::vector<TestResult>& out);
    void AddI2cCasesPerSpeed(CaseGroup& cases, const I2cLink& link);
    void AddI2cCasesOnce(CaseGroup& cases, const I2cLink& link);
    void RunRs485(std::vector<TestResult>& out);
    void AddRs485Cases(std::vector<TestResult>& out, const Rs485Link& link);
    void RunUsb(std::vector<TestResult>& out);

    // Resets both boards, then calls `iteration(0 .. count-1)`; every failing iteration is counted.
    TestResult RunCase(const CaseId& id, DeviceNode& boardA, DeviceNode& boardB, int count,
                       const Iteration& iteration);

    // One complete exchange, returns the first error or a mismatch.
    Status I2cWriteCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& payload);
    Status I2cReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& reply);
    Status I2cWriteReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& written,
                             const Bytes& reply);
    Status Rs485Check(DeviceNode& tx, DeviceNode& rx, const Bytes& payload);
    Status Rs485EchoCheck(DeviceNode& tx, DeviceNode& echoer, const Bytes& payload);

    Bytes RandomBytes(size_t len);
    Bytes RandomPayload();
    std::vector<Pattern> Patterns() const;
    static Status ExpectEqual(const char* what, const Bytes& want, const Bytes& got);
    void Log(const std::string& text) const {
        if (log_) log_(text);
    }

    DeviceNode& arduino_;
    DeviceNode& dut_;
    TestOptions opt_;
    Logger log_;
    std::mt19937 rng_;
};

}  // namespace bt
