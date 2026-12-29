#pragma once

#include <cstdint>
#include <string>

namespace bt {

// Standard CRC-32 as used by zip, the same value as Python's zlib.crc32().
uint32_t Crc32(const std::string& data);

}  // namespace bt
