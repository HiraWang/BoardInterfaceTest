#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/main_board.h"
#include "core/test_config.h"

namespace bt {

enum class Outcome { Pass, Fail, Skip };

const char* ToString(Outcome o);

// ItemId::component of the ACK check of a device.
constexpr const char* kAckCheckName = "I2C_PING";

// Report columns of one test item.
struct ItemId {
    std::string board;      // "MB_MCU_V2.2"
    std::string device;     // device role, "POWER_ADC"
    std::string component;  // "24V_DET (PB1)"
};

// One component of the config = one test item. Every device of an I2C board also gets an ACK check (I2C_PING) in front
// of its components.
struct TestItem {
    ItemId id;
    const Device* device = nullptr;
    const Component* component = nullptr;  // nullptr: the ACK check of the device
    bool enabled = true;                   // false when the board or the device is disabled -> reported as SKIP
};

struct ItemResult {
    ItemId id;
    Outcome outcome = Outcome::Pass;
    std::string measured;  // what the board reported, decoded, with the limits
    std::string detail;    // why it failed / was skipped
};

// Runs every item, in config file order, against the main board. When a device does not ACK, its components are
// reported as SKIP without being tested.
class QcRunner {
public:
    // Asks the operator the component's question; true = the operator saw / heard the expected action.
    using Prompt = std::function<bool(const ItemId& id, const std::string& question)>;
    // Called after each item, so results can be shown while the run is still going.
    using Logger = std::function<void(const ItemResult& result)>;

    QcRunner(MainBoard& board, const TestConfig& config, Prompt prompt);

    const std::vector<TestItem>& Items() const { return items_; }

    std::vector<ItemResult> Run(const Logger& onResult);

private:
    ItemResult RunItem(const TestItem& item);

    void RunAckCheck(const Device& d, ItemResult& r);
    void RunAdcPower(const Component& c, ItemResult& r);
    void RunManual(const TestItem& item, ItemResult& r);
    void RunMcpReadGpb(const Device& d, ItemResult& r);
    void RunMprls(const Device& d, const Component& c, ItemResult& r);
    void RunSht41(const Device& d, const Component& c, ItemResult& r);
    void RunNpi(const Device& d, const Component& c, ItemResult& r);
    void RunTca9548Init(const Device& d, ItemResult& r);
    void RunAds1015Channel(const Device& d, const Component& c, ItemResult& r);

    // Output on / off for the manual kinds.
    Status SetManualOutput(const Device& d, const Component& c, bool on);

    MainBoard& board_;
    Prompt prompt_;
    std::vector<TestItem> items_;
};

}  // namespace bt
