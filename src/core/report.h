#pragma once

// Report of one QC run, laid out as a tree: board -> device (IC) -> component, in config order.
// Board and device rows sum up their components (any FAIL -> FAIL); the ACK check of an IC is part of its device row.
// Saved twice with the same rows: CSV for programs, .xlsx with the result banner, colours, collapsible groups and
// fitted columns for people.

#include <ctime>
#include <string>
#include <vector>

#include "core/qc_runner.h"
#include "core/status.h"
#include "core/test_config.h"

namespace bt {

// Creates the folder of the file `path` when it does not exist yet.
Status CreateParentFolder(const std::string& path);

// Where the files of one run go, relative to the report folder: "report_20261221_143005/report_20261221_143005", a
// folder of its own named like the files. From the local time the run started; add ".csv" / ".xlsx" / ".log".
// `simulated` gives "mock_report_..." for both, in ASCII because the system code page may lack the Chinese characters.
std::string ReportBasePath(std::time_t startedAt, bool simulated = false);

// Table columns: name, bus, IC / kind, address, MUX, result, description.
constexpr size_t kReportResultColumn = 5;
constexpr size_t kReportDescriptionColumn = 6;
const std::vector<std::string>& ReportColumns();  // the headings

enum class RowLevel { Board, Device, Component };

struct ReportRow {
    RowLevel level = RowLevel::Component;
    Outcome outcome = Outcome::Skip;
    bool incomplete = false;         // board or device: what ran passed, but some items were skipped
    std::vector<std::string> cells;  // one per ReportColumns()
    int itemIndex = -1;    // QcRunner::Items() entry shown by this row: a component, or the ACK check of a device
    bool pending = false;  // some results of this row or of the rows below it are not there yet
    bool enabled = true;   // false when the config disables the board or the device
};

enum class Verdict {
    Pass,
    Fail,
    Incomplete  // nothing failed, but items were skipped for whatever reason, are pending, or there are none
};

struct ReportTable {
    std::vector<ReportRow> rows;
    int pass = 0;  // counts of the test items: components and ACK checks
    int fail = 0;
    int skip = 0;
    Verdict verdict = Verdict::Pass;
};

// `results` are those of QcRunner::Run() on `config`, one per QcRunner::Items() entry. While a run is still going it
// may hold only the first ones.
ReportTable BuildReportTable(const TestConfig& config, const std::vector<ItemResult>& results);

// "FAIL (通過 27 / 失敗 8)", with the SKIP count only when there is one. `simulated` puts "模擬" in front, for results
// that did not come from a real main board.
std::string VerdictText(const ReportTable& table, bool simulated = false);

// The whole CSV report: UTF-8 with BOM (so Excel shows the Chinese text), CRLF line ends.
std::string FormatCsvReport(const TestConfig& config, const std::vector<ItemResult>& results);

// The whole .xlsx report. `simulated` as in VerdictText(), for the banner.
std::string FormatXlsxReport(const TestConfig& config, const std::vector<ItemResult>& results, bool simulated = false);

// Write the report to `path`, creating the parent directories when needed.
Status WriteCsvReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results);
Status WriteXlsxReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results,
                       bool simulated = false);

}  // namespace bt
