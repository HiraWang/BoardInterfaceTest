#pragma once

#include <atomic>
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
    // Skipped although the config asks for it: not selected, manual items left out, or the run was stopped. The board
    // as a whole must then not be called good.
    bool leftOut = false;
};

// What to run; the defaults run every item. Items left out are reported as SKIP.
struct RunOptions {
    // One flag per QcRunner::Items() entry; empty = all items. Selecting a component also runs the ACK check of its IC.
    std::vector<bool> selected;
    bool skipManual = false;  // leave out the items that ask the operator
    // Set to true from another thread to stop: the item in progress is finished (its output is turned off), the rest is
    // not run. A Prompt that is waiting must return false by itself.
    const std::atomic<bool>* cancel = nullptr;
    // Called before each item, also before one that is then skipped; `index` is its Items() entry.
    std::function<void(size_t index, const TestItem& item)> onItemStart;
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

    // One result per Items() entry, whatever the options leave out.
    std::vector<ItemResult> Run(const Logger& onResult, const RunOptions& options = RunOptions{});

private:
    // Whether item `index` was asked for by RunOptions::selected.
    bool IsSelected(size_t index, const RunOptions& options) const;
    // Fills `r` as SKIP and returns true when item `index` must not run. `deadDevice` is the last device whose ACK
    // check failed.
    bool SkipItem(size_t index, const RunOptions& options, const Device* deadDevice, ItemResult& r) const;
    bool Cancelled() const { return cancel_ != nullptr && cancel_->load(); }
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
    const std::atomic<bool>* cancel_ = nullptr;  // RunOptions::cancel of the run in progress
};

}  // namespace bt
