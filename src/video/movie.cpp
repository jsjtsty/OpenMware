#include "video/movie.h"

#include "media/ffmpeg_demux.h"

extern "C" {
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace omw {
using ffmpeg::Demux;

struct Movie::Impl {
	std::vector<uint8_t> file;
	Demux video;
	AVFrame* frame = nullptr;
	AVFrame* due = nullptr; // newest decoded frame due for display
	AVPacket* pkt = nullptr;
	SwsContext* sws = nullptr;
	int w = 0, h = 0;
	double duration = 0;
	double frame_time = -1; // time of the frame currently held in `frame`
	bool have_frame = false, eof = false, drained = false;
	std::shared_ptr<const Pcm> pcm;

	~Impl() {
		sws_freeContext(sws);
		av_frame_free(&frame);
		av_frame_free(&due);
		av_packet_free(&pkt);
	}

	double to_ms(int64_t pts) const {
		const AVStream* st = video.fmt->streams[video.stream];
		return static_cast<double>(pts) * av_q2d(st->time_base) * 1000.0;
	}

	// Decodes the next video frame into `frame`; false at the end of the stream.
	bool next_frame() {
		while (true) {
			const int r = avcodec_receive_frame(video.codec, frame);
			if (r == 0) {
				const int64_t pts = frame->best_effort_timestamp;
				frame_time = pts == AV_NOPTS_VALUE ? frame_time + 33.3 : to_ms(pts);
				have_frame = true;
				return true;
			}
			if (r == AVERROR_EOF) return false;
			if (r != AVERROR(EAGAIN)) return false;
			if (eof) {
				if (drained) return false;
				avcodec_send_packet(video.codec, nullptr);
				drained = true;
				continue;
			}
			const int rr = av_read_frame(video.fmt, pkt);
			if (rr < 0) {
				eof = true;
				continue;
			}
			if (pkt->stream_index == video.stream) avcodec_send_packet(video.codec, pkt);
			av_packet_unref(pkt);
		}
	}

	void decode_audio() {
		Demux a;
		if (!a.open(file, AVMEDIA_TYPE_AUDIO)) return;
		SwrContext* swr = nullptr;
		AVChannelLayout out_layout;
		av_channel_layout_default(&out_layout, 2);
		if (swr_alloc_set_opts2(&swr, &out_layout, AV_SAMPLE_FMT_S16, 48000, &a.codec->ch_layout, a.codec->sample_fmt,
								a.codec->sample_rate, 0, nullptr) < 0 || swr_init(swr) < 0) {
			swr_free(&swr);
			return;
		}
		auto out = std::make_shared<Pcm>();
		out->channels = 2;
		out->rate = 48000;
		AVPacket* p = av_packet_alloc();
		AVFrame* f = av_frame_alloc();
		std::vector<int16_t> tmp;
		auto drain = [&](bool flush) {
			while (flush || avcodec_receive_frame(a.codec, f) == 0) {
				const int max_out = swr_get_out_samples(swr, flush ? 0 : f->nb_samples) + 64;
				tmp.resize(static_cast<size_t>(max_out) * 2);
				uint8_t* dst[1] = {reinterpret_cast<uint8_t*>(tmp.data())};
				const int n = swr_convert(swr, dst, max_out, flush ? nullptr : const_cast<const uint8_t**>(f->extended_data),
										  flush ? 0 : f->nb_samples);
				if (n > 0) out->data.insert(out->data.end(), tmp.begin(), tmp.begin() + static_cast<size_t>(n) * 2);
				if (flush) break;
			}
		};
		while (av_read_frame(a.fmt, p) >= 0) {
			if (p->stream_index == a.stream && avcodec_send_packet(a.codec, p) >= 0) drain(false);
			av_packet_unref(p);
		}
		avcodec_send_packet(a.codec, nullptr);
		drain(false);
		drain(true);
		av_frame_free(&f);
		av_packet_free(&p);
		swr_free(&swr);
		av_channel_layout_uninit(&out_layout);
		if (!out->data.empty()) pcm = out;
	}
};

Movie::Movie() : impl_(std::make_unique<Impl>()) {}
Movie::~Movie() = default;

std::unique_ptr<Movie> Movie::open(std::vector<uint8_t> file, std::string* error) {
	std::unique_ptr<Movie> m(new Movie());
	Impl& d = *m->impl_;
	d.file = std::move(file);
	if (!d.video.open(d.file, AVMEDIA_TYPE_VIDEO)) {
		if (error) *error = "no decodable video stream";
		return nullptr;
	}
	d.w = d.video.codec->width;
	d.h = d.video.codec->height;
	const AVFormatContext* f = d.video.fmt;
	d.duration = f->duration > 0 ? static_cast<double>(f->duration) * 1000.0 / AV_TIME_BASE : 0.0;
	d.frame = av_frame_alloc();
	d.due = av_frame_alloc();
	d.pkt = av_packet_alloc();
	if (!d.frame || !d.due || !d.pkt) {
		if (error) *error = "could not allocate video frame buffers";
		return nullptr;
	}
	d.decode_audio();
	return m;
}

int Movie::width() const { return impl_->w; }
int Movie::height() const { return impl_->h; }
double Movie::duration_ms() const { return impl_->duration; }
std::shared_ptr<const Pcm> Movie::audio() const { return impl_->pcm; }
bool Movie::at_end() const { return impl_->drained && !impl_->have_frame; }

void Movie::rewind() {
	Impl& d = *impl_;
	av_seek_frame(d.video.fmt, -1, 0, AVSEEK_FLAG_BACKWARD);
	avcodec_flush_buffers(d.video.codec);
	d.eof = d.drained = d.have_frame = false;
	d.frame_time = -1;
}

bool Movie::advance(double t_ms, std::vector<uint8_t>& rgba) {
	Impl& d = *impl_;
	// Decode every dependency but convert only the last frame due at this tick.
	// Keep the next (future) frame in d.frame for the following call.
	bool changed = false;
	while (d.have_frame || d.next_frame()) {
		if (d.frame_time > t_ms) break;
		av_frame_unref(d.due);
		av_frame_move_ref(d.due, d.frame);
		d.have_frame = false;
		changed = true;
	}
	if (!changed) return false;
	d.sws = sws_getCachedContext(d.sws, d.due->width, d.due->height, static_cast<AVPixelFormat>(d.due->format), d.w, d.h,
								 AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
	if (!d.sws) {
		av_frame_unref(d.due);
		return false;
	}
	rgba.resize(static_cast<size_t>(d.w) * d.h * 4);
	uint8_t* dst[1] = {rgba.data()};
	const int stride[1] = {d.w * 4};
	const int rows = sws_scale(d.sws, d.due->data, d.due->linesize, 0, d.due->height, dst, stride);
	av_frame_unref(d.due);
	return rows == d.h;
}

} // namespace omw
