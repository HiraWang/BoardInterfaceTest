#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bt {

using Bytes = std::vector<uint8_t>;

// "DEADBEEF"; an empty buffer is written as "-" so every token on a command line is non-empty.
std::string ToHex(const Bytes& data);

// Accepts upper/lower case, "-" means empty. Returns false on odd length / non-hex characters.
bool FromHex(const std::string& text, Bytes& out);

// Every byte bitwise inverted (the RS485 echo answer).
Bytes InvertBits(const Bytes& data);

// Decimal or 0x-prefixed hex.
bool ParseUint(const std::string& text, uint32_t& out);

}  // namespace bt
