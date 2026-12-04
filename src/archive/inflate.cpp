#include "archive/inflate.h"

#include <zlib.h>

#include <limits>

namespace omw {

bool inflate_raw(const uint8_t* in, size_t in_size, uint8_t* out, size_t out_size) {
	if (in_size > std::numeric_limits<uInt>::max() || out_size > std::numeric_limits<uInt>::max()) return false;
	uint8_t empty_output = 0;
	z_stream stream{};
	stream.next_in = const_cast<uint8_t*>(in);
	stream.avail_in = static_cast<uInt>(in_size);
	stream.next_out = out_size ? out : &empty_output;
	stream.avail_out = out_size ? static_cast<uInt>(out_size) : 1;
	if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) return false;
	const int result = inflate(&stream, Z_FINISH);
	const bool complete = result == Z_STREAM_END && stream.total_out == out_size;
	inflateEnd(&stream);
	return complete;
}

} // namespace omw
