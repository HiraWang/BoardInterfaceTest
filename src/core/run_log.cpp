#include "core/run_log.h"

#include <cstdio>
#include <filesystem>

#include "build_version.h"
#include "core/hex.h"
#include "core/protocol.h"

namespace bt {

namespace {

std::string FormatTime(std::time_t time, const char* format) {
    char text[32] = {};
    const std::tm* local = std::localtime(&time);
    if (local == nullptr || std::strftime(text, sizeof(text), format, local) == 0) return "?";
    return text;
}

// "14:30:05.123"
std::string TimeOfDay() {
    const std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
    char fraction[8];
    std::snprintf(fraction, sizeof(fraction), ".%03d", static_cast<int>(ms));
    return FormatTime(std::chrono::system_clock::to_time_t(now), "%H:%M:%S") + fraction;
}

std::string MsSince(std::chrono::steady_clock::time_point start) {
    const std::chrono::steady_clock::duration elapsed = std::chrono::steady_clock::now() - start;
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()) + " ms";
}

std::string Hex32(uint32_t value) {
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08X", static_cast<unsigned>(value));
    return text;
}

const char* OnOff(bool on) { return on ? "asserted" : "not asserted"; }

std::string OptionsText(const RunOptions& options) {
    std::string text = "all items";
    if (!options.selected.empty()) {
        int count = 0;
        for (const bool flag : options.selected) {
            if (flag) ++count;
        }
        text = std::to_string(count) + " selected items";
    }
    if (options.skipManual) text += ", without the manual items";
    return text;
}

// "SCMD=0x10 (POWER_STATUS) SEQ=0"
std::string CommandText(uint8_t scmd, uint16_t seq) {
    return "SCMD=" + HexByte(scmd) + " (" + proto::CommandName(scmd) + ") SEQ=" + std::to_string(seq);
}

// True when `bytes` is exactly one valid frame.
bool DecodeWhole(const Bytes& bytes, Frame& frame) {
    const ScanResult scan = ScanFrame(bytes);
    if (scan.state != ScanState::Complete || scan.size != bytes.size()) return false;
    frame = scan.frame;
    return true;
}

}  // namespace

Status RunLog::Open(const std::string& path, const RunLogInfo& info, const TestConfig& config,
                    const RunOptions& options) {
    const Status folder = CreateParentFolder(path);
    if (!folder.Ok()) return folder;
    file_.open(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!file_.is_open()) return Status::Fail(Err::Io, "cannot open " + path);

    path_ = path;
    options_ = &options;
    openedAt_ = std::chrono::steady_clock::now();
    waitingForReply_ = false;

    const Connection& conn = info.conn;
    const std::string link =
        info.simulated ? "simulated main board" : conn.serial.port + " @ " + std::to_string(conn.serial.baud);
    file_ << "\xEF\xBB\xBF";  // UTF-8 BOM, like the CSV report
    Write("program       " + info.program + " " + BT_BUILD_VERSION);
    Write("started       " + FormatTime(info.startedAt, "%Y-%m-%d %H:%M:%S"));
    Write("config        " + info.configPath);
    Write("config CRC32  " + Hex32(config.textCrc32));
    Write("profile       " + config.profileName + " (schema " + config.schemaVersion + ")");
    Write("main board    " + link);
    Write("address       " + HexByte(proto::SlaveAddress(conn.modId, conn.mcuId)) + " (mod_id " + HexByte(conn.modId) +
          ", mcu_id " + HexByte(conn.mcuId) + ")");
    if (!info.simulated) {
        Write(std::string("DTR / RTS     ") + OnOff(conn.serial.dtr) + " / " + OnOff(conn.serial.rts));
    }
    Write("timeout       " + std::to_string(conn.timeoutMs) + " ms");
    Write("run           " + OptionsText(options));
    return Status::Success();
}

void RunLog::StartItem(size_t index, const TestItem& item) {
    std::string line =
        "[" + std::to_string(index + 1) + "] " + item.id.board + " / " + item.id.device + " / " + item.id.component;
    if (item.component != nullptr) line += std::string("  kind=") + ToString(item.component->kind);
    const Device& d = *item.device;
    if (d.addr != 0x00) {
        line += "  bus=" + std::to_string(d.busId) + " addr=" + HexByte(d.addr);
        if (d.muxAddr != 0x00) line += " mux=" + HexByte(d.muxAddr) + " CH" + std::to_string(d.muxCh);
    }
    Write("");
    Write(line);
}

void RunLog::AddFrame(const std::string& dir, const Bytes& frame) {
    if (dir == "TX") {
        WriteTx(frame);
    } else if (dir == "RX") {
        WriteRx(frame);
    } else {
        WriteEvent(dir + "  RAW=" + ToHex(frame));  // "RX (dropped)": bytes in front of the reply
    }
}

void RunLog::WriteTx(const Bytes& bytes) {
    NoteMissingReply();
    sentAt_ = std::chrono::steady_clock::now();
    waitingForReply_ = true;
    request_ = Request{};

    std::string text = "TX  ";
    Frame frame;
    if (DecodeWhole(bytes, frame) && DecodeRequestBody(frame.body, request_)) {
        text += CommandText(request_.scmd, request_.seq) + " PAYLOAD=[" + ToHex(request_.payload) + "]  ";
    }
    WriteEvent(text + "RAW=" + ToHex(bytes));
}

void RunLog::WriteRx(const Bytes& bytes) {
    std::string text = "RX  ";
    Frame frame;
    Response response;
    if (!DecodeWhole(bytes, frame) || !DecodeResponseBody(frame.body, response)) {
        text += "NO VALID REPLY  ";
    } else {
        text += CommandText(response.scmd, response.seq) + " STATUS=" + HexByte(response.status) + " (" +
                proto::StatusName(response.status) + ") PAYLOAD=[" + ToHex(response.payload) + "]  ";
        if (response.scmd != request_.scmd || response.seq != request_.seq) text += "NOT THE REPLY TO THIS REQUEST  ";
    }
    WriteEvent(text + "RAW=" + ToHex(bytes) + "  after " + MsSince(sentAt_));
    waitingForReply_ = false;
}

void RunLog::NoteMissingReply() {
    if (waitingForReply_) WriteEvent("RX  NOTHING RECEIVED  after " + MsSince(sentAt_));
    waitingForReply_ = false;
}

void RunLog::EndItem(const ItemResult& result) {
    NoteMissingReply();
    std::string text = ToString(result.outcome);
    if (!result.measured.empty()) text += "  " + result.measured;
    if (!result.detail.empty()) text += "  -> " + result.detail;
    WriteEvent(text);
}

bool RunLog::Ask(const QcRunner::Prompt& prompt, const ItemId& id, const std::string& question) {
    NoteMissingReply();
    WriteEvent("ASK  " + question);
    const std::chrono::steady_clock::time_point askedAt = std::chrono::steady_clock::now();
    const bool confirmed = prompt(id, question);

    std::string answer = confirmed ? "YES" : "NO";
    const bool stopped = options_ != nullptr && options_->cancel != nullptr && options_->cancel->load();
    if (!confirmed && stopped) answer = "none, the run was stopped";
    WriteEvent("ANSWER  " + answer + "  after " + MsSince(askedAt));
    return confirmed;
}

Status RunLog::Close(const ReportTable& table) {
    if (!file_.is_open()) return Status::Fail(Err::Io, "the log is not open");
    Write("");
    Write("result        " + VerdictText(table));
    Write("duration      " + MsSince(openedAt_));
    file_.close();
    options_ = nullptr;
    if (file_.fail()) return Status::Fail(Err::Io, "cannot write " + path_);
    return Status::Success();
}

void RunLog::Write(const std::string& line) {
    if (!file_.is_open()) return;
    file_ << line << "\r\n";
    file_.flush();
}

void RunLog::WriteEvent(const std::string& event) { Write(TimeOfDay() + "  " + event); }

}  // namespace bt
