#include "audio/audio.h"

#include "media/ffmpeg_demux.h"
#include "media/ffmpeg_ptr.h"

extern "C" {
#include <libswresample/swresample.h>
}

namespace omw {

std::shared_ptr<const Pcm> decode_ogg(const std::vector<uint8_t>& file) {
	const AVInputFormat* format = av_find_input_format("ogg");
	ffmpeg::Demux demux;
	if (!format || !demux.open(file, AVMEDIA_TYPE_AUDIO, format) || demux.codec->codec_id != AV_CODEC_ID_VORBIS) return nullptr;

	ffmpeg::Ptr<AVPacket, av_packet_free> packet(av_packet_alloc());
	ffmpeg::Ptr<AVFrame, av_frame_free> frame(av_frame_alloc());
	if (!packet || !frame) return nullptr;

	auto pcm = std::make_shared<Pcm>();
	ffmpeg::Ptr<SwrContext, swr_free> converter;
	auto append_frame = [&] {
		if (frame->nb_samples == 0) return true;
		if (!converter) {
			pcm->channels = frame->ch_layout.nb_channels;
			pcm->rate = frame->sample_rate;
			if (pcm->channels <= 0 || pcm->rate <= 0) return false;
			// Keep the original sample rate and channel layout. The mixer handles playback rate and looping.
			SwrContext* context = nullptr;
			const int result = swr_alloc_set_opts2(&context, &frame->ch_layout, AV_SAMPLE_FMT_S16, pcm->rate,
												 &frame->ch_layout, static_cast<AVSampleFormat>(frame->format), pcm->rate, 0, nullptr);
			converter.reset(context);
			if (result < 0 || swr_init(converter.get()) < 0) return false;
		}
		if (frame->sample_rate != pcm->rate || frame->ch_layout.nb_channels != pcm->channels) return false;
		const int capacity = swr_get_out_samples(converter.get(), frame->nb_samples);
		const size_t offset = pcm->data.size();
		if (capacity < 0 || static_cast<size_t>(capacity) > (pcm->data.max_size() - offset) / pcm->channels) return false;
		pcm->data.resize(offset + static_cast<size_t>(capacity) * pcm->channels);
		uint8_t* dst = reinterpret_cast<uint8_t*>(pcm->data.data() + offset);
		const int samples = swr_convert(converter.get(), &dst, capacity, const_cast<const uint8_t**>(frame->extended_data), frame->nb_samples);
		if (samples < 0) return false;
		pcm->data.resize(offset + static_cast<size_t>(samples) * pcm->channels);
		return true;
	};
	auto drain = [&] {
		int status = 0;
		while ((status = avcodec_receive_frame(demux.codec, frame.get())) == 0) {
			if (!append_frame()) return false;
			av_frame_unref(frame.get());
		}
		return status == AVERROR(EAGAIN) || status == AVERROR_EOF;
	};
	int read_status = 0;
	while ((read_status = av_read_frame(demux.fmt, packet.get())) >= 0) {
		if (packet->stream_index == demux.stream && (avcodec_send_packet(demux.codec, packet.get()) < 0 || !drain()))
			return nullptr;
		av_packet_unref(packet.get());
	}
	if (read_status != AVERROR_EOF || avcodec_send_packet(demux.codec, nullptr) < 0 || !drain() || pcm->data.empty())
		return nullptr;
	return pcm;
}

} // namespace omw
