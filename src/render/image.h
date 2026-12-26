// Image decoding to RGBA8 and PNG output.
#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace omw {

struct Image {
	int w = 0, h = 0;
	std::vector<uint8_t> rgba; // w*h*4, straight alpha
};

bool decode_image(const std::vector<uint8_t>& file, Image& out);

// Writes straight RGBA8 pixels to a filesystem path. Pitch is the source row stride in bytes.
bool save_rgba_png(const std::filesystem::path& path, const void* pixels, int width, int height, int pitch);

} // namespace omw
