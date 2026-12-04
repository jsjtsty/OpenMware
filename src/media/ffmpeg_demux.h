#pragma once

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace omw::ffmpeg {

// Reads from the in-memory file; every demuxer gets its own cursor.
struct MemSource {
	const std::vector<uint8_t>* data = nullptr;
	size_t pos = 0;
};

inline int mem_read(void* opaque, uint8_t* buf, int size) {
	auto* m = static_cast<MemSource*>(opaque);
	const size_t left = m->data->size() - m->pos;
	if (left == 0) return AVERROR_EOF;
	const size_t n = std::min(left, static_cast<size_t>(size));
	std::memcpy(buf, m->data->data() + m->pos, n);
	m->pos += n;
	return static_cast<int>(n);
}

inline int64_t mem_seek(void* opaque, int64_t offset, int whence) {
	auto* m = static_cast<MemSource*>(opaque);
	const int64_t size = static_cast<int64_t>(m->data->size());
	if ((whence & ~AVSEEK_FORCE) == AVSEEK_SIZE) return size;
	int64_t base = 0;
	switch (whence & ~AVSEEK_FORCE) {
	case SEEK_CUR: base = static_cast<int64_t>(m->pos); break;
	case SEEK_END: base = size; break;
	case SEEK_SET: break;
	default: return AVERROR(EINVAL);
	}
	if (offset < -base || offset > size - base) return AVERROR(EINVAL);
	m->pos = static_cast<size_t>(base + offset);
	return base + offset;
}

struct Demux {
	MemSource src;
	AVFormatContext* fmt = nullptr;
	AVIOContext* io = nullptr;
	AVCodecContext* codec = nullptr;
	int stream = -1;

	Demux() = default;
	Demux(const Demux&) = delete;
	Demux& operator=(const Demux&) = delete;

	~Demux() {
		avcodec_free_context(&codec);
		if (fmt) avformat_close_input(&fmt);
		if (io) {
			av_freep(&io->buffer);
			avio_context_free(&io);
		}
	}

	bool open(const std::vector<uint8_t>& file, AVMediaType type, const AVInputFormat* format = nullptr) {
		src.data = &file;
		const int bufsize = 1 << 16;
		auto* buf = static_cast<uint8_t*>(av_malloc(bufsize));
		if (!buf) return false;
		io = avio_alloc_context(buf, bufsize, 0, &src, mem_read, nullptr, mem_seek);
		if (!io) {
			av_free(buf);
			return false;
		}
		fmt = avformat_alloc_context();
		if (!fmt) return false;
		fmt->pb = io;
		fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
		if (avformat_open_input(&fmt, nullptr, format, nullptr) < 0) return false;
		if (avformat_find_stream_info(fmt, nullptr) < 0) return false;
		const AVCodec* dec = nullptr;
		stream = av_find_best_stream(fmt, type, -1, -1, &dec, 0);
		if (stream < 0 || !dec) return false;
		codec = avcodec_alloc_context3(dec);
		const AVStream* selected = fmt->streams[stream];
		if (!codec || avcodec_parameters_to_context(codec, selected->codecpar) < 0) return false;
		codec->pkt_timebase = selected->time_base;
		return avcodec_open2(codec, dec, nullptr) >= 0;
	}
};

} // namespace omw::ffmpeg
