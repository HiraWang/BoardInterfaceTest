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

    bool Flag(const std::string& name) const { return flags.count(name) != 0; }
    bool Has(const std::string& k) const { return options.count(k) != 0; }
    std::string Get(const std::string& k, const std::string& def = {}) const {
        if (!Has(k)) return def;
        return options.at(k);
    }
    uint32_t GetUint(const std::string& k, uint32_t def) const {
        uint32_t v = def;
        if (Has(k) && !ParseUint(Get(k), v)) {
            std::fprintf(stderr, "warning: bad number for %s, using %u\n", k.c_str(), def);
            return def;
        }
        return v;
    }
    int GetInt(const std::string& k, int def) const { return static_cast<int>(GetUint(k, static_cast<uint32_t>(def))); }
};

Args ParseArgs(int argc, char** argv, int first) {
    static const std::set<std::string> boolFlags = {"--mock", "--inject-fault", "--verbose", "--no-dtr"};
    Args a;
    for (int i = first; i < argc; ++i) {
        std::string t = argv[i];
        if (t.starts_with("--")) {
            if (boolFlags.count(t) != 0) {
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
std::vector<std::string> SplitComma(const std::string& text) {
    std::vector<std::string> items;
    std::stringstream ss(text);
    for (std::string item; std::getline(ss, item, ',');) items.push_back(item);
    return items;
}

void Usage() {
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

LineChannel::Trace MakeTrace(const std::string& label, bool verbose) {
    if (!verbose) return {};
    return [label](const std::string& dir, const std::string& text) {
        std::printf("    %-8s %s %s\n", label.c_str(), dir.c_str(), text.c_str());
    };
}

std::unique_ptr<DeviceNode> MakeNode(const std::string& label, std::unique_ptr<ITransport> transport, bool verbose) {
    std::unique_ptr<DeviceNode> node =
        std::make_unique<DeviceNode>(label, std::make_unique<LineChannel>(std::move(transport)));
    node->SetTrace(MakeTrace(label, verbose));
    return node;
}

Rig MakeMockRig(bool injectFault, bool verbose) {
    Rig r;
    r.mockArduino = std::make_shared<MockDevice>("mock-arduino");
    r.mockDut = std::make_shared<MockDevice>("mock-dut");
    r.mockArduino->Connect(r.mockDut.get());
    r.mockDut->Connect(r.mockArduino.get());
    if (injectFault) {
        r.mockArduino->SetRs485Corruption(true);
        r.mockArduino->SetI2cCorruption(true);
    }

    r.arduino = MakeNode("arduino", std::make_unique<MockTransport>("mock:arduino", r.mockArduino), verbose);
    r.dut = MakeNode("dut", std::make_unique<MockTransport>("mock:dut", r.mockDut), verbose);
    return r;
}

std::unique_ptr<DeviceNode> OpenSerialNode(const std::string& label, const SerialConfig& cfg, bool verbose) {
    Result<std::unique_ptr<SerialPort>> port = SerialPort::Open(cfg);
    if (!port.Ok()) {
        std::fprintf(stderr, "error: %s\n", port.status.Describe().c_str());
        return nullptr;
    }
    return MakeNode(label, std::move(port.value), verbose);
}

bool MakeSerialRig(const Args& a, Rig& rig) {
    if (!a.Has("--arduino") || !a.Has("--dut")) {
        std::fprintf(stderr, "error: --arduino and --dut are required (or use --mock)\n");
        return false;
    }
    const uint32_t baud = a.GetUint("--baud", kDefaultControlBaud);
    const bool verbose = a.Flag("--verbose");

    SerialConfig arduinoCfg;
    arduinoCfg.port = a.Get("--arduino");
    arduinoCfg.baud = a.GetUint("--arduino-baud", baud);
    arduinoCfg.resetDelayMs = a.GetInt("--reset-delay", kDefaultArduinoResetDelayMs);
    arduinoCfg.dtr = !a.Flag("--no-dtr");
    rig.arduino = OpenSerialNode("arduino", arduinoCfg, verbose);

    SerialConfig dutCfg;
    dutCfg.port = a.Get("--dut");
    dutCfg.baud = a.GetUint("--dut-baud", baud);
    dutCfg.resetDelayMs = 0;
    dutCfg.dtr = !a.Flag("--no-dtr");
    rig.dut = OpenSerialNode("dut", dutCfg, verbose);

    return rig.arduino != nullptr && rig.dut != nullptr;
}

bool BuildRig(const Args& a, Rig& rig) {
    if (a.Flag("--mock")) {
        rig = MakeMockRig(false, a.Flag("--verbose"));
        return true;
    }
    return MakeSerialRig(a, rig);
}

// ---------------------------------------------------------------------------
// test options
// ---------------------------------------------------------------------------
bool ParseIfaces(const std::string& text, std::vector<Iface>& out) {
    out.clear();
    if (text.empty() || text == "all") {
        out = {Iface::I2C, Iface::RS485, Iface::USB};
        return true;
    }
    for (const std::string& name : SplitComma(text)) {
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
std::vector<T> NumberList(const Args& a, const std::string& key, const std::vector<T>& def) {
    if (!a.Has(key)) return def;
    std::vector<T> out;
    for (const std::string& item : SplitComma(a.Get(key))) {
        uint32_t v;
        if (!ParseUint(item, v)) {
            std::fprintf(stderr, "warning: bad item '%s' in %s, using the default list\n", item.c_str(), key.c_str());
            return def;
        }
        out.push_back(static_cast<T>(v));
    }
    return out.empty() ? def : out;
}

// "a,b,c" -> list; empty items are skipped, an empty result keeps the default list.
std::vector<std::string> TextList(const Args& a, const std::string& key, const std::vector<std::string>& def) {
    if (!a.Has(key)) return def;
    std::vector<std::string> out;
    for (const std::string& item : SplitComma(a.Get(key))) {
        if (!item.empty()) out.push_back(item);
    }
    return out.empty() ? def : out;
}

TestOptions MakeOptions(const Args& a) {
    TestOptions o;
    o.iterations = a.GetInt("--iterations", o.iterations);
    o.seed = a.GetUint("--seed", o.seed);
    o.maxPayload = a.GetUint("--max-len", static_cast<uint32_t>(o.maxPayload));
    o.timeoutMs = a.GetInt("--timeout", o.timeoutMs);
    if (o.maxPayload < 1) o.maxPayload = 1;

    o.arduinoI2cAddr = static_cast<uint8_t>(a.GetUint("--i2c-addr-arduino", o.arduinoI2cAddr));
    o.dutI2cAddr = static_cast<uint8_t>(a.GetUint("--i2c-addr-dut", o.dutI2cAddr));
    o.absentI2cAddr = static_cast<uint8_t>(a.GetUint("--i2c-addr-absent", o.absentI2cAddr));
    o.i2cSweepAddrs = NumberList(a, "--i2c-sweep-addrs", o.i2cSweepAddrs);
    o.i2cSpeeds = NumberList(a, "--i2c-speeds", o.i2cSpeeds);
    o.i2cLengths = NumberList(a, "--i2c-lengths", o.i2cLengths);

    o.rs485Baud = a.GetUint("--rs485-baud", o.rs485Baud);
    o.rs485Bauds = NumberList(a, "--rs485-bauds", o.rs485Bauds);
    o.rs485Formats = TextList(a, "--rs485-formats", o.rs485Formats);
    o.rs485Lengths = NumberList(a, "--rs485-lengths", o.rs485Lengths);

    o.patternLen = a.GetUint("--pattern-len", static_cast<uint32_t>(o.patternLen));
    o.burstCount = a.GetInt("--burst", o.burstCount);
    return o;
}

// ---------------------------------------------------------------------------
// printing the report
// ---------------------------------------------------------------------------

// "18/20 ok"; empty for a skipped case.
std::string PassCountText(const TestResult& r) {
    if (r.outcome == Outcome::Skip) return {};
    return std::to_string(r.iterations - r.failures) + "/" + std::to_string(r.iterations) + " ok";
}

// Column widths follow the widest entry, so the report stays aligned whatever options are used.
struct ColumnWidths {
    int iface = 0, item = 0, dir = 0, setting = 0, count = 0;
};

// Grows `width` so that `text` fits.
void WidenToFit(int& width, const std::string& text) { width = std::max(width, static_cast<int>(text.size())); }

ColumnWidths MeasureColumns(const std::vector<TestResult>& results, const std::vector<std::string>& counts) {
    ColumnWidths w;
    for (size_t i = 0; i < results.size(); ++i) {
        const CaseId& id = results[i].id;
        WidenToFit(w.iface, id.iface);
        WidenToFit(w.item, id.item);
        WidenToFit(w.dir, id.dir);
        WidenToFit(w.setting, id.setting);
        WidenToFit(w.count, counts[i]);
    }
    return w;
}

// One report line; a failure puts its detail on an indented second line.
void PrintResult(const TestResult& r, const std::string& count, const ColumnWidths& w) {
    const CaseId& id = r.id;
    std::printf("[%s] %-*s  %-*s  %-*s  %-*s  %*s", ToString(r.outcome), w.iface, id.iface.c_str(), w.item,
                id.item.c_str(), w.dir, id.dir.c_str(), w.setting, id.setting.c_str(), w.count, count.c_str());
    if (r.outcome == Outcome::Fail) {
        std::printf("\n       %s", r.detail.c_str());
    } else if (!r.detail.empty()) {
        std::printf("  %s", r.detail.c_str());
    }
    std::printf("\n");
}

int RunTests(Rig& rig, const TestOptions& opt, const std::vector<Iface>& ifaces) {
    std::printf("seed=%u iterations=%d max-len=%zu\n", opt.seed, opt.iterations, opt.maxPayload);
    TestRunner runner(*rig.arduino, *rig.dut, opt);
    const std::vector<TestResult> results = runner.Run(ifaces);

    std::vector<std::string> counts;
    for (const TestResult& r : results) counts.push_back(PassCountText(r));
    const ColumnWidths widths = MeasureColumns(results, counts);

    int pass = 0, fail = 0, skip = 0;
    for (size_t i = 0; i < results.size(); ++i) {
        PrintResult(results[i], counts[i], widths);
        switch (results[i].outcome) {
            case Outcome::Pass:
                ++pass;
                break;
            case Outcome::Fail:
                ++fail;
                break;
            case Outcome::Skip:
                ++skip;
                break;
        }
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", pass, fail, skip);
    return fail == 0 ? 0 : 1;
}

// "OK" or "OK <payload>", the way the board itself answers.
std::string OkLine(const std::string& payload) { return payload.empty() ? "OK" : "OK " + payload; }

// ---------------------------------------------------------------------------
// commands
// ---------------------------------------------------------------------------
int CmdPorts() {
    const std::vector<std::string> ports = SerialPort::ListPorts();
    if (ports.empty()) std::puts("(no COM ports found)");
    for (const std::string& p : ports) std::puts(p.c_str());
    return 0;
}

int CmdSelftest(const Args& a) {
    const bool injectFault = a.Flag("--inject-fault");
    Rig rig = MakeMockRig(injectFault, a.Flag("--verbose"));
    std::vector<Iface> ifaces;
    ParseIfaces("all", ifaces);
    int rc = RunTests(rig, MakeOptions(a), ifaces);
    if (!injectFault) return rc;

    // With faults injected, the run is only correct if the runner reported failures.
    const bool detected = rc != 0;
    std::puts(detected ? "(fault injection: failures above are expected, the runner caught them)"
                       : "BUG: injected fault was not detected");
    return detected ? 0 : 1;
}

int CmdSend(const Args& a) {
    if (!a.Has("--port") || a.positional.empty()) {
        std::fprintf(stderr, "usage: boardtest send --port COMx <command...>\n");
        return 2;
    }
    SerialConfig cfg;
    cfg.port = a.Get("--port");
    cfg.baud = a.GetUint("--baud", kDefaultControlBaud);
    cfg.resetDelayMs = a.GetInt("--reset-delay", 0);
    cfg.dtr = !a.Flag("--no-dtr");
    std::unique_ptr<DeviceNode> node = OpenSerialNode("board", cfg, false);
    if (!node) return 2;

    // The positional words joined with single spaces.
    std::string cmd;
    for (const std::string& word : a.positional) {
        if (!cmd.empty()) cmd += ' ';
        cmd += word;
    }
    node->SetCommandTimeoutMs(a.GetInt("--timeout", kDefaultSendTimeoutMs));
    Result<std::string> reply = node->Raw(cmd);
    if (!reply.Ok()) {
        std::fprintf(stderr, "%s\n", reply.status.Describe().c_str());
        return 1;
    }
    std::puts(OkLine(reply.value).c_str());
    return 0;
}

int CmdRun(const Args& a) {
    std::vector<Iface> ifaces;
    if (!ParseIfaces(a.Get("--iface"), ifaces)) return 2;
    Rig rig;
    if (!BuildRig(a, rig)) return 2;
    return RunTests(rig, MakeOptions(a), ifaces);
}

// Prints the prompt and reads one line; false at end of input.
bool ReadShellLine(std::string& line) {
    std::printf("> ");
    std::fflush(stdout);
    return static_cast<bool>(std::getline(std::cin, line));
}

int CmdShell(const Args& a) {
    Rig rig;
    if (!BuildRig(a, rig)) return 2;
    std::puts("commands: arduino <cmd> | dut <cmd> | run [i2c,rs485,usb] | quit");

    std::string line;
    while (ReadShellLine(line)) {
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
            if (ParseIfaces(rest, ifaces)) RunTests(rig, MakeOptions(a), ifaces);
        } else if (head == "arduino" || head == "dut") {
            DeviceNode& node = head == "arduino" ? *rig.arduino : *rig.dut;
            Result<std::string> reply = node.Raw(rest);
            const std::string text = reply.Ok() ? OkLine(reply.value) : "ERR " + reply.status.Describe();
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
        Usage();
        return 2;
    }
    const std::string cmd = argv[1];
    Args a = ParseArgs(argc, argv, 2);
    if (!a.error.empty()) {
        std::fprintf(stderr, "error: %s\n", a.error.c_str());
        return 2;
    }

    if (cmd == "ports") return CmdPorts();
    if (cmd == "selftest") return CmdSelftest(a);
    if (cmd == "send") return CmdSend(a);
    if (cmd == "run") return CmdRun(a);
    if (cmd == "shell") return CmdShell(a);
    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        Usage();
        return 0;
    }
    std::fprintf(stderr, "unknown command '%s'\n\n", cmd.c_str());
    Usage();
    return 2;
}
