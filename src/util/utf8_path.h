// UTF-8 string to std::filesystem::path conversion.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace omw {

// Builds a filesystem path from UTF-8 bytes without relying on the deprecated
// std::filesystem::u8path or a char* -> char8_t* cast.
inline std::filesystem::path path_from_utf8(std::string_view s) {
	return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

} // namespace omw
