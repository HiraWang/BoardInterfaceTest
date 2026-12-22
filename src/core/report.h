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

// "report_20261221_143005", from the local time the run started; add ".csv" / ".xlsx".
std::string ReportBaseName(std::time_t startedAt);

// `results` are those of QcRunner::Run() on `config`, one per QcRunner::Items() entry.

// The whole CSV report: UTF-8 with BOM (so Excel shows the Chinese text), CRLF line ends.
std::string FormatCsvReport(const TestConfig& config, const std::vector<ItemResult>& results);

// The whole .xlsx report.
std::string FormatXlsxReport(const TestConfig& config, const std::vector<ItemResult>& results);

// Write the report to `path`, creating the parent directories when needed.
Status WriteCsvReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results);
Status WriteXlsxReport(const std::string& path, const TestConfig& config, const std::vector<ItemResult>& results);

}  // namespace bt
