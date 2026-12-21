#include "core/xlsx_writer.h"

#include <algorithm>
#include <cstdint>

namespace bt {

namespace {

constexpr int kColumnPadding = 2;     // characters added to the longest text of a column
constexpr int kMinColumnWidth = 8;    // characters
constexpr int kMaxColumnWidth = 255;  // Excel limit

// Fixed zip time stamp (1980-01-01 00:00): the same report always gives the same bytes.
constexpr uint32_t kDosTime = 0;
constexpr uint32_t kDosDate = (1 << 5) | 1;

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

// 0 -> "A", 25 -> "Z", 26 -> "AA".
std::string ColumnName(size_t index) {
    std::string name;
    size_t n = index + 1;
    while (n > 0) {
        const size_t letter = (n - 1) % 26;
        name.insert(name.begin(), static_cast<char>('A' + letter));
        n = (n - 1) / 26;
    }
    return name;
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

std::vector<int> ColumnWidths(const std::vector<std::vector<std::string>>& rows) {
    std::vector<int> widths;
    for (const std::vector<std::string>& row : rows) {
        if (widths.size() < row.size()) widths.resize(row.size(), 0);
        for (size_t col = 0; col < row.size(); ++col) {
            widths[col] = std::max(widths[col], DisplayWidth(row[col]));
        }
    }
    for (int& w : widths) {
        w = std::clamp(w + kColumnPadding, kMinColumnWidth, kMaxColumnWidth);
    }
    return widths;
}

std::string SheetXml(const std::vector<std::vector<std::string>>& rows) {
    std::string xml =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
        "<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">";

    const std::vector<int> widths = ColumnWidths(rows);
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
    for (size_t r = 0; r < rows.size(); ++r) {
        const std::string rowNumber = std::to_string(r + 1);
        xml += "<row r=\"" + rowNumber + "\">";
        for (size_t col = 0; col < rows[r].size(); ++col) {
            if (rows[r][col].empty()) continue;
            xml += "<c r=\"" + ColumnName(col) + rowNumber + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">" +
                   XmlText(rows[r][col]) + "</t></is></c>";
        }
        xml += "</row>";
    }
    xml += "</sheetData></worksheet>";
    return xml;
}

const char* const kContentTypesXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
    "<Override PartName=\"/xl/workbook.xml\" "
    "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
    "<Override PartName=\"/xl/worksheets/sheet1.xml\" "
    "ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
    "</Types>";

const char* const kRootRelsXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Id=\"rId1\" "
    "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" "
    "Target=\"xl/workbook.xml\"/>"
    "</Relationships>";

const char* const kWorkbookRelsXml =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Id=\"rId1\" "
    "Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" "
    "Target=\"worksheets/sheet1.xml\"/>"
    "</Relationships>";

std::string WorkbookXml(const std::string& sheetName) {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
           "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
           "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
           "<sheets><sheet name=\"" +
           XmlText(sheetName) + "\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
}

}  // namespace

std::string BuildXlsx(const std::string& sheetName, const std::vector<std::vector<std::string>>& rows) {
    std::vector<ZipEntry> entries;
    entries.push_back({"[Content_Types].xml", kContentTypesXml});
    entries.push_back({"_rels/.rels", kRootRelsXml});
    entries.push_back({"xl/workbook.xml", WorkbookXml(sheetName)});
    entries.push_back({"xl/_rels/workbook.xml.rels", kWorkbookRelsXml});
    entries.push_back({"xl/worksheets/sheet1.xml", SheetXml(rows)});
    return BuildZip(entries);
}

}  // namespace bt
