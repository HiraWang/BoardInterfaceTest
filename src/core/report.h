#pragma once

// Report of one QC run: one row per test item, in the order the items ran.
// Saved twice with the same cells: CSV for programs, .xlsx with fitted column widths for people.

#include <ctime>
#include <string>
#include <vector>

#include "core/qc_runner.h"
#include "core/status.h"

namespace bt {

// "report_20261221_143005", from the local time the run started; add ".csv" / ".xlsx".
std::string ReportBaseName(std::time_t startedAt);

// The whole CSV report: UTF-8 with BOM (so Excel shows the Chinese text), CRLF line ends.
std::string FormatCsvReport(const std::vector<ItemResult>& results);

// The whole .xlsx report: each column as wide as its longest text.
std::string FormatXlsxReport(const std::vector<ItemResult>& results);

// Write the report to `path`, creating the parent directories when needed.
Status WriteCsvReport(const std::string& path, const std::vector<ItemResult>& results);
Status WriteXlsxReport(const std::string& path, const std::vector<ItemResult>& results);

}  // namespace bt
