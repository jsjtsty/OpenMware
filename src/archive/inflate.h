#pragma once

#include <cstddef>
#include <cstdint>

namespace omw {

// Inflates a raw deflate stream (no zlib header) into exactly `out_size` bytes.
bool inflate_raw(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size);

} // namespace omw
