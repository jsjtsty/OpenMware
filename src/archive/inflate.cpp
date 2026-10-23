#include "archive/inflate.h"

// stb_image's inflater, kept private to this file (the renderer has its own copy of the rest of stb_image).
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include <stb_image.h>

namespace omw {

bool inflate_raw(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size) {
	const int n = stbi_zlib_decode_noheader_buffer(reinterpret_cast<char*>(out), static_cast<int>(out_size),
												   reinterpret_cast<const char*>(in), static_cast<int>(in_size));
	return n >= 0 && static_cast<size_t>(n) == out_size;
}

} // namespace omw
