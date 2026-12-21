#include "core/hex.h"

#include <cerrno>
#include <cstdlib>

namespace bt {

static const char kHexDigits[] = "0123456789ABCDEF";

std::string ToHex(const Bytes& data) {
    if (data.empty()) return "-";
    std::string s;
    s.reserve(data.size() * 3);
    for (uint8_t b : data) {
        if (!s.empty()) s.push_back(' ');
        s.push_back(kHexDigits[b >> 4]);
        s.push_back(kHexDigits[b & 0x0F]);
    }
    return s;
}

static int Nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool FromHex(const std::string& text, Bytes& out) {
    out.clear();
    if (text.size() % 2 != 0) return false;
    out.reserve(text.size() / 2);
    for (size_t i = 0; i < text.size(); i += 2) {
        int hi = Nibble(text[i]);
        int lo = Nibble(text[i + 1]);
        if (hi < 0 || lo < 0) {
            out.clear();
            return false;
        }
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

std::string HexByte(uint8_t value) {
    std::string s = "0x";
    s.push_back(kHexDigits[value >> 4]);
    s.push_back(kHexDigits[value & 0x0F]);
    return s;
}

bool ParseUint(const std::string& text, uint32_t& out) {
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    unsigned long v = std::strtoul(text.c_str(), &end, 0);
    if (errno != 0 || end == text.c_str() || *end != '\0' || v > 0xFFFFFFFFul) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

}  // namespace bt
