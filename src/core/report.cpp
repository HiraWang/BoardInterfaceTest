#include "core/report.h"

#include <filesystem>
#include <fstream>
#include <system_error>

#include "core/xlsx_writer.h"

namespace bt {

namespace {

const char* const kSheetName = "Report";

// Header row, then one row per item; the CSV and the .xlsx hold the same cells.
std::vector<std::vector<std::string>> ReportRows(const std::vector<ItemResult>& results) {
    std::vector<std::vector<std::string>> rows;
    rows.push_back({"board", "device", "component", "kind", "result", "measured", "detail"});
    for (const ItemResult& r : results) {
        rows.push_back(
            {r.id.board, r.id.device, r.id.component, ToString(r.kind), ToString(r.outcome), r.measured, r.detail});
    }
    return rows;
}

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

void AppendRow(std::string& out, const std::vector<std::string>& fields) {
    for (size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) out += ',';
        out += CsvField(fields[i]);
    }
    out += "\r\n";
}

// Writes `content` to `path` as is, creating the parent directories when needed.
Status WriteFile(const std::string& path, const std::string& content) {
    const std::filesystem::path file(path);
    if (file.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec.value() != 0)
            return Status::Fail(Err::Io, "cannot create " + file.parent_path().string() + ": " + ec.message());
    }

    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    if (!stream.is_open()) return Status::Fail(Err::Io, "cannot open " + path);
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    if (stream.fail()) return Status::Fail(Err::Io, "cannot write " + path);
    return Status::Success();
}

}  // namespace

std::string ReportBaseName(std::time_t startedAt) {
    char stamp[32] = {};
    const std::tm* local = std::localtime(&startedAt);
    if (local == nullptr || std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", local) == 0) {
        return "report_unknown_time";
    }
    return std::string("report_") + stamp;
}

std::string FormatCsvReport(const std::vector<ItemResult>& results) {
    std::string out = "\xEF\xBB\xBF";  // UTF-8 BOM
    for (const std::vector<std::string>& row : ReportRows(results)) AppendRow(out, row);
    return out;
}

std::string FormatXlsxReport(const std::vector<ItemResult>& results) {
    return BuildXlsx(kSheetName, ReportRows(results));
}

Status WriteCsvReport(const std::string& path, const std::vector<ItemResult>& results) {
    return WriteFile(path, FormatCsvReport(results));
}

Status WriteXlsxReport(const std::string& path, const std::vector<ItemResult>& results) {
    return WriteFile(path, FormatXlsxReport(results));
}

}  // namespace bt
