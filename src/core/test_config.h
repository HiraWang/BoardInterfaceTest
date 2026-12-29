#pragma once

// Test configuration file (e.g. config/test_config_3boards.json): boards -> devices -> components.
// Every component is one QC test item, and so is the ACK check of every device on an I2C board.

#include <cstdint>
#include <string>
#include <vector>

#include "core/status.h"

namespace bt {

enum class ComponentKind {
    AdcPower,       // ADC_PWR: one rail of POWER_STATUS, limits in V
    ManualGpio,     // MANUAL_GPIO: GPIO_WRITE one bit on, operator confirms, then off
    ManualPca,      // MANUAL_PCA: PCA9685_SET one channel to `duty`, operator confirms, then duty 0
    ManualMcpOut,   // MANUAL_MCP_OUT: MCP23017_SET one GPA bit on, operator confirms, then off
    McpReadGpb,     // MCP_READ_GPB: MCP23017_READ_IN, the value is only reported
    Mprls,          // MPRLS: MPRLS_READ, limits in psi
    Sht41,          // SHT41: SHT41_READ, temperature and humidity limits
    Npi,            // NPI: NPI_READ, limits on the 14-bit raw value
    Tca9548Init,    // TCA9548_INIT: TCA9548_TEST, OK flag 1; the read-back mask is only reported
    Ads1015Channel  // ADS1015_CH: ADS1015_READ_CH, limits in mV
};

const char* ToString(ComponentKind kind);  // the JSON spelling, e.g. "ADC_PWR"

struct Component {
    std::string name;
    ComponentKind kind = ComponentKind::AdcPower;
    std::string prompt;  // manual kinds: question shown to the operator
    std::string key;     // ADC_PWR: v24, v12, v5, v3v3, orin_v
    std::string unit;    // ADC_PWR: display unit (optional)
    int bit = 0;         // MANUAL_GPIO (0..15), MANUAL_MCP_OUT (0..7)
    int channel = 0;     // MANUAL_PCA (0..15), ADS1015_CH (0..3)
    int duty = 0;        // MANUAL_PCA, percent
    // Limits, inclusive. ADC_PWR: V; MPRLS: psi; SHT41: temperature in C; NPI: raw counts; ADS1015_CH: mV.
    double min = 0.0;
    double max = 0.0;
    double rhMin = 0.0;  // SHT41 relative humidity, %
    double rhMax = 0.0;
};

struct Device {
    std::string role;
    std::string ic;  // chip name, report only ("PCA9685")
    uint8_t busId = 0;
    uint8_t addr = 0;     // 7-bit
    uint8_t muxAddr = 0;  // 0x00: not behind a multiplexer
    uint8_t muxCh = 0;
    bool enabled = true;
    std::vector<Component> components;
};

struct Board {
    std::string name;
    std::string busType;  // "I2C": every device gets an ACK check; anything else ("INTERNAL"): none
    std::string bus;      // report only ("I2C5", "MCU")
    bool enabled = true;
    std::vector<Device> devices;

    bool IsI2c() const { return busType == "I2C"; }
};

struct UartMaster {
    std::string port;
    uint32_t baud = 0;
    uint8_t modId = 0;
    uint8_t mcuId = 0;
};

struct TestConfig {
    std::string profileName;
    std::string schemaVersion;
    uint32_t textCrc32 = 0;  // CRC-32 of the JSON text (without BOM), tells whether two runs used the same config
    UartMaster uart;
    std::vector<Board> boards;
};

// Loads and validates the whole file; errors name the JSON path, e.g. "boards[1].devices[3].components[0]".
Result<TestConfig> LoadTestConfig(const std::string& path);
Result<TestConfig> ParseTestConfig(const std::string& jsonText);

}  // namespace bt
