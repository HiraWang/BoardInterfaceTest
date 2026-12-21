#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bt {

using Bytes = std::vector<uint8_t>;

// "6E 44 03"; an empty buffer is written as "-".
std::string ToHex(const Bytes& data);

// "6E4403" or "6e4403" (no separators). Returns false on odd length / non-hex characters.
bool FromHex(const std::string& text, Bytes& out);

// "0x0A"
std::string HexByte(uint8_t value);

// Decimal or 0x-prefixed hex.
bool ParseUint(const std::string& text, uint32_t& out);

}  // namespace bt
