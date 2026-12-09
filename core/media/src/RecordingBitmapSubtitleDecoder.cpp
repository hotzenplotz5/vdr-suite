#include "RecordingBitmapSubtitleDecoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/mathematics.h>
}

#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace vdrsuite::media
{
namespace
{

struct InputCloser
{
    void operator()(AVFormatContext* context) const { avformat_close_input(&context); }
};
struct CodecCloser
{
    void operator()(AVCodecContext* context) const { avcodec_free_context(&context); }
};
struct PacketCloser
{
    void operator()(AVPacket* packet) const { av_packet_free(&packet); }
};
struct SubtitleOwner
{
    AVSubtitle value{};
    ~SubtitleOwner() { avsubtitle_free(&value); }
};

bool bitmapCodec(AVCodecID codec)
{
    return codec == AV_CODEC_ID_DVD_SUBTITLE ||
        codec == AV_CODEC_ID_HDMV_PGS_SUBTITLE ||
        codec == AV_CODEC_ID_DVB_SUBTITLE;
}

BitmapSubtitleDecodeResult failure(const char* reason)
{
    return {false, false, reason};
}

bool copyRectangle(const AVSubtitleRect& source, BitmapSubtitleRect& target)
{
    if (source.type != SUBTITLE_BITMAP || !source.data[0] || !source.data[1] ||
        source.nb_colors <= 0 || source.nb_colors > 256 ||
        source.w <= 0 || source.h <= 0 || source.linesize[0] < source.w)
        return false;
    target.x = source.x;
    target.y = source.y;
    target.width = source.w;
    target.height = source.h;
    target.forced = (source.flags & AV_SUBTITLE_FLAG_FORCED) != 0;
    std::array<std::uint32_t, 256> palette{};
    std::memcpy(palette.data(), source.data[1],
        static_cast<std::size_t>(source.nb_colors) * sizeof(palette[0]));
    return expandBitmapPalette(source.data[0],
        static_cast<std::size_t>(source.linesize[0]), palette.data(),
        static_cast<std::size_t>(source.nb_colors), target);
}

BitmapSubtitleDecodeResult decodeBitmapInput(
    const std::string& inputPath, int sourceSubtitleStreamIndex,
    const std::function<bool(BitmapSubtitleEvent&&)>& consume, bool sidecar)
{
    if (inputPath.empty() || sourceSubtitleStreamIndex < 0 || !consume)
        return failure("recording_bitmap_subtitle_invalid_request");

    const AVInputFormat* format = av_find_input_format(sidecar ? "matroska" : "concat");
    if (!format) return failure("recording_bitmap_subtitle_input_format_unavailable");
    AVFormatContext* rawInput = nullptr;
    AVDictionary* options = nullptr;
    if (!sidecar) av_dict_set(&options, "safe", "1", 0);
    const int opened = avformat_open_input(&rawInput, inputPath.c_str(), format, &options);
    av_dict_free(&options);
    std::unique_ptr<AVFormatContext, InputCloser> input(rawInput);
    if (opened < 0 || !input || avformat_find_stream_info(input.get(), nullptr) < 0)
        return failure("recording_bitmap_subtitle_input_failed");

    AVStream* selected = nullptr;
    int ordinal = 0;
    int videoWidth = 0;
    int videoHeight = 0;
    for (unsigned i = 0; i < input->nb_streams; ++i) {
        AVStream* stream = input->streams[i];
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && videoWidth == 0) {
            videoWidth = stream->codecpar->width;
            videoHeight = stream->codecpar->height;
        }
        if (stream->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE &&
            ordinal++ == sourceSubtitleStreamIndex)
            selected = stream;
    }
    if (sidecar && (videoWidth > 0 || ordinal != static_cast<int>(input->nb_streams)))
        return failure("recording_bitmap_subtitle_sidecar_not_subtitle_only");
    if (!selected || !bitmapCodec(selected->codecpar->codec_id))
        return failure("recording_bitmap_subtitle_stream_not_found");

    const AVCodec* decoder = avcodec_find_decoder(selected->codecpar->codec_id);
    if (!decoder) return failure("recording_bitmap_subtitle_decoder_unavailable");
    std::unique_ptr<AVCodecContext, CodecCloser> codec(avcodec_alloc_context3(decoder));
    if (!codec || avcodec_parameters_to_context(codec.get(), selected->codecpar) < 0)
        return failure("recording_bitmap_subtitle_decoder_init_failed");
    codec->pkt_timebase = selected->time_base;
    if (avcodec_open2(codec.get(), decoder, nullptr) < 0)
        return failure("recording_bitmap_subtitle_decoder_init_failed");

    std::unique_ptr<AVPacket, PacketCloser> packet(av_packet_alloc());
    if (!packet) return failure("recording_bitmap_subtitle_packet_alloc_failed");
    const AVRational milliseconds{1, 1000};
    // concat normalizes segment timestamps. Apply the same input origin
    // subtraction as FFmpeg's normal non-copyts playback.
    const std::int64_t originMs = sidecar || input->start_time == AV_NOPTS_VALUE ? 0 :
        av_rescale_q(input->start_time, AV_TIME_BASE_Q, milliseconds);
    int readResult = 0;
    while ((readResult = av_read_frame(input.get(), packet.get())) >= 0) {
        if (packet->stream_index != selected->index) {
            av_packet_unref(packet.get());
            continue;
        }
        const auto packetPts = packet->pts;
        SubtitleOwner subtitle;
        int got = 0;
        const int decoded = avcodec_decode_subtitle2(
            codec.get(), &subtitle.value, &got, packet.get());
        av_packet_unref(packet.get());
        if (decoded < 0) return failure("recording_bitmap_subtitle_decode_failed");
        if (!got) continue;
        const AVSubtitle& sub = subtitle.value;
        if (sub.pts == AV_NOPTS_VALUE && packetPts == AV_NOPTS_VALUE)
            return failure("recording_bitmap_subtitle_timestamp_unavailable");
        const auto ptsMs = sub.pts == AV_NOPTS_VALUE
            ? av_rescale_q(packetPts, selected->time_base, milliseconds)
            : av_rescale_q(sub.pts, AV_TIME_BASE_Q, milliseconds);

        BitmapSubtitleEvent event;
        event.startMs = ptsMs - originMs + sub.start_display_time;
        if (sub.end_display_time != std::numeric_limits<std::uint32_t>::max() &&
            sub.end_display_time > sub.start_display_time)
            event.endMs = ptsMs - originMs + sub.end_display_time;
        event.canvasWidth = codec->width > 0 ? codec->width : videoWidth;
        event.canvasHeight = codec->height > 0 ? codec->height : videoHeight;
        for (unsigned i = 0; i < sub.num_rects; ++i) {
            BitmapSubtitleRect rect;
            if (!sub.rects[i] || !copyRectangle(*sub.rects[i], rect))
                return failure("recording_bitmap_subtitle_rectangle_invalid");
            event.rectangles.push_back(std::move(rect));
        }
        if (!event.rectangles.empty() &&
            (event.canvasWidth <= 0 || event.canvasHeight <= 0))
            return failure("recording_bitmap_subtitle_canvas_unavailable");
        // Empty display sets are meaningful: they clear the previous bitmap.
        if (!consume(std::move(event))) return {false, true, {}};
    }
    if (readResult != AVERROR_EOF)
        return failure("recording_bitmap_subtitle_read_failed");
    return {true, false, {}};
}

} // namespace

BitmapSubtitleDecodeResult decodeRecordingBitmapSubtitles(
    const std::string& concatPath, int sourceSubtitleStreamIndex,
    const std::function<bool(BitmapSubtitleEvent&&)>& consume)
{
    return decodeBitmapInput(concatPath, sourceSubtitleStreamIndex, consume, false);
}

BitmapSubtitleDecodeResult decodeRecordingBitmapSubtitleSidecar(
    const std::string& path, int sourceSubtitleStreamIndex,
    const std::function<bool(BitmapSubtitleEvent&&)>& consume)
{
    return decodeBitmapInput(path, sourceSubtitleStreamIndex, consume, true);
}

bool encodeBitmapSubtitlePng(const BitmapSubtitleRect& rect, std::string& png)
{
    if (rect.width <= 0 || rect.height <= 0) return false;
    const auto width = static_cast<std::size_t>(rect.width);
    const auto height = static_cast<std::size_t>(rect.height);
    if (height > std::numeric_limits<std::size_t>::max() / 4 / width ||
        rect.rgba.size() != width * height * 4)
        return false;
    const AVCodec* encoder = avcodec_find_encoder(AV_CODEC_ID_PNG);
    if (!encoder) return false;
    std::unique_ptr<AVCodecContext, CodecCloser> codec(avcodec_alloc_context3(encoder));
    if (!codec) return false;
    codec->width = rect.width;
    codec->height = rect.height;
    codec->pix_fmt = AV_PIX_FMT_RGBA;
    codec->time_base = AVRational{1, 1000};
    if (avcodec_open2(codec.get(), encoder, nullptr) < 0) return false;
    struct FrameCloser {
        void operator()(AVFrame* frame) const { av_frame_free(&frame); }
    };
    std::unique_ptr<AVFrame, FrameCloser> frame(av_frame_alloc());
    std::unique_ptr<AVPacket, PacketCloser> packet(av_packet_alloc());
    if (!frame || !packet) return false;
    frame->format = codec->pix_fmt;
    frame->width = rect.width;
    frame->height = rect.height;
    frame->pts = 0;
    if (av_frame_get_buffer(frame.get(), 32) < 0) return false;
    for (std::size_t y = 0; y < height; ++y)
        std::memcpy(frame->data[0] + y * frame->linesize[0],
            rect.rgba.data() + y * width * 4, width * 4);
    if (avcodec_send_frame(codec.get(), frame.get()) < 0 ||
        avcodec_receive_packet(codec.get(), packet.get()) < 0 ||
        !packet->data || packet->size <= 0)
        return false;
    png.assign(reinterpret_cast<const char*>(packet->data),
        static_cast<std::size_t>(packet->size));
    return true;
}

} // namespace vdrsuite::media
