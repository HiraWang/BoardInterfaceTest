// boardtest - command line front end of the QC test for MB_MCU_V2.2 and its daughter boards.
// All real work lives in bt_core; the Qt GUI will reuse the same classes later.

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "core/connection.h"
#include "core/hex.h"
#include "core/main_board.h"
#include "core/protocol.h"
#include "core/qc_runner.h"
#include "core/report.h"
#include "core/run_log.h"
#include "core/serial_port.h"
#include "core/test_config.h"

using namespace bt;

namespace {

// Defaults, keep in sync with the help text and README.md (kDefaultTimeoutMs is in core/connection.h).
// The default config and the reports are beside boardtest.exe, wherever the command is run from.
const char* const kDefaultConfigPath = "config/test_config_3boards.json";  // relative to the executable
const char* const kReportDir = "report";  // relative to the executable, see ReportBasePath()

// Folder holding the running executable; falls back to the folder of argv[0].
std::filesystem::path ExecutableDir(const char* argv0) {
#ifdef _WIN32
    std::wstring buffer(MAX_PATH, L'\0');
    while (true) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) break;
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);  // path was truncated
    }
#else
    std::error_code linkError;
    const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", linkError);
    if (linkError.value() == 0) return self.parent_path();
#endif
    std::error_code ec;
    const std::filesystem::path fromArgv = std::filesystem::absolute(argv0, ec);
    if (ec.value() != 0) return std::filesystem::current_path();
    return fromArgv.parent_path();
}

// `relative` under the executable's folder, with native separators.
std::string BesideExecutable(const std::filesystem::path& exeDir, const std::string& relative) {
    std::filesystem::path full = exeDir / relative;
    full.make_preferred();
    return full.string();
}

// ---------------------------------------------------------------------------
// argument parsing
// ---------------------------------------------------------------------------
struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::string> options;
    std::set<std::string> flags;
    std::string error;
    std::filesystem::path exeDir;  // folder of boardtest.exe

    bool Flag(const std::string& name) const { return flags.count(name) != 0; }
    bool Has(const std::string& k) const { return options.count(k) != 0; }
    std::string Get(const std::string& k, const std::string& def = {}) const {
        if (!Has(k)) return def;
        return options.at(k);
    }
    // False (with a message) when the option is present but not a number in [0, max].
    bool GetUint(const std::string& k, uint32_t max, uint32_t& value) const {
        if (!Has(k)) return true;
        uint32_t parsed = 0;
        if (!ParseUint(Get(k), parsed) || parsed > max) {
            std::fprintf(stderr, "error: bad value for %s: %s\n", k.c_str(), Get(k).c_str());
            return false;
        }
        value = parsed;
        return true;
    }
};

Args ParseArgs(int argc, char** argv, int first) {
    static const std::set<std::string> boolFlags = {"--mock", "--inject-fault", "--verbose", "--dtr", "--rts"};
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

void Usage() {
    std::puts(
        "boardtest - QC test of MB_MCU_V2.2 and its daughter boards (IQC protocol, FUNC 0x44)\n"
        "\n"
        "  boardtest ports\n"
        "        list the COM ports\n"
        "  boardtest run [options]\n"
        "        check that every IC answers, then run its components; manual items ask the operator (y/n)\n"
        "  boardtest selftest [--config FILE] [--inject-fault] [--verbose]\n"
        "        run the config against a simulated main board (no hardware), manual items answer YES\n"
        "  boardtest send [options] <SCMD> [PAYLOAD]\n"
        "        send one request and print the reply, e.g.  send 0x10   send 0x26 0570\n"
        "        (PAYLOAD is hex without spaces)\n"
        "\n"
        "options of run / send (the connection defaults come from uart_master in the config):\n"
        "  --config FILE      test config (default config/test_config_3boards.json beside boardtest.exe)\n"
        "  --port COMx        override uart_master.port\n"
        "  --baud N           override uart_master.baudrate\n"
        "  --mod-id N  --mcu-id N   override uart_master.mod_id / mcu_id (slave address)\n"
        "  --timeout MS       wait for each reply frame (default 2000)\n"
        "  --dtr  --rts       assert DTR / RTS after opening the port (default: both deasserted)\n"
        "  --mock             use the simulated main board instead of a COM port\n"
        "  --verbose          print every TX / RX frame\n"
        "\n"
        "run / selftest save report_<YYYYMMDD>_<HHMMSS>.csv, .xlsx and .log in a folder of the same name\n"
        "under report/ beside boardtest.exe (.log: every frame and result, for debugging)\n"
        "\n"
        "exit code: 0 all passed, 1 test failure, 2 usage / config / port error, 3 nothing failed but items were "
        "skipped");
}

// ---------------------------------------------------------------------------
// connection
// ---------------------------------------------------------------------------
// uart_master of the config, then the command line overrides.
bool ResolveConnection(const Args& a, const TestConfig& config, Connection& out) {
    out = DefaultConnection(config);
    out.serial.port = a.Get("--port", out.serial.port);
    out.serial.dtr = a.Flag("--dtr");
    out.serial.rts = a.Flag("--rts");
    uint32_t modId = out.modId;
    uint32_t mcuId = out.mcuId;
    uint32_t timeout = kDefaultTimeoutMs;
    const bool ok = a.GetUint("--baud", 0x7FFFFFFF, out.serial.baud) && a.GetUint("--mod-id", 255, modId) &&
                    a.GetUint("--mcu-id", 255, mcuId) && a.GetUint("--timeout", 600000, timeout);
    out.modId = static_cast<uint8_t>(modId);
    out.mcuId = static_cast<uint8_t>(mcuId);
    out.timeoutMs = static_cast<int>(timeout);
    return ok;
}

void PrintFrame(const std::string& dir, const Bytes& frame) {
    std::printf("    %s %s\n", dir.c_str(), ToHex(frame).c_str());
}

std::unique_ptr<MainBoard> OpenBoard(const Connection& conn, bool useMock, const TestConfig& config, bool injectFault) {
    std::unique_ptr<MainBoard> board;
    if (useMock) {
        board = OpenMockMainBoard(conn, config, injectFault);
    } else {
        Result<std::unique_ptr<MainBoard>> opened = OpenMainBoard(conn);
        if (!opened.Ok()) {
            std::fprintf(stderr, "error: %s\n", opened.status.Describe().c_str());
            return nullptr;
        }
        board = std::move(opened.value);
    }
    return board;
}

// An explicit --config is relative to the current directory, as usual on the command line.
std::string ConfigPath(const Args& a) { return a.Get("--config", BesideExecutable(a.exeDir, kDefaultConfigPath)); }

// Paths are in the system code page, the log is UTF-8.
std::string PathToUtf8(const std::string& path) {
#ifdef _WIN32
    const int wideSize = MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0);
    if (wideSize <= 0) return path;
    std::wstring wide(static_cast<size_t>(wideSize), L'\0');
    MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wide.data(), wideSize);
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) return path;
    std::string utf8(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, utf8.data(), size, nullptr, nullptr);
    utf8.pop_back();  // the terminating zero
    return utf8;
#else
    return path;
#endif
}

bool LoadConfig(const Args& a, TestConfig& out) {
    Result<TestConfig> config = LoadTestConfig(ConfigPath(a));
    if (!config.Ok()) {
        std::fprintf(stderr, "error: %s\n", config.status.Describe().c_str());
        return false;
    }
    out = config.value;
    return true;
}

// ---------------------------------------------------------------------------
// operator prompts
// ---------------------------------------------------------------------------

// Asks until the answer is y or n; end of input counts as "no".
bool AskOperator(const ItemId& id, const std::string& question) {
    while (true) {
        std::printf("  ? [%s] %s  (y/n): ", id.component.c_str(), question.c_str());
        std::fflush(stdout);
        std::string answer;
        if (!std::getline(std::cin, answer)) {
            std::printf("\n");
            return false;
        }
        if (answer == "y" || answer == "Y" || answer == "yes") return true;
        if (answer == "n" || answer == "N" || answer == "no") return false;
    }
}

// Selftest operator: answers YES, except NO to the first question when faults are injected.
QcRunner::Prompt MakeAutoOperator(bool injectFault) {
    std::shared_ptr<int> asked = std::make_shared<int>(0);
    return [asked, injectFault](const ItemId& id, const std::string& question) {
        const bool answer = !(injectFault && *asked == 0);
        ++*asked;
        std::printf("  ? [%s] %s  (y/n): %s (auto)\n", id.component.c_str(), question.c_str(), answer ? "y" : "n");
        return answer;
    };
}

// ---------------------------------------------------------------------------
// report
// ---------------------------------------------------------------------------

// Column widths follow the widest entry, so the report stays aligned whatever the config holds.
struct ColumnWidths {
    int board = 0, device = 0, component = 0;
};

void WidenToFit(int& width, const std::string& text) { width = std::max(width, static_cast<int>(text.size())); }

ColumnWidths MeasureColumns(const std::vector<TestItem>& items) {
    ColumnWidths w;
    for (const TestItem& item : items) {
        WidenToFit(w.board, item.id.board);
        WidenToFit(w.device, item.id.device);
        WidenToFit(w.component, item.id.component);
    }
    return w;
}

// One report line; failure and skip reasons go on an indented second line.
void PrintResult(const ItemResult& r, const ColumnWidths& w) {
    std::printf("[%s] %-*s  %-*s  ", ToString(r.outcome), w.board, r.id.board.c_str(), w.device, r.id.device.c_str());
    if (r.measured.empty()) {
        std::printf("%s\n", r.id.component.c_str());
    } else {
        std::printf("%-*s  %s\n", w.component, r.id.component.c_str(), r.measured.c_str());
    }
    if (!r.detail.empty()) std::printf("       -> %s\n", r.detail.c_str());
}

// A report that cannot be written is only a warning: the verdict printed before still holds.
void PrintReportSaved(const std::string& path, const Status& saved) {
    if (saved.Ok()) {
        std::printf("report: %s\n", path.c_str());
    } else {
        std::fprintf(stderr, "warning: report not saved: %s\n", saved.Describe().c_str());
    }
}

const char* ResultText(Verdict verdict) {
    switch (verdict) {
        case Verdict::Pass:
            return "PASS";
        case Verdict::Fail:
            return "FAIL";
        case Verdict::Incomplete:
            return "INCOMPLETE (some items were not tested)";
    }
    return "?";
}

// 2 is used for usage, config and port errors.
int ExitCode(Verdict verdict) {
    switch (verdict) {
        case Verdict::Pass:
            return 0;
        case Verdict::Fail:
            return 1;
        case Verdict::Incomplete:
            return 3;
    }
    return 1;
}

// "COM22 @ 921600"
std::string LinkText(const Connection& conn, bool useMock) {
    if (useMock) return "simulated main board";
    return conn.serial.port + " @ " + std::to_string(conn.serial.baud);
}

int RunQc(MainBoard& board, const TestConfig& config, const QcRunner::Prompt& prompt, const Connection& conn,
          bool useMock, const Args& a) {
    std::printf("profile %s (schema %s), %s, slave address %s\n\n", config.profileName.c_str(),
                config.schemaVersion.c_str(), LinkText(conn, useMock).c_str(), HexByte(board.SlaveAddr()).c_str());

    const std::time_t startedAt = std::time(nullptr);
    const std::string reportBase =
        BesideExecutable(a.exeDir, std::string(kReportDir) + "/" + ReportBasePath(startedAt, useMock));
    RunLog log;
    RunOptions options;
    options.onItemStart = [&log](size_t index, const TestItem& item) { log.StartItem(index, item); };
    RunLogInfo info;
    info.program = "boardtest";
    info.configPath = PathToUtf8(ConfigPath(a));
    info.conn = conn;
    info.simulated = useMock;
    info.startedAt = startedAt;
    const Status logOpened = log.Open(reportBase + ".log", info, config, options);
    const bool verbose = a.Flag("--verbose");
    board.SetTrace([&log, verbose](const std::string& dir, const Bytes& frame) {
        if (verbose) PrintFrame(dir, frame);
        log.AddFrame(dir, frame);
    });

    QcRunner runner(board, config, [&log, &prompt](const ItemId& id, const std::string& question) {
        return log.Ask(prompt, id, question);
    });
    const ColumnWidths widths = MeasureColumns(runner.Items());
    const std::vector<ItemResult> results = runner.Run(
        [&widths, &log](const ItemResult& r) {
            PrintResult(r, widths);
            log.EndItem(r);
        },
        options);
    board.SetTrace(nullptr);  // it refers to `log`

    const ReportTable table = BuildReportTable(config, results);
    if (table.fail != 0) {
        std::printf("\nfailed items:\n");
        for (const ItemResult& r : results) {
            if (r.outcome == Outcome::Fail) PrintResult(r, widths);
        }
    }
    std::printf("\n%d passed, %d failed, %d skipped\n", table.pass, table.fail, table.skip);
    std::printf("RESULT: %s\n", ResultText(table.verdict));

    PrintReportSaved(reportBase + ".csv", WriteCsvReport(reportBase + ".csv", config, results));
    PrintReportSaved(reportBase + ".xlsx", WriteXlsxReport(reportBase + ".xlsx", config, results, useMock));
    Status logSaved = logOpened;
    if (logOpened.Ok()) logSaved = log.Close(table);
    PrintReportSaved(reportBase + ".log", logSaved);
    return ExitCode(table.verdict);
}

// ---------------------------------------------------------------------------
// commands
// ---------------------------------------------------------------------------
int CmdPorts() {
    const std::vector<std::string> ports = SerialPort::ListPorts();
    if (ports.empty()) std::puts("(no COM ports found)");
    for (const std::string& p : ports) std::puts(p.c_str());
    return 0;
}

int CmdRun(const Args& a) {
    TestConfig config;
    if (!LoadConfig(a, config)) return 2;
    Connection conn;
    if (!ResolveConnection(a, config, conn)) return 2;
    const bool useMock = a.Flag("--mock");
    std::unique_ptr<MainBoard> board = OpenBoard(conn, useMock, config, false);
    if (board == nullptr) return 2;
    return RunQc(*board, config, AskOperator, conn, useMock, a);
}

int CmdSelftest(const Args& a) {
    TestConfig config;
    if (!LoadConfig(a, config)) return 2;
    Connection conn;
    if (!ResolveConnection(a, config, conn)) return 2;
    const bool injectFault = a.Flag("--inject-fault");
    std::unique_ptr<MainBoard> board = OpenBoard(conn, true, config, injectFault);
    const int rc = RunQc(*board, config, MakeAutoOperator(injectFault), conn, true, a);
    if (!injectFault) return rc;

    // With faults injected, the run is only correct if the runner reported failures.
    const bool detected = rc == ExitCode(Verdict::Fail);
    std::puts(detected ? "(fault injection: failures above are expected, the runner caught them)"
                       : "BUG: injected fault was not detected");
    return detected ? 0 : 1;
}

int CmdSend(const Args& a) {
    uint32_t scmd = 0;
    Bytes payload;
    const bool argsOk = !a.positional.empty() && a.positional.size() <= 2 && ParseUint(a.positional[0], scmd) &&
                        scmd <= 0xFF && (a.positional.size() < 2 || FromHex(a.positional[1], payload));
    if (!argsOk) {
        std::fprintf(stderr, "usage: boardtest send [options] <SCMD> [PAYLOAD hex, no spaces]\n");
        return 2;
    }

    TestConfig config;
    if (!LoadConfig(a, config)) return 2;
    Connection conn;
    if (!ResolveConnection(a, config, conn)) return 2;
    std::unique_ptr<MainBoard> board = OpenBoard(conn, a.Flag("--mock"), config, false);
    if (board == nullptr) return 2;
    board->SetTrace(PrintFrame);

    const uint8_t code = static_cast<uint8_t>(scmd);
    std::printf("%s (%s) to %s\n", proto::CommandName(code), HexByte(code).c_str(),
                HexByte(board->SlaveAddr()).c_str());
    Result<Response> reply = board->Transact(code, payload);
    if (!reply.Ok()) {
        std::fprintf(stderr, "%s\n", reply.status.Describe().c_str());
        return 1;
    }
    std::printf("STATUS  %s (%s)\n", HexByte(reply.value.status).c_str(), proto::StatusName(reply.value.status));
    std::printf("PAYLOAD %s\n", ToHex(reply.value.payload).c_str());
    return reply.value.status == proto::status::kOk ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  // prompts in the config are UTF-8 (Chinese)
#endif
    if (argc < 2) {
        Usage();
        return 2;
    }
    const std::string cmd = argv[1];
    Args a = ParseArgs(argc, argv, 2);
    a.exeDir = ExecutableDir(argv[0]);
    if (!a.error.empty()) {
        std::fprintf(stderr, "error: %s\n", a.error.c_str());
        return 2;
    }

    if (cmd == "ports") return CmdPorts();
    if (cmd == "run") return CmdRun(a);
    if (cmd == "selftest") return CmdSelftest(a);
    if (cmd == "send") return CmdSend(a);
    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        Usage();
        return 0;
    }
    std::fprintf(stderr, "unknown command '%s'\n\n", cmd.c_str());
    Usage();
    return 2;
}
