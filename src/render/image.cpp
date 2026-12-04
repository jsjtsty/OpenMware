#include "render/image.h"

#include "media/ffmpeg_ptr.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include <cstring>
#include <limits>
#include <utility>

namespace omw {
namespace {

AVCodecID image_codec(const std::vector<uint8_t>& file) {
	if (file.size() >= 12 && std::memcmp(file.data(), "RIFF", 4) == 0 && std::memcmp(file.data() + 8, "WEBP", 4) == 0)
		return AV_CODEC_ID_WEBP;
	if (file.size() >= 8 && std::memcmp(file.data(), "\x89PNG\r\n\x1a\n", 8) == 0) return AV_CODEC_ID_PNG;
	if (file.size() >= 2 && file[0] == 0xff && file[1] == 0xd8) return AV_CODEC_ID_MJPEG;
	return AV_CODEC_ID_NONE;
}

} // namespace

bool decode_image(const std::vector<uint8_t>& file, Image& out) {
	if (file.size() > static_cast<size_t>(std::numeric_limits<int>::max())) return false;
	const AVCodec* decoder = avcodec_find_decoder(image_codec(file));
	if (!decoder) return false;

	ffmpeg::Ptr<AVCodecContext, avcodec_free_context> codec(avcodec_alloc_context3(decoder));
	ffmpeg::Ptr<AVPacket, av_packet_free> packet(av_packet_alloc());
	ffmpeg::Ptr<AVFrame, av_frame_free> frame(av_frame_alloc());
	if (!codec || !packet || !frame || avcodec_open2(codec.get(), decoder, nullptr) < 0 ||
		av_new_packet(packet.get(), static_cast<int>(file.size())) < 0) return false;
	// av_new_packet provides the zero padding FFmpeg requires past the end of the compressed data.
	std::memcpy(packet->data, file.data(), file.size());
	if (avcodec_send_packet(codec.get(), packet.get()) < 0 || avcodec_receive_frame(codec.get(), frame.get()) < 0) return false;

	const int size = av_image_get_buffer_size(AV_PIX_FMT_RGBA, frame->width, frame->height, 1);
	if (size < 0) return false;
	ffmpeg::Ptr<AVFrame, av_frame_free> rgba(av_frame_alloc());
	ffmpeg::Ptr<SwsContext, sws_free_context> scaler(sws_alloc_context());
	if (!rgba || !scaler) return false;
	rgba->width = frame->width;
	rgba->height = frame->height;
	rgba->format = AV_PIX_FMT_RGBA;
	rgba->color_range = AVCOL_RANGE_JPEG;
	if (sws_scale_frame(scaler.get(), rgba.get(), frame.get()) < 0) return false;

	Image image{rgba->width, rgba->height, std::vector<uint8_t>(size)};
	if (av_image_copy_to_buffer(image.rgba.data(), size, rgba->data, rgba->linesize, AV_PIX_FMT_RGBA, image.w, image.h, 1) != size)
		return false;
	out = std::move(image);
	return true;
}

} // namespace omw
