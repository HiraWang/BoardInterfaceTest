#pragma once

#include <cstdint>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "core/device_node.h"

namespace bt {

enum class Iface { I2C, RS485, USB };
enum class Outcome { Pass, Fail, Skip };

const char* toString(Iface i);
const char* toString(Outcome o);

struct TestOptions {
    int iterations = 20;      // random payloads per case
    uint32_t seed = 1;        // same seed -> same payload sequence
    size_t maxPayload = 32;   // payload length is random in [1, maxPayload]
    int timeoutMs = 500;      // wait for slave-side data

    uint8_t arduinoI2cAddr = 0x30;  // address the Arduino answers to when it is the slave
    uint8_t dutI2cAddr = 0x42;      // address the DUT answers to when it is the slave
    uint8_t absentI2cAddr = 0x6B;   // nobody answers here -> expect NACK

    std::vector<uint32_t> i2cSpeeds = {100000, 400000};
    std::vector<uint32_t> rs485Bauds = {9600, 115200};
};

struct TestResult {
    std::string name;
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

    std::vector<TestResult> run(const std::vector<Iface>& interfaces);

private:
    using Iteration = std::function<Status(int)>;

    void runI2c(std::vector<TestResult>& out);
    void runRs485(std::vector<TestResult>& out);
    void runUsb(std::vector<TestResult>& out);

    TestResult runCase(const std::string& name, DeviceNode& a, DeviceNode& b, const Iteration& iteration);
    Bytes randomPayload();
    static Status expectEqual(const char* what, const Bytes& want, const Bytes& got);
    void log(const std::string& s) const {
        if (log_) log_(s);
    }

    DeviceNode& arduino_;
    DeviceNode& dut_;
    TestOptions opt_;
    Logger log_;
    std::mt19937 rng_;
};

}  // namespace bt
