#pragma once

// Minimal .xlsx writer: one sheet of text cells, each column as wide as its longest text.
// The file is a stored (uncompressed) zip of the few XML parts Excel needs; no external library.

#include <string>
#include <vector>

namespace bt {

// The whole .xlsx file. rows[0] is usually the header; every cell is written as text.
std::string BuildXlsx(const std::string& sheetName, const std::vector<std::vector<std::string>>& rows);

}  // namespace bt
