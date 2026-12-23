#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace omega::core {

// Pure C++20 SHA-256 implementation (zero external dependency, portable across Windows/Linux).
std::string sha256Hex(std::string_view data);
std::string sha256HexBytes(const uint8_t* data, size_t size);

} // namespace omega::core
