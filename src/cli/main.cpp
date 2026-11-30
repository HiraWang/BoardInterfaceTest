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

// ---------------------------------------------------------------------------
// argument parsing
// ---------------------------------------------------------------------------
struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;
    std::set<std::string> flags;
    std::string error;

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
};

Args parseArgs(int argc, char** argv, int first) {
    static const std::set<std::string> boolFlags = {"--mock", "--inject-fault", "--verbose", "--no-dtr"};
    Args a;
    for (int i = first; i < argc; ++i) {
        std::string t = argv[i];
        if (t.rfind("--", 0) == 0) {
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
    return [label](const std::string& dir, const std::string& text) { std::printf("    %-8s %s %s\n", label.c_str(), dir.c_str(), text.c_str()); };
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

    r.arduino = std::make_unique<DeviceNode>("arduino", std::make_unique<LineChannel>(std::make_unique<MockTransport>("mock:arduino", r.mockArduino)));
    r.dut = std::make_unique<DeviceNode>("dut", std::make_unique<LineChannel>(std::make_unique<MockTransport>("mock:dut", r.mockDut)));
    r.arduino->setTrace(makeTrace("arduino", verbose));
    r.dut->setTrace(makeTrace("dut", verbose));
    return r;
}

std::unique_ptr<DeviceNode> openSerialNode(const std::string& label, const std::string& port, uint32_t baud, int resetDelayMs, bool dtr, bool verbose) {
    SerialConfig cfg;
    cfg.port = port;
    cfg.baud = baud;
    cfg.resetDelayMs = resetDelayMs;
    cfg.dtr = dtr;
    auto p = SerialPort::open(cfg);
    if (!p.ok()) {
        std::fprintf(stderr, "error: %s\n", p.status.describe().c_str());
        return nullptr;
    }
    auto node = std::make_unique<DeviceNode>(label, std::make_unique<LineChannel>(std::move(p.value)));
    node->setTrace(makeTrace(label, verbose));
    return node;
}

bool makeSerialRig(const Args& a, Rig& rig) {
    if (!a.has("--arduino") || !a.has("--dut")) {
        std::fprintf(stderr, "error: --arduino and --dut are required (or use --mock)\n");
        return false;
    }
    const uint32_t baud = a.getUint("--baud", 115200);
    const bool verbose = a.flags.count("--verbose") != 0;
    const bool dtr = a.flags.count("--no-dtr") == 0;
    rig.arduino = openSerialNode("arduino", a.get("--arduino"), a.getUint("--arduino-baud", baud), static_cast<int>(a.getUint("--reset-delay", 2000)), dtr, verbose);
    rig.dut = openSerialNode("dut", a.get("--dut"), a.getUint("--dut-baud", baud), 0, dtr, verbose);
    return rig.arduino && rig.dut;
}

// ---------------------------------------------------------------------------
// running tests / printing the report
// ---------------------------------------------------------------------------
bool parseIfaces(const std::string& text, std::vector<Iface>& out) {
    out.clear();
    if (text.empty() || text == "all") {
        out = {Iface::I2C, Iface::RS485, Iface::USB};
        return true;
    }
    std::stringstream ss(text);
    for (std::string w; std::getline(ss, w, ',');) {
        if (w == "i2c") out.push_back(Iface::I2C);
        else if (w == "rs485") out.push_back(Iface::RS485);
        else if (w == "usb") out.push_back(Iface::USB);
        else {
            std::fprintf(stderr, "error: unknown interface '%s' (i2c, rs485, usb)\n", w.c_str());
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
    std::stringstream ss(a.get(key));
    for (std::string w; std::getline(ss, w, ',');) {
        uint32_t v;
        if (!parseUint(w, v)) {
            std::fprintf(stderr, "warning: bad item '%s' in %s, using the default list\n", w.c_str(), key.c_str());
            return def;
        }
        out.push_back(static_cast<T>(v));
    }
    return out.empty() ? def : out;
}

std::vector<std::string> textList(const Args& a, const std::string& key, const std::vector<std::string>& def) {
    if (!a.has(key)) return def;
    std::vector<std::string> out;
    std::stringstream ss(a.get(key));
    for (std::string w; std::getline(ss, w, ',');) {
        if (!w.empty()) out.push_back(w);
    }
    return out.empty() ? def : out;
}

TestOptions makeOptions(const Args& a) {
    TestOptions o;
    o.iterations = static_cast<int>(a.getUint("--iterations", static_cast<uint32_t>(o.iterations)));
    o.seed = a.getUint("--seed", o.seed);
    o.maxPayload = a.getUint("--max-len", static_cast<uint32_t>(o.maxPayload));
    o.timeoutMs = static_cast<int>(a.getUint("--timeout", static_cast<uint32_t>(o.timeoutMs)));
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
    o.burstCount = static_cast<int>(a.getUint("--burst", static_cast<uint32_t>(o.burstCount)));
    return o;
}

int runTests(Rig& rig, const TestOptions& opt, const std::vector<Iface>& ifaces) {
    std::printf("seed=%u iterations=%d max-len=%zu\n", opt.seed, opt.iterations, opt.maxPayload);
    TestRunner runner(*rig.arduino, *rig.dut, opt);
    auto results = runner.run(ifaces);

    // Column widths follow the widest entry, so the report stays aligned whatever options are used.
    size_t wIface = 0, wItem = 0, wDir = 0, wSetting = 0, wCount = 0;
    std::vector<std::string> counts;
    for (const auto& r : results) {
        counts.push_back(r.outcome == Outcome::Skip ? std::string()
                                                    : std::to_string(r.iterations - r.failures) + "/" + std::to_string(r.iterations) + " ok");
        wIface = std::max(wIface, r.id.iface.size());
        wItem = std::max(wItem, r.id.item.size());
        wDir = std::max(wDir, r.id.dir.size());
        wSetting = std::max(wSetting, r.id.setting.size());
        wCount = std::max(wCount, counts.back().size());
    }

    int pass = 0, fail = 0, skip = 0;
    for (size_t i = 0; i < results.size(); ++i) {
        const auto& r = results[i];
        std::printf("[%s] %-*s  %-*s  %-*s  %-*s  %*s", toString(r.outcome), static_cast<int>(wIface), r.id.iface.c_str(),
                    static_cast<int>(wItem), r.id.item.c_str(), static_cast<int>(wDir), r.id.dir.c_str(), static_cast<int>(wSetting),
                    r.id.setting.c_str(), static_cast<int>(wCount), counts[i].c_str());
        if (r.outcome != Outcome::Fail && !r.detail.empty()) std::printf("  %s", r.detail.c_str());
        if (r.outcome == Outcome::Fail) std::printf("\n       %s", r.detail.c_str());
        std::printf("\n");
        (r.outcome == Outcome::Pass ? pass : r.outcome == Outcome::Fail ? fail : skip)++;
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", pass, fail, skip);
    return fail == 0 ? 0 : 1;
}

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
    Rig rig = makeMockRig(a.flags.count("--inject-fault") != 0, a.flags.count("--verbose") != 0);
    std::vector<Iface> ifaces;
    parseIfaces("all", ifaces);
    int rc = runTests(rig, makeOptions(a), ifaces);
    if (a.flags.count("--inject-fault")) {
        std::puts(rc != 0 ? "(fault injection: failures above are expected, the runner caught them)"
                          : "BUG: injected fault was not detected");
        return rc != 0 ? 0 : 1;
    }
    return rc;
}

int cmdSend(const Args& a) {
    if (!a.has("--port") || a.positional.empty()) {
        std::fprintf(stderr, "usage: boardtest send --port COMx <command...>\n");
        return 2;
    }
    auto node = openSerialNode("board", a.get("--port"), a.getUint("--baud", 115200), static_cast<int>(a.getUint("--reset-delay", 0)),
                               a.flags.count("--no-dtr") == 0, false);
    if (!node) return 2;
    std::string cmd;
    for (const auto& w : a.positional) cmd += (cmd.empty() ? "" : " ") + w;
    node->setCommandTimeoutMs(static_cast<int>(a.getUint("--timeout", 1000)));
    auto r = node->raw(cmd);
    if (!r.ok()) {
        std::fprintf(stderr, "%s\n", r.status.describe().c_str());
        return 1;
    }
    std::puts(r.value.empty() ? "OK" : ("OK " + r.value).c_str());
    return 0;
}

bool buildRig(const Args& a, Rig& rig) {
    if (a.flags.count("--mock")) {
        rig = makeMockRig(false, a.flags.count("--verbose") != 0);
        return true;
    }
    return makeSerialRig(a, rig);
}

int cmdRun(const Args& a) {
    std::vector<Iface> ifaces;
    if (!parseIfaces(a.get("--iface"), ifaces)) return 2;
    Rig rig;
    if (!buildRig(a, rig)) return 2;
    return runTests(rig, makeOptions(a), ifaces);
}

int cmdShell(const Args& a) {
    Rig rig;
    if (!buildRig(a, rig)) return 2;
    std::puts("commands: arduino <cmd> | dut <cmd> | run [i2c,rs485,usb] | quit");

    std::string line;
    while (std::printf("> "), std::fflush(stdout), std::getline(std::cin, line)) {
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
            DeviceNode& n = head == "arduino" ? *rig.arduino : *rig.dut;
            auto r = n.raw(rest);
            std::puts(r.ok() ? (r.value.empty() ? "OK" : ("OK " + r.value).c_str()) : ("ERR " + r.status.describe()).c_str());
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
