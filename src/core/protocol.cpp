#include "core/protocol.h"

namespace bt::proto {

const char* CommandName(uint8_t code) {
    switch (code) {
        case scmd::kPowerStatus:
            return "POWER_STATUS";
        case scmd::kI2cTransfer:
            return "I2C_TRANSFER";
        case scmd::kTecRead:
            return "TEC_READ";
        case scmd::kGpioWrite:
            return "GPIO_WRITE";
        case scmd::kGpioRead:
            return "GPIO_READ";
        case scmd::kI2cScan:
            return "I2C_SCAN";
        case scmd::kI2cPing:
            return "I2C_PING";
        case scmd::kPca9685Set:
            return "PCA9685_SET";
        case scmd::kMcp23017Set:
            return "MCP23017_SET";
        case scmd::kMcp23017ReadIn:
            return "MCP23017_READ_IN";
        case scmd::kMprlsRead:
            return "MPRLS_READ";
        case scmd::kSht41Read:
            return "SHT41_READ";
        case scmd::kNpiRead:
            return "NPI_READ";
        case scmd::kTca9548Test:
            return "TCA9548_TEST";
        case scmd::kAds1015ReadCh:
            return "ADS1015_READ_CH";
    }
    return "?";
}

const char* StatusName(uint8_t code) {
    switch (code) {
        case status::kOk:
            return "OK";
        case status::kErrHw:
            return "ERR_HW";
    }
    return "?";
}

}  // namespace bt::proto
