#include "core/xlsx_writer.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace bt {

namespace {

constexpr int kColumnPadding = 2;     // characters added to the longest text of a column
constexpr int kMinColumnWidth = 8;    // characters
constexpr int kMaxColumnWidth = 255;  // Excel limit
constexpr int kDefaultFontSize = 11;
constexpr double kBoldWidthFactor = 1.1;  // bold text is about 10% wider
constexpr double kIndentWidth = 2.0;      // characters per Excel indent step

// Fixed zip time stamp (1980-01-01 00:00): the same report always gives the same bytes.
constexpr uint32_t kDosTime = 0;
constexpr uint32_t kDosDate = (1 << 5) | 1;

const char* const kXmlHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
const char* const kBorderColor = "BFBFBF";

// ---------------------------------------------------------------------------
// zip
// ---------------------------------------------------------------------------
struct ZipEntry {
    std::string name;
    std::string data;
};

uint32_t Crc32(const std::string& data) {
    uint32_t crc = 0xFFFFFFFFu;
    for (const char ch : data) {
        crc ^= static_cast<uint8_t>(ch);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t polynomial = (crc & 1u) != 0 ? 0xEDB88320u : 0u;
            crc = (crc >> 1) ^ polynomial;
        }
    }
    return ~crc;
}

// Zip fields are little-endian.
void PutU16(std::string& out, uint32_t value) {
    out += static_cast<char>(value & 0xFF);
    out += static_cast<char>((value >> 8) & 0xFF);
}

void PutU32(std::string& out, uint32_t value) {
    PutU16(out, value & 0xFFFF);
    PutU16(out, value >> 16);
}

// Zip archive with every entry stored (method 0, no compression).
std::string BuildZip(const std::vector<ZipEntry>& entries) {
    std::string out;
    std::string central;
    for (const ZipEntry& e : entries) {
        const uint32_t crc = Crc32(e.data);
        const uint32_t size = static_cast<uint32_t>(e.data.size());
        const uint32_t nameSize = static_cast<uint32_t>(e.name.size());
        const uint32_t offset = static_cast<uint32_t>(out.size());

        PutU32(out, 0x04034B50);  // local file header
        PutU16(out, 20);          // version needed to extract: 2.0
        PutU16(out, 0);           // flags
        PutU16(out, 0);           // method: stored
        PutU16(out, kDosTime);
        PutU16(out, kDosDate);
        PutU32(out, crc);
        PutU32(out, size);  // compressed size
        PutU32(out, size);  // uncompressed size
        PutU16(out, nameSize);
        PutU16(out, 0);  // extra field length
        out += e.name;
        out += e.data;

        PutU32(central, 0x02014B50);  // central directory header
        PutU16(central, 20);          // version made by
        PutU16(central, 20);          // version needed to extract
        PutU16(central, 0);           // flags
        PutU16(central, 0);           // method: stored
        PutU16(central, kDosTime);
        PutU16(central, kDosDate);
        PutU32(central, crc);
        PutU32(central, size);
        PutU32(central, size);
        PutU16(central, nameSize);
        PutU16(central, 0);  // extra field length
        PutU16(central, 0);  // comment length
        PutU16(central, 0);  // disk number
        PutU16(central, 0);  // internal attributes
        PutU32(central, 0);  // external attributes
        PutU32(central, offset);
        central += e.name;
    }

    const uint32_t centralOffset = static_cast<uint32_t>(out.size());
    const uint32_t count = static_cast<uint32_t>(entries.size());
    out += central;
    PutU32(out, 0x06054B50);  // end of central directory
    PutU16(out, 0);           // this disk
    PutU16(out, 0);           // disk with the central directory
    PutU16(out, count);
    PutU16(out, count);
    PutU32(out, static_cast<uint32_t>(central.size()));
    PutU32(out, centralOffset);
    PutU16(out, 0);  // comment length
    return out;
}

// ---------------------------------------------------------------------------
// text
// ---------------------------------------------------------------------------

// Escapes the XML specials and drops control characters that XML 1.0 does not allow.
std::string XmlText(const std::string& text) {
    std::string out;
    for (const char ch : text) {
        switch (ch) {
            case '&':
                out += "&amp;";
                break;
            case '<':
                out += "&lt;";
                break;
            case '>':
                out += "&gt;";
                break;
            case '"':
                out += "&quot;";
                break;
            default: {
                const unsigned char byte = static_cast<unsigned char>(ch);
                const bool allowed = byte >= 0x20 || ch == '\t' || ch == '\n' || ch == '\r';
                if (allowed) out += ch;
                break;
            }
        }
    }
    return out;
}

// Width in Excel characters of UTF-8 text: CJK and other 3- / 4-byte characters count as 2.
int DisplayWidth(const std::string& text) {
    int width = 0;
    for (const char ch : text) {
        const unsigned char byte = static_cast<unsigned char>(ch);
        if ((byte & 0xC0) == 0x80) continue;  // continuation byte
        if (byte >= 0xE0) {
            width += 2;
        } else {
            width += 1;
        }
    }
    return width;
}

// ---------------------------------------------------------------------------
// sheet
// ---------------------------------------------------------------------------

// Characters the cell needs, with its font size, weight and indent.
double CellWidth(const XlsxCell& cell, const std::vector<XlsxStyle>& styles) {
    double width = DisplayWidth(cell.text);
    if (cell.style < 0 || static_cast<size_t>(cell.style) >= styles.size()) return width;
    const XlsxStyle& style = styles[static_cast<size_t>(cell.style)];
    width = width * style.fontSize / kDefaultFontSize;
    if (style.bold) width *= kBoldWidthFactor;
    width += style.indent * kIndentWidth;
    return width;
}

std::vector<int> ColumnWidths(const XlsxSheet& sheet) {
    std::vector<double> needed;
    for (const XlsxRow& row : sheet.rows) {
        if (needed.size() < row.cells.size()) needed.resize(row.cells.size(), 0.0);
        if (!row.fitWidth) continue;
        for (size_t col = 0; col < row.cells.size(); ++col) {
            needed[col] = std::max(needed[col], CellWidth(row.cells[col], sheet.styles));
        }
    }
    std::vector<int> widths;
    for (const double n : needed) {
        const int width = static_cast<int>(std::ceil(n)) + kColumnPadding;
        widths.push_back(std::clamp(width, kMinColumnWidth, kMaxColumnWidth));
    }
    return widths;
}

int MaxOutlineLevel(const XlsxSheet& sheet) {
    int level = 0;
    for (const XlsxRow& row : sheet.rows) level = std::max(level, row.outlineLevel);
    return level;
}

std::string SheetViewsXml(int frozenRows) {
    if (frozenRows <= 0) return "<sheetViews><sheetView workbookViewId=\"0\"/></sheetViews>";
    const std::string topLeft = "A" + std::to_string(frozenRows + 1);
    return "<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"" + std::to_string(frozenRows) +
           "\" topLeftCell=\"" + topLeft +
           "\" activePane=\"bottomLeft\" state=\"frozen\"/><selection pane=\"bottomLeft\" activeCell=\"" + topLeft +
           "\" sqref=\"" + topLeft + "\"/></sheetView></sheetViews>";
}

std::string RowXml(const XlsxRow& row, size_t index) {
    const std::string rowNumber = std::to_string(index + 1);
    std::string xml = "<row r=\"" + rowNumber + "\"";
    if (row.height > 0) xml += " ht=\"" + std::to_string(row.height) + "\" customHeight=\"1\"";
    if (row.outlineLevel > 0) xml += " outlineLevel=\"" + std::to_string(row.outlineLevel) + "\"";
    xml += ">";
    for (size_t col = 0; col < row.cells.size(); ++col) {
        const XlsxCell& cell = row.cells[col];
        if (cell.text.empty() && cell.style < 0) continue;
        xml += "<c r=\"" + XlsxColumnName(col) + rowNumber + "\"";
        if (cell.style >= 0) xml += " s=\"" + std::to_string(cell.style + 1) + "\"";  // xf 0 is the default
        if (cell.text.empty()) {
            xml += "/>";
        } else {
            xml += " t=\"inlineStr\"><is><t xml:space=\"preserve\">" + XmlText(cell.text) + "</t></is></c>";
        }
    }
    xml += "</row>";
    return xml;
}

std::string SheetXml(const XlsxSheet& sheet) {
    std::string xml = kXmlHeader;
    xml += "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">";
    xml += "<sheetPr><outlinePr summaryBelow=\"0\"/></sheetPr>";  // group buttons on the row above the group
    xml += SheetViewsXml(sheet.frozenRows);
    xml +=
        "<sheetFormatPr defaultRowHeight=\"15\" outlineLevelRow=\"" + std::to_string(MaxOutlineLevel(sheet)) + "\"/>";

    const std::vector<int> widths = ColumnWidths(sheet);
    if (!widths.empty()) {
        xml += "<cols>";
        for (size_t col = 0; col < widths.size(); ++col) {
            const std::string number = std::to_string(col + 1);
            xml += "<col min=\"" + number + "\" max=\"" + number + "\" width=\"" + std::to_string(widths[col]) +
                   "\" customWidth=\"1\"/>";
        }
        xml += "</cols>";
    }

    xml += "<sheetData>";
    for (size_t r = 0; r < sheet.rows.size(); ++r) xml += RowXml(sheet.rows[r], r);
    xml += "</sheetData>";

    if (!sheet.merges.empty()) {
        xml += "<mergeCells count=\"" + std::to_string(sheet.merges.size()) + "\">";
        for (const std::string& range : sheet.merges) xml += "<mergeCell ref=\"" + range + "\"/>";
        xml += "</mergeCells>";
    }
    xml += "</worksheet>";
    return xml;
}

// ---------------------------------------------------------------------------
// styles: style i uses font i + 1, fill i + 2, border i + 1 and cell format i + 1
// (index 0 of each list is Excel's default; fill 1 is the required gray125)
// ---------------------------------------------------------------------------
std::string FontXml(bool bold, int size, const std::string& color) {
    std::string xml = "<font>";
    if (bold) xml += "<b/>";
    xml += "<sz val=\"" + std::to_string(size) + "\"/>";
    if (color.empty()) {
        xml += "<color theme=\"1\"/>";
    } else {
        xml += "<color rgb=\"FF" + color + "\"/>";
    }
    xml += "<name val=\"Calibri\"/><family val=\"2\"/></font>";
    return xml;
}

std::string FillXml(const std::string& color) {
    if (color.empty()) return "<fill><patternFill patternType=\"none\"/></fill>";
    return "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF" + color +
           "\"/><bgColor indexed=\"64\"/></patternFill></fill>";
}

std::string BorderXml(bool border) {
    if (!border) return "<border><left/><right/><top/><bottom/><diagonal/></border>";
    const std::string side = " style=\"thin\"><color rgb=\"FF" + std::string(kBorderColor) + "\"/>";
    return "<border><left" + side + "</left><right" + side + "</right><top" + side + "</top><bottom" + side +
           "</bottom><diagonal/></border>";
}

std::string AlignmentXml(const XlsxStyle& style) {
    std::string xml = "<alignment";
    if (style.align == XlsxAlign::Left) xml += " horizontal=\"left\"";
    if (style.align == XlsxAlign::Center) xml += " horizontal=\"center\"";
    xml += " vertical=\"center\"";
    if (style.align == XlsxAlign::Left && style.indent > 0) xml += " indent=\"" + std::to_string(style.indent) + "\"";
    xml += "/>";
    return xml;
}

std::string StylesXml(const std::vector<XlsxStyle>& styles) {
    const std::string count = std::to_string(styles.size() + 1);
    std::string xml = kXmlHeader;
    xml += "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">";

    xml += "<fonts count=\"" + count + "\">" + FontXml(false, kDefaultFontSize, "");
    for (const XlsxStyle& s : styles) xml += FontXml(s.bold, s.fontSize, s.fontColor);
    xml += "</fonts>";

    xml += "<fills count=\"" + std::to_string(styles.size() + 2) + "\">" + FillXml("") +
           "<fill><patternFill patternType=\"gray125\"/></fill>";
    for (const XlsxStyle& s : styles) xml += FillXml(s.fillColor);
    xml += "</fills>";

    xml += "<borders count=\"" + count + "\">" + BorderXml(false);
    for (const XlsxStyle& s : styles) xml += BorderXml(s.border);
    xml += "</borders>";

    xml += "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>";
    xml += "<cellXfs count=\"" + count + "\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>";
    for (size_t i = 0; i < styles.size(); ++i) {
        xml += "<xf numFmtId=\"0\" fontId=\"" + std::to_string(i + 1) + "\" fillId=\"" + std::to_string(i + 2) +
               "\" borderId=\"" + std::to_string(i + 1) +
               "\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyBorder=\"1\" applyAlignment=\"1\">" +
               AlignmentXml(styles[i]) + "</xf>";
    }
    xml += "</cellXfs>";

    xml += "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>";
    xml += "</styleSheet>";
    return xml;
}

// ---------------------------------------------------------------------------
// package parts
// ---------------------------------------------------------------------------
std::string ContentTypesXml() {
    return std::string(kXmlHeader) +
           "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
           "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
           "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
           "<Override PartName=\"/xl/workbook.xml\" "
           "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
           "<Override PartName=\"/xl/worksheets/sheet1.xml\" "
           "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
           "<Override PartName=\"/xl/styles.xml\" "
           "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
           "</Types>";
}

std::string RootRelsXml() {
    return std::string(kXmlHeader) +
           "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
           "<Relationship Id=\"rId1\" "
           "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
           "Target=\"xl/workbook.xml\"/>"
           "</Relationships>";
}

std::string WorkbookRelsXml() {
    return std::string(kXmlHeader) +
           "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
           "<Relationship Id=\"rId1\" "
           "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
           "Target=\"worksheets/sheet1.xml\"/>"
           "<Relationship Id=\"rId2\" "
           "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" "
           "Target=\"styles.xml\"/>"
           "</Relationships>";
}

std::string WorkbookXml(const std::string& sheetName) {
    return std::string(kXmlHeader) +
           "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
           "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
           "<sheets><sheet name=\"" +
           XmlText(sheetName) + "\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
}

}  // namespace

std::string XlsxColumnName(size_t index) {
    std::string name;
    size_t n = index + 1;
    while (n > 0) {
        const size_t letter = (n - 1) % 26;
        name.insert(name.begin(), static_cast<char>('A' + letter));
        n = (n - 1) / 26;
    }
    return name;
}

std::string BuildXlsx(const XlsxSheet& sheet) {
    std::vector<ZipEntry> entries;
    entries.push_back({"[Content_Types].xml", ContentTypesXml()});
    entries.push_back({"_rels/.rels", RootRelsXml()});
    entries.push_back({"xl/workbook.xml", WorkbookXml(sheet.name)});
    entries.push_back({"xl/_rels/workbook.xml.rels", WorkbookRelsXml()});
    entries.push_back({"xl/styles.xml", StylesXml(sheet.styles)});
    entries.push_back({"xl/worksheets/sheet1.xml", SheetXml(sheet)});
    return BuildZip(entries);
}

}  // namespace bt
