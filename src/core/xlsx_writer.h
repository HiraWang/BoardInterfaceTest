#pragma once

// Minimal .xlsx writer: one sheet of text cells with simple styles, merged cells, row outline
// (collapsible groups) and frozen top rows. Each column is as wide as its longest text.
// The file is a stored (uncompressed) zip of the few XML parts Excel needs; no external library.

#include <string>
#include <vector>

namespace bt {

enum class XlsxAlign { General, Left, Center };

struct XlsxStyle {
    bool bold = false;
    int fontSize = 11;
    std::string fontColor;  // "RRGGBB"; empty = black
    std::string fillColor;  // "RRGGBB"; empty = no fill
    XlsxAlign align = XlsxAlign::General;
    int indent = 0;       // Left only, in Excel indent steps
    bool border = false;  // thin light grey line on every side
};

struct XlsxCell {
    std::string text;
    int style = -1;  // index into XlsxSheet::styles; -1 = Excel default
};

struct XlsxRow {
    std::vector<XlsxCell> cells;
    int outlineLevel = 0;  // 0 = top level; 1..7 = grouped under the nearest row above with a lower level
    int height = 0;        // points; 0 = default
    bool fitWidth = true;  // false: the row does not widen the columns (titles over merged cells)
};

struct XlsxSheet {
    std::string name;
    std::vector<XlsxStyle> styles;
    std::vector<XlsxRow> rows;
    std::vector<std::string> merges;  // "A1:G1"
    int frozenRows = 0;               // rows kept on screen when scrolling
};

// The whole .xlsx file.
std::string BuildXlsx(const XlsxSheet& sheet);

// 0 -> "A", 25 -> "Z", 26 -> "AA".
std::string XlsxColumnName(size_t index);

}  // namespace bt
