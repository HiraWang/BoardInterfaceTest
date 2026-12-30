#include "core/report.h"

#include <filesystem>
#include <fstream>
#include <system_error>

#include "core/hex.h"
#include "core/xlsx_writer.h"

namespace bt {

namespace {

const char* const kSheetName = "Report";
const char* const kTitle = "品質檢測樹狀清單 (Board → IC → 連接零件)";
const char* const kNone = "-";
const char* const kIncompleteResult = "未完整";  // ReportRow::incomplete
const char* const kDirect = "直連";              // device not behind a multiplexer

// Table columns, the same in the CSV (after the level column) and the .xlsx.
const std::vector<std::string> kColumns = {"板卡 / 角色 / 零件",       "匯流排", "IC / 類型", "Addr", "MUX", "結果",
                                           "STM32 回傳數值 / 判定說明"};

// Outcome of a board or a device from those of its items.
struct Tally {
    bool anyPass = false;
    bool anyComponentPass = false;  // anyPass without the ACK checks
    bool anyFail = false;
    bool anySkip = false;
    bool anyPending = false;

    // nullptr: the item has no result yet.
    void Add(const ItemResult* r) {
        if (r == nullptr) {
            anyPending = true;
            return;
        }
        if (r->outcome == Outcome::Pass) {
            anyPass = true;
            if (r->id.component != kAckCheckName) anyComponentPass = true;
        }
        if (r->outcome == Outcome::Fail) anyFail = true;
        if (r->outcome == Outcome::Skip) anySkip = true;
    }
    void Add(const Tally& other) {
        anyPass = anyPass || other.anyPass;
        anyComponentPass = anyComponentPass || other.anyComponentPass;
        anyFail = anyFail || other.anyFail;
        anySkip = anySkip || other.anySkip;
        anyPending = anyPending || other.anyPending;
    }
    Outcome Summary() const {
        if (anyFail) return Outcome::Fail;
        if (anyPass) return Outcome::Pass;
        return Outcome::Skip;  // nothing ran: disabled, left out or empty
    }
    bool Incomplete() const { return Summary() == Outcome::Pass && anySkip; }
    const char* Text(RowLevel level) const {
        switch (Summary()) {
            case Outcome::Pass:
                if (!Incomplete()) return "全部通過";
                if (anyComponentPass) return "已測項目通過，部分項目未測";
                // Only the ACK check ran; a device row shows its result in front of this text.
                return level == RowLevel::Board ? "僅 I2C ACK 通過，零件未測試" : "零件未測試";
            case Outcome::Fail:
                return "有不良項目";
            case Outcome::Skip:
                return "未測試";
        }
        return "";
    }
};

void CountItem(ReportTable& table, const ItemResult* r) {
    const Outcome o = r != nullptr ? r->outcome : Outcome::Skip;
    switch (o) {
        case Outcome::Pass:
            ++table.pass;
            break;
        case Outcome::Fail:
            ++table.fail;
            break;
        case Outcome::Skip:
            ++table.skip;
            break;
    }
}

const char* LevelText(RowLevel level) {
    switch (level) {
        case RowLevel::Board:
            return "板卡";
        case RowLevel::Device:
            return "IC";
        case RowLevel::Component:
            return "零件";
    }
    return "";
}

std::string OrNone(const std::string& text) {
    if (text.empty()) return kNone;
    return text;
}

// Address 0x00 is not a device address (internal peripherals use it in the config).
std::string AddrText(const Device& d) {
    if (d.addr == 0x00) return kNone;
    return HexByte(d.addr);
}

std::string MuxText(const Device& d) {
    if (d.muxAddr == 0x00) return kDirect;
    return HexByte(d.muxAddr) + " CH" + std::to_string(d.muxCh);
}

// What the board reported, then why it failed or was skipped.
std::string Description(const ItemResult& r) {
    if (r.detail.empty()) return r.measured;
    if (r.measured.empty()) return r.detail;
    return r.measured + "; " + r.detail;
}

// The result of item `index`, or nullptr when the results do not line up with the config.
const ItemResult* ResultAt(const std::vector<ItemResult>& results, size_t index, const Board& b, const Device& d,
                           const std::string& component) {
    if (index >= results.size()) return nullptr;
    const ItemResult& r = results[index];
    if (r.id.board != b.name || r.id.device != d.role || r.id.component != component) return nullptr;
    return &r;
}

void SetSummary(ReportRow& row, const Tally& tally) {
    row.outcome = tally.Summary();
    row.incomplete = tally.Incomplete();
    row.pending = tally.anyPending;
    row.cells[kReportResultColumn] = row.incomplete ? kIncompleteResult : ToString(row.outcome);
    row.cells[kReportDescriptionColumn] = tally.Text(row.level);
}

// ---------------------------------------------------------------------------
// CSV
// ---------------------------------------------------------------------------

// RFC 4180: quote a field holding a comma, a quote or a line break; quotes inside are doubled.
std::string CsvField(const std::string& text) {
    if (text.find_first_of(",\"\r\n") == std::string::npos) return text;
    std::string quoted = "\"";
    for (const char ch : text) {
        if (ch == '"') quoted += '"';
        quoted += ch;
    }
    quoted += '"';
    return quoted;
}

void AppendCsvRow(std::string& out, const std::string& level, const std::vector<std::string>& fields) {
    out += CsvField(level);
    for (const std::string& field : fields) {
        out += ',';
        out += CsvField(field);
    }
    out += "\r\n";
}

// ---------------------------------------------------------------------------
// .xlsx
// ---------------------------------------------------------------------------
constexpr int kLevelCount = 3;  // board, device, component
constexpr int kIndentPerLevel = 2;
constexpr int kBannerHeight = 36;
constexpr int kBannerFontSize = 20;

// Colours: background, text.
const char* const kPassFill = "D4EDDA";
const char* const kPassText = "155724";
const char* const kFailFill = "F8D7DA";
const char* const kFailText = "721C24";
const char* const kSkipFill = "EEEEEE";
const char* const kSkipText = "6C757D";
const char* const kPassBanner = "28A745";
const char* const kFailBanner = "DC3545";
const char* const kIncompleteFill = "FFF3CD";
const char* const kBannerText = "FFFFFF";
const char* const kIncompleteText = "664D03";
const char* const kTitleFill = "F2F2F2";

// Cell styles of the rows with one outcome.
struct OutcomeStyles {
    int name[kLevelCount] = {};  // first column, indented by level
    int center = 0;              // bus, IC, Addr, MUX, result
    int left = 0;                // description
};

struct ReportStyles {
    int bannerPass = 0;
    int bannerFail = 0;
    int bannerIncomplete = 0;
    int title = 0;
    int header = 0;
    OutcomeStyles pass;
    OutcomeStyles fail;
    OutcomeStyles skip;
    OutcomeStyles incomplete;
};

int AddStyle(std::vector<XlsxStyle>& styles, const XlsxStyle& style) {
    styles.push_back(style);
    return static_cast<int>(styles.size()) - 1;
}

OutcomeStyles AddOutcomeStyles(std::vector<XlsxStyle>& styles, const char* fill, const char* text, bool bold) {
    XlsxStyle base;
    base.bold = bold;
    base.fillColor = fill;
    base.fontColor = text;
    base.border = true;

    OutcomeStyles result;
    for (int level = 0; level < kLevelCount; ++level) {
        XlsxStyle name = base;
        name.align = XlsxAlign::Left;
        name.indent = level * kIndentPerLevel;
        result.name[level] = AddStyle(styles, name);
    }
    XlsxStyle center = base;
    center.align = XlsxAlign::Center;
    result.center = AddStyle(styles, center);
    XlsxStyle left = base;
    left.align = XlsxAlign::Left;
    result.left = AddStyle(styles, left);
    return result;
}

ReportStyles AddReportStyles(std::vector<XlsxStyle>& styles) {
    ReportStyles s;
    XlsxStyle banner;
    banner.bold = true;
    banner.fontSize = kBannerFontSize;
    banner.fontColor = kBannerText;
    banner.align = XlsxAlign::Center;
    banner.fillColor = kPassBanner;
    s.bannerPass = AddStyle(styles, banner);
    banner.fillColor = kFailBanner;
    s.bannerFail = AddStyle(styles, banner);
    banner.fillColor = kIncompleteFill;
    banner.fontColor = kIncompleteText;
    s.bannerIncomplete = AddStyle(styles, banner);

    XlsxStyle title;
    title.fillColor = kTitleFill;
    title.align = XlsxAlign::Left;
    s.title = AddStyle(styles, title);

    XlsxStyle header;
    header.align = XlsxAlign::Center;
    header.border = true;
    s.header = AddStyle(styles, header);

    s.pass = AddOutcomeStyles(styles, kPassFill, kPassText, true);
    s.fail = AddOutcomeStyles(styles, kFailFill, kFailText, true);
    s.skip = AddOutcomeStyles(styles, kSkipFill, kSkipText, false);
    s.incomplete = AddOutcomeStyles(styles, kIncompleteFill, kIncompleteText, true);
    return s;
}

const OutcomeStyles& StylesFor(const ReportStyles& s, const ReportRow& r) {
    if (r.incomplete) return s.incomplete;
    switch (r.outcome) {
        case Outcome::Pass:
            return s.pass;
        case Outcome::Fail:
            return s.fail;
        case Outcome::Skip:
            return s.skip;
    }
    return s.skip;
}

int LevelIndex(RowLevel level) {
    switch (level) {
        case RowLevel::Board:
            return 0;
        case RowLevel::Device:
            return 1;
        case RowLevel::Component:
            return 2;
    }
    return 0;
}

// One row whose first cell holds `text` and is merged across the table.
XlsxRow SpanningRow(const std::string& text, int style, int height) {
    XlsxRow row;
    row.height = height;
    row.fitWidth = false;
    for (size_t col = 0; col < kColumns.size(); ++col) {
        XlsxCell cell;
        cell.style = style;
        if (col == 0) cell.text = text;
        row.cells.push_back(cell);
    }
    return row;
}

std::string SpanRange(size_t rowIndex) {
    const std::string number = std::to_string(rowIndex + 1);
    return "A" + number + ":" + XlsxColumnName(kColumns.size() - 1) + number;
}

XlsxRow TableRow(const ReportRow& r, const ReportStyles& styles) {
    const OutcomeStyles& s = StylesFor(styles, r);
    const int level = LevelIndex(r.level);
    XlsxRow row;
    row.outlineLevel = level;
    for (size_t col = 0; col < r.cells.size(); ++col) {
        XlsxCell cell;
        cell.text = r.cells[col];
        if (col == 0) {
            cell.style = s.name[level];
        } else if (col == kReportDescriptionColumn) {
            cell.style = s.left;
        } else {
            cell.style = s.center;
        }
        row.cells.push_back(cell);
    }
    return row;
}

int BannerStyle(const ReportStyles& styles, Verdict verdict) {
    switch (verdict) {
        case Verdict::Pass:
            return styles.bannerPass;
        case Verdict::Fail:
            return styles.bannerFail;
        case Verdict::Incomplete:
            return styles.bannerIncomplete;
    }
    return styles.bannerIncomplete;
}

XlsxSheet BuildSheet(const ReportTable& table, bool simulated) {
    XlsxSheet sheet;
    sheet.name = kSheetName;
    const ReportStyles styles = AddReportStyles(sheet.styles);

    sheet.merges.push_back(SpanRange(sheet.rows.size()));
    sheet.rows.push_back(SpanningRow(VerdictText(table, simulated), BannerStyle(styles, table.verdict), kBannerHeight));
    sheet.merges.push_back(SpanRange(sheet.rows.size()));
    sheet.rows.push_back(SpanningRow(kTitle, styles.title, 0));

    XlsxRow header;
    for (const std::string& name : kColumns) header.cells.push_back({name, styles.header});
    sheet.rows.push_back(header);
    sheet.frozenRows = static_cast<int>(sheet.rows.size());

    for (const ReportRow& r : table.rows) sheet.rows.push_back(TableRow(r, styles));
    return sheet;
}

// Writes `content` to `path` as is, creating the parent directories when needed.
Status WriteFile(const std::string& path, const std::string& content) {
    const Status folder = CreateParentFolder(path);
    if (!folder.Ok()) return folder;

    // As a path object like the folder above: MinGW converts non-ASCII names of a plain string differently.
    std::ofstream stream(std::filesystem::path(path), std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) return Status::Fail(Err::Io, "cannot open " + path);
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    if (stream.fail()) return Status::Fail(Err::Io, "cannot write " + path);
    return Status::Success();
}

}  // namespace

Status CreateParentFolder(const std::string& path) {
    const std::filesystem::path folder = std::filesystem::path(path).parent_path();
    if (folder.empty()) return Status::Success();
    std::error_code ec;
    std::filesystem::create_directories(folder, ec);
    if (ec.value() != 0) return Status::Fail(Err::Io, "cannot create " + folder.string() + ": " + ec.message());
    return Status::Success();
}

std::string ReportBasePath(std::time_t startedAt, bool simulated) {
    std::string name = simulated ? "mock_report_" : "report_";
    char stamp[32] = {};
    const std::tm* local = std::localtime(&startedAt);
    if (local == nullptr || std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", local) == 0) {
        name += "unknown_time";
    } else {
        name += stamp;
    }
    return name + "/" + name;
}

const std::vector<std::string>& ReportColumns() { return kColumns; }

ReportTable BuildReportTable(const TestConfig& config, const std::vector<ItemResult>& results) {
    ReportTable table;
    Tally total;
    size_t next = 0;  // QcRunner::Items() order
    for (const Board& b : config.boards) {
        const size_t boardRow = table.rows.size();
        ReportRow board;
        board.level = RowLevel::Board;
        board.enabled = b.enabled;
        board.cells = {b.name, OrNone(b.bus), OrNone(b.busType), kNone, kNone, "", ""};
        table.rows.push_back(board);
        Tally boardTally;

        for (const Device& d : b.devices) {
            const size_t deviceRow = table.rows.size();
            ReportRow device;
            device.level = RowLevel::Device;
            device.enabled = b.enabled && d.enabled;
            device.cells = {d.role, OrNone(b.bus), OrNone(d.ic), AddrText(d), MuxText(d), "", ""};
            std::string ackText;  // stays empty when the device has no ACK result
            Tally deviceTally;

            if (b.IsI2c()) {
                const ItemResult* ack = ResultAt(results, next, b, d, kAckCheckName);
                device.itemIndex = static_cast<int>(next);
                ++next;
                if (ack != nullptr && ack->outcome == Outcome::Pass) ackText = "I2C ACK OK";
                if (ack != nullptr && ack->outcome == Outcome::Fail) {
                    ackText = "NACK / 無回應 (" + Description(*ack) + ")";
                }
                deviceTally.Add(ack);
                CountItem(table, ack);
            }
            table.rows.push_back(device);

            for (const Component& c : d.components) {
                const ItemResult* r = ResultAt(results, next, b, d, c.name);
                ReportRow row;
                row.level = RowLevel::Component;
                row.enabled = b.enabled && d.enabled;
                row.itemIndex = static_cast<int>(next);
                row.pending = r == nullptr;
                ++next;
                std::string description = "not run";
                if (r != nullptr) {
                    row.outcome = r->outcome;
                    description = Description(*r);
                }
                row.cells = {c.name, kNone, ToString(c.kind), kNone, kNone, ToString(row.outcome), description};
                table.rows.push_back(row);
                deviceTally.Add(r);
                CountItem(table, r);
            }

            SetSummary(table.rows[deviceRow], deviceTally);
            if (!ackText.empty()) {
                std::string& description = table.rows[deviceRow].cells[kReportDescriptionColumn];
                description = ackText + "; " + description;
            }
            boardTally.Add(deviceTally);
        }
        SetSummary(table.rows[boardRow], boardTally);
        total.Add(boardTally);
    }

    if (total.anyFail) {
        table.verdict = Verdict::Fail;
    } else if (total.anySkip || total.anyPending || !total.anyPass) {
        table.verdict = Verdict::Incomplete;
    }
    return table;
}

std::string VerdictText(const ReportTable& table, bool simulated) {
    std::string text;
    if (simulated) text = "模擬 ";
    switch (table.verdict) {
        case Verdict::Pass:
            text += "PASS";
            break;
        case Verdict::Fail:
            text += "FAIL";
            break;
        case Verdict::Incomplete:
            text += "未完整測試";
            break;
    }
    text += " (通過 " + std::to_string(table.pass) + " / 失敗 " + std::to_string(table.fail);
    if (table.skip != 0) text += " / SKIP " + std::to_string(table.skip);
    text += ")";
    return text;
}

std::string FormatCsvReport(const TestConfig& config, const std::vector<ItemResult>& results) {
    std::string out = "\xEF\xBB\xBF";  // UTF-8 BOM
    AppendCsvRow(out, "層級", kColumns);
    for (const ReportRow& row : BuildReportTable(config, results).rows) {
        AppendCsvRow(out, LevelText(row.level), row.cells);
    }
    return out;
}

std::string FormatXlsxReport(const TestConfig& config, const std::vector<ItemResult>& results, bool simulated) {
    return BuildXlsx(BuildSheet(BuildReportTable(config, results), simulated));
}

Status WriteCsvReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results) {
    return WriteFile(path, FormatCsvReport(config, results));
}

Status WriteXlsxReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results,
                       bool simulated) {
    return WriteFile(path, FormatXlsxReport(config, results, simulated));
}

}  // namespace bt
