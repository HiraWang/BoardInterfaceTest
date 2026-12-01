// boardtest - command line front end for the STM32 board interface tests.
// All real work lives in bt_core; a GUI can reuse the same classes later.

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "core/device_node.h"
#include "core/mock_device.h"
#include "core/serial_port.h"
#include "core/test_runner.h"

using namespace bt;

namespace {

// Defaults of the control ports (PC <-> board), keep in sync with the help text.
constexpr uint32_t kDefaultControlBaud = 115200;
constexpr int kDefaultArduinoResetDelayMs = 2000;  // Uno/Nano reset when the port is opened
constexpr int kDefaultSendTimeoutMs = 1000;        // reply timeout of the "send" command

// ---------------------------------------------------------------------------
// argument parsing
// ---------------------------------------------------------------------------
struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;
    std::set<std::string> flags;
    std::string error;

    bool flag(const std::string& name) const { return flags.count(name) != 0; }
    bool has(const std::string& k) const { return options.count(k) != 0; }
    std::string get(const std::string& k, const std::string& def = {}) const {
        auto it = options.find(k);
        return it == options.end() ? def : it->second;
    }
    uint32_t getUint(const std::string& k, uint32_t def) const {
        uint32_t v = def;
        if (has(k) && !parseUint(get(k), v)) {
            std::fprintf(stderr, "warning: bad number for %s, using %u\n", k.c_str(), def);
            return def;
        }
        return v;
    }
    int getInt(const std::string& k, int def) const { return static_cast<int>(getUint(k, static_cast<uint32_t>(def))); }
};

Args parseArgs(int argc, char** argv, int first) {
    static const std::set<std::string> boolFlags = {"--mock", "--inject-fault", "--verbose", "--no-dtr"};
    Args a;
    for (int i = first; i < argc; ++i) {
        std::string t = argv[i];
        if (t.starts_with("--")) {
            if (boolFlags.count(t)) {
                a.flags.insert(t);
            } else if (i + 1 < argc) {
                a.options[t] = argv[++i];
            } else {
                a.error = "missing value for " + t;
            }
        } else {
            a.positional.push_back(t);
        }
    }
    return a;
}

// "a,b,c" -> {"a", "b", "c"}; empty items are kept, the caller decides what they mean.
std::vector<std::string> splitComma(const std::string& text) {
    std::vector<std::string> items;
    std::stringstream ss(text);
    for (std::string item; std::getline(ss, item, ',');) items.push_back(item);
    return items;
}

void usage() {
    std::puts(
        "boardtest - STM32 board interface tester\n"
        "\n"
        "  boardtest ports\n"
        "  boardtest selftest [--inject-fault] [--iterations N] [--seed N] [--verbose]\n"
        "        run the full test flow against two simulated boards (no hardware)\n"
        "  boardtest send --port COMx [--baud N] [--reset-delay MS] [--timeout MS] <command...>\n"
        "        send one raw protocol line to one board, e.g.  send --port COM5 PING\n"
        "  boardtest run   --arduino COMx --dut COMy [options]\n"
        "  boardtest shell --arduino COMx --dut COMy | --mock\n"
        "        interactive: '<arduino|dut> <command>', 'run [iface,...]', 'quit'\n"
        "\n"
        "run / shell options:\n"
        "  --baud N              baud of both control ports (default 115200)\n"
        "  --arduino-baud N / --dut-baud N   override per board\n"
        "  --reset-delay MS      wait after opening the Arduino port (default 2000, Uno/Nano auto-reset)\n"
        "  --no-dtr              do not assert DTR when opening the ports\n"
        "  --iface i2c,rs485,usb (default: all)\n"
        "  --iterations N  --seed N  --max-len N  --timeout MS\n"
        "  --verbose             print every TX/RX line\n"
        "\n"
        "test settings (all have defaults, none depends on the DUT spec):\n"
        "  --i2c-addr-arduino A  --i2c-addr-dut A  --i2c-addr-absent A   7-bit addresses (default 0x30 / 0x42 / 0x6B)\n"
        "  --i2c-sweep-addrs A,A,...      slave addresses for the address sweep (default 0x08,0x2A,0x55,0x77)\n"
        "  --i2c-speeds HZ,HZ,...         default 100000,400000\n"
        "  --i2c-lengths N,N,...          default 1,2,7,8,9,15,16,17,31,32\n"
        "  --rs485-baud N                 baud of the non-sweep RS485 cases (default 115200)\n"
        "  --rs485-bauds N,N,...          default 9600,115200\n"
        "  --rs485-formats F,F,...        default 8N1,8E1,8O1,8N2  (data bits, parity N/E/O, stop bits)\n"
        "  --rs485-lengths N,N,...        default 1,8,32,64,128,255\n"
        "  --pattern-len N                length of the fixed patterns (default 16)\n"
        "  --burst N                      back-to-back I2C writes (default 100)\n"
        "\n"
        "exit code: 0 all passed, 1 test failure, 2 usage / port error");
}

// ---------------------------------------------------------------------------
// building the two nodes
// ---------------------------------------------------------------------------
struct Rig {
    std::shared_ptr<MockDevice> mockArduino, mockDut;  // only for --mock / selftest
    std::unique_ptr<DeviceNode> arduino, dut;
};

LineChannel::Trace makeTrace(const std::string& label, bool verbose) {
    if (!verbose) return {};
    return [label](const std::string& dir, const std::string& text) {
        std::printf("    %-8s %s %s\n", label.c_str(), dir.c_str(), text.c_str());
    };
}

std::unique_ptr<DeviceNode> makeNode(const std::string& label, std::unique_ptr<ITransport> transport, bool verbose) {
    auto node = std::make_unique<DeviceNode>(label, std::make_unique<LineChannel>(std::move(transport)));
    node->setTrace(makeTrace(label, verbose));
    return node;
}

Rig makeMockRig(bool injectFault, bool verbose) {
    Rig r;
    r.mockArduino = std::make_shared<MockDevice>("mock-arduino");
    r.mockDut = std::make_shared<MockDevice>("mock-dut");
    r.mockArduino->connect(r.mockDut.get());
    r.mockDut->connect(r.mockArduino.get());
    if (injectFault) {
        r.mockArduino->setRs485Corruption(true);
        r.mockArduino->setI2cCorruption(true);
    }

    r.arduino = makeNode("arduino", std::make_unique<MockTransport>("mock:arduino", r.mockArduino), verbose);
    r.dut = makeNode("dut", std::make_unique<MockTransport>("mock:dut", r.mockDut), verbose);
    return r;
}

std::unique_ptr<DeviceNode> openSerialNode(const std::string& label, const SerialConfig& cfg, bool verbose) {
    auto port = SerialPort::open(cfg);
    if (!port.ok()) {
        std::fprintf(stderr, "error: %s\n", port.status.describe().c_str());
        return nullptr;
    }
    return makeNode(label, std::move(port.value), verbose);
}

bool makeSerialRig(const Args& a, Rig& rig) {
    if (!a.has("--arduino") || !a.has("--dut")) {
        std::fprintf(stderr, "error: --arduino and --dut are required (or use --mock)\n");
        return false;
    }
    const uint32_t baud = a.getUint("--baud", kDefaultControlBaud);
    const bool verbose = a.flag("--verbose");

    SerialConfig arduinoCfg;
    arduinoCfg.port = a.get("--arduino");
    arduinoCfg.baud = a.getUint("--arduino-baud", baud);
    arduinoCfg.resetDelayMs = a.getInt("--reset-delay", kDefaultArduinoResetDelayMs);
    arduinoCfg.dtr = !a.flag("--no-dtr");
    rig.arduino = openSerialNode("arduino", arduinoCfg, verbose);

    SerialConfig dutCfg;
    dutCfg.port = a.get("--dut");
    dutCfg.baud = a.getUint("--dut-baud", baud);
    dutCfg.resetDelayMs = 0;
    dutCfg.dtr = !a.flag("--no-dtr");
    rig.dut = openSerialNode("dut", dutCfg, verbose);

    return rig.arduino && rig.dut;
}

bool buildRig(const Args& a, Rig& rig) {
    if (a.flag("--mock")) {
        rig = makeMockRig(false, a.flag("--verbose"));
        return true;
    }
    return makeSerialRig(a, rig);
}

// ---------------------------------------------------------------------------
// test options
// ---------------------------------------------------------------------------
bool parseIfaces(const std::string& text, std::vector<Iface>& out) {
    out.clear();
    if (text.empty() || text == "all") {
        out = {Iface::I2C, Iface::RS485, Iface::USB};
        return true;
    }
    for (const std::string& name : splitComma(text)) {
        if (name == "i2c") {
            out.push_back(Iface::I2C);
        } else if (name == "rs485") {
            out.push_back(Iface::RS485);
        } else if (name == "usb") {
            out.push_back(Iface::USB);
        } else {
            std::fprintf(stderr, "error: unknown interface '%s' (i2c, rs485, usb)\n", name.c_str());
            return false;
        }
    }
    return !out.empty();
}

// "a,b,c" (decimal or 0x-hex) -> list; a bad item keeps the default list.
template <typename T>
std::vector<T> numberList(const Args& a, const std::string& key, const std::vector<T>& def) {
    if (!a.has(key)) return def;
    std::vector<T> out;
    for (const std::string& item : splitComma(a.get(key))) {
        uint32_t v;
        if (!parseUint(item, v)) {
            std::fprintf(stderr, "warning: bad item '%s' in %s, using the default list\n", item.c_str(), key.c_str());
            return def;
        }
        out.push_back(static_cast<T>(v));
    }
    return out.empty() ? def : out;
}

// "a,b,c" -> list; empty items are skipped, an empty result keeps the default list.
std::vector<std::string> textList(const Args& a, const std::string& key, const std::vector<std::string>& def) {
    if (!a.has(key)) return def;
    std::vector<std::string> out;
    for (const std::string& item : splitComma(a.get(key))) {
        if (!item.empty()) out.push_back(item);
    }
    return out.empty() ? def : out;
}

TestOptions makeOptions(const Args& a) {
    TestOptions o;
    o.iterations = a.getInt("--iterations", o.iterations);
    o.seed = a.getUint("--seed", o.seed);
    o.maxPayload = a.getUint("--max-len", static_cast<uint32_t>(o.maxPayload));
    o.timeoutMs = a.getInt("--timeout", o.timeoutMs);
    if (o.maxPayload < 1) o.maxPayload = 1;

    o.arduinoI2cAddr = static_cast<uint8_t>(a.getUint("--i2c-addr-arduino", o.arduinoI2cAddr));
    o.dutI2cAddr = static_cast<uint8_t>(a.getUint("--i2c-addr-dut", o.dutI2cAddr));
    o.absentI2cAddr = static_cast<uint8_t>(a.getUint("--i2c-addr-absent", o.absentI2cAddr));
    o.i2cSweepAddrs = numberList(a, "--i2c-sweep-addrs", o.i2cSweepAddrs);
    o.i2cSpeeds = numberList(a, "--i2c-speeds", o.i2cSpeeds);
    o.i2cLengths = numberList(a, "--i2c-lengths", o.i2cLengths);

    o.rs485Baud = a.getUint("--rs485-baud", o.rs485Baud);
    o.rs485Bauds = numberList(a, "--rs485-bauds", o.rs485Bauds);
    o.rs485Formats = textList(a, "--rs485-formats", o.rs485Formats);
    o.rs485Lengths = numberList(a, "--rs485-lengths", o.rs485Lengths);

    o.patternLen = a.getUint("--pattern-len", static_cast<uint32_t>(o.patternLen));
    o.burstCount = a.getInt("--burst", o.burstCount);
    return o;
}

// ---------------------------------------------------------------------------
// printing the report
// ---------------------------------------------------------------------------

// "18/20 ok"; empty for a skipped case.
std::string passCountText(const TestResult& r) {
    if (r.outcome == Outcome::Skip) return {};
    return std::to_string(r.iterations - r.failures) + "/" + std::to_string(r.iterations) + " ok";
}

// Column widths follow the widest entry, so the report stays aligned whatever options are used.
struct ColumnWidths {
    int iface = 0, item = 0, dir = 0, setting = 0, count = 0;
};

ColumnWidths measureColumns(const std::vector<TestResult>& results, const std::vector<std::string>& counts) {
    auto widen = [](int& width, const std::string& text) { width = std::max(width, static_cast<int>(text.size())); };
    ColumnWidths w;
    for (size_t i = 0; i < results.size(); ++i) {
        const CaseId& id = results[i].id;
        widen(w.iface, id.iface);
        widen(w.item, id.item);
        widen(w.dir, id.dir);
        widen(w.setting, id.setting);
        widen(w.count, counts[i]);
    }
    return w;
}

// One report line; a failure puts its detail on an indented second line.
void printResult(const TestResult& r, const std::string& count, const ColumnWidths& w) {
    const CaseId& id = r.id;
    std::printf("[%s] %-*s  %-*s  %-*s  %-*s  %*s", toString(r.outcome), w.iface, id.iface.c_str(), w.item,
                id.item.c_str(), w.dir, id.dir.c_str(), w.setting, id.setting.c_str(), w.count, count.c_str());
    if (r.outcome == Outcome::Fail) {
        std::printf("\n       %s", r.detail.c_str());
    } else if (!r.detail.empty()) {
        std::printf("  %s", r.detail.c_str());
    }
    std::printf("\n");
}

int runTests(Rig& rig, const TestOptions& opt, const std::vector<Iface>& ifaces) {
    std::printf("seed=%u iterations=%d max-len=%zu\n", opt.seed, opt.iterations, opt.maxPayload);
    TestRunner runner(*rig.arduino, *rig.dut, opt);
    const auto results = runner.run(ifaces);

    std::vector<std::string> counts;
    for (const auto& r : results) counts.push_back(passCountText(r));
    const ColumnWidths widths = measureColumns(results, counts);

    int pass = 0, fail = 0, skip = 0;
    for (size_t i = 0; i < results.size(); ++i) {
        printResult(results[i], counts[i], widths);
        switch (results[i].outcome) {
        case Outcome::Pass: ++pass; break;
        case Outcome::Fail: ++fail; break;
        case Outcome::Skip: ++skip; break;
        }
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", pass, fail, skip);
    return fail == 0 ? 0 : 1;
}

// "OK" or "OK <payload>", the way the board itself answers.
std::string okLine(const std::string& payload) { return payload.empty() ? "OK" : "OK " + payload; }

// ---------------------------------------------------------------------------
// commands
// ---------------------------------------------------------------------------
int cmdPorts() {
    auto ports = SerialPort::listPorts();
    if (ports.empty()) std::puts("(no COM ports found)");
    for (const auto& p : ports) std::puts(p.c_str());
    return 0;
}

int cmdSelftest(const Args& a) {
    const bool injectFault = a.flag("--inject-fault");
    Rig rig = makeMockRig(injectFault, a.flag("--verbose"));
    std::vector<Iface> ifaces;
    parseIfaces("all", ifaces);
    int rc = runTests(rig, makeOptions(a), ifaces);
    if (!injectFault) return rc;

    // With faults injected, the run is only correct if the runner reported failures.
    const bool detected = rc != 0;
    std::puts(detected ? "(fault injection: failures above are expected, the runner caught them)"
                       : "BUG: injected fault was not detected");
    return detected ? 0 : 1;
}

int cmdSend(const Args& a) {
    if (!a.has("--port") || a.positional.empty()) {
        std::fprintf(stderr, "usage: boardtest send --port COMx <command...>\n");
        return 2;
    }
    SerialConfig cfg;
    cfg.port = a.get("--port");
    cfg.baud = a.getUint("--baud", kDefaultControlBaud);
    cfg.resetDelayMs = a.getInt("--reset-delay", 0);
    cfg.dtr = !a.flag("--no-dtr");
    auto node = openSerialNode("board", cfg, false);
    if (!node) return 2;

    std::string cmd;
    for (const auto& word : a.positional) cmd += (cmd.empty() ? "" : " ") + word;
    node->setCommandTimeoutMs(a.getInt("--timeout", kDefaultSendTimeoutMs));
    auto reply = node->raw(cmd);
    if (!reply.ok()) {
        std::fprintf(stderr, "%s\n", reply.status.describe().c_str());
        return 1;
    }
    std::puts(okLine(reply.value).c_str());
    return 0;
}

int cmdRun(const Args& a) {
    std::vector<Iface> ifaces;
    if (!parseIfaces(a.get("--iface"), ifaces)) return 2;
    Rig rig;
    if (!buildRig(a, rig)) return 2;
    return runTests(rig, makeOptions(a), ifaces);
}

// Prints the prompt and reads one line; false at end of input.
bool readShellLine(std::string& line) {
    std::printf("> ");
    std::fflush(stdout);
    return static_cast<bool>(std::getline(std::cin, line));
}

int cmdShell(const Args& a) {
    Rig rig;
    if (!buildRig(a, rig)) return 2;
    std::puts("commands: arduino <cmd> | dut <cmd> | run [i2c,rs485,usb] | quit");

    std::string line;
    while (readShellLine(line)) {
        // "<head> <rest>"
        std::istringstream in(line);
        std::string head;
        in >> head;
        std::string rest;
        std::getline(in, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);

        if (head.empty()) continue;
        if (head == "quit" || head == "exit") break;
        if (head == "run") {
            std::vector<Iface> ifaces;
            if (parseIfaces(rest, ifaces)) runTests(rig, makeOptions(a), ifaces);
        } else if (head == "arduino" || head == "dut") {
            DeviceNode& node = head == "arduino" ? *rig.arduino : *rig.dut;
            auto reply = node.raw(rest);
            const std::string text = reply.ok() ? okLine(reply.value) : "ERR " + reply.status.describe();
            std::puts(text.c_str());
        } else {
            std::puts("unknown command");
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        usage();
        return 2;
    }
    const std::string cmd = argv[1];
    Args a = parseArgs(argc, argv, 2);
    if (!a.error.empty()) {
        std::fprintf(stderr, "error: %s\n", a.error.c_str());
        return 2;
    }

    if (cmd == "ports") return cmdPorts();
    if (cmd == "selftest") return cmdSelftest(a);
    if (cmd == "send") return cmdSend(a);
    if (cmd == "run") return cmdRun(a);
    if (cmd == "shell") return cmdShell(a);
    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        usage();
        return 0;
    }
    std::fprintf(stderr, "unknown command '%s'\n\n", cmd.c_str());
    usage();
    return 2;
}
