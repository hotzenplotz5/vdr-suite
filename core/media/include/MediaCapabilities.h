#pragma once

#include <string>
#include <vector>

enum class MediaResourceKind
{
    Recording,
    LiveChannel,
    GrowingRecording,
    Vod
};

enum class MediaDeliveryProtocol
{
    Progressive,
    Hls
};

enum class MediaContainer
{
    Unknown,
    MpegTs,
    Mp4,
    Fmp4,
    Matroska,
    WebM
};

enum class MediaCodec
{
    None,
    Unknown,
    H264,
    H265,
    Mpeg2Video,
    Aac,
    Ac3,
    Eac3,
    Dts,
    MpegAudio,
    Vp8,
    Vp9,
    Av1,
    Opus,
    Vorbis
};

enum class MediaSubtitleFormat
{
    Unknown,
    Dvb,
    Teletext,
    WebVtt,
    SubRip,
    Ass,
    MovText,
    Dvd,
    Pgs
};

enum class MediaAdaptationClass
{
    PassThrough,
    Remux,
    Transcode
};

enum class MediaTrackAction
{
    Copy,
    Transcode,
    Omit
};

enum class MediaTranscodeWorkload
{
    None,
    Standard,
    Deinterlace,
    UhdSource
};

enum class MediaVideoEncoderBackend
{
    SoftwareX264,
    Vaapi,
    Qsv,
    Nvenc
};

enum class MediaSoftwareEncoderPreset
{
    Superfast,
    Veryfast,
    Faster,
    Fast
};

struct MediaVideoStreamDescriptor
{
    MediaCodec codec = MediaCodec::Unknown;
    int width = 0;
    int height = 0;
    double framesPerSecond = 0.0;
    bool hdr = false;
    bool interlaced = false;
    // Probe evidence only; playback negotiation must not infer HDR support.
    std::string colorPrimaries;
    std::string colorTransfer;
    std::string colorSpace;
    std::string pixelFormat;
    std::string timeBase;
    long long bitRate = 0;
    // Source-side ffprobe evidence; absence is not a supported codec profile.
    std::string codecProfile;
    int bitDepth = 0;
    int codecLevel = 0;
};

struct MediaAudioStreamDescriptor
{
    MediaCodec codec = MediaCodec::Unknown;
    int channels = 0;
    std::string language;
    std::string label;
    std::string channelLayout;
    bool defaultTrack = false;
    bool original = false;
    bool commentary = false;
    bool descriptive = false;
    bool hearingImpaired = false;
};

struct MediaSubtitleStreamDescriptor
{
    MediaSubtitleFormat format = MediaSubtitleFormat::Unknown;
    std::string language;
    std::string label;
    std::string externalSourcePath;
    bool defaultTrack = false;
    bool forced = false;
    bool hearingImpaired = false;
    int externalSourceStreamIndex = -1;
};

struct MediaSourceDescriptor
{
    MediaResourceKind resourceKind = MediaResourceKind::Recording;
    MediaContainer container = MediaContainer::Unknown;
    std::vector<MediaVideoStreamDescriptor> videoStreams;
    std::vector<MediaAudioStreamDescriptor> audioStreams;
    std::vector<MediaSubtitleStreamDescriptor> subtitleStreams;
    bool seekable = false;
    bool growing = false;
};

struct ClientMediaCapabilities
{
    std::vector<MediaDeliveryProtocol> protocols;
    std::vector<MediaContainer> containers;
    std::vector<MediaCodec> videoCodecs;
    std::vector<MediaCodec> audioCodecs;
    bool supportsByteRanges = false;
    int maxVideoWidth = 0;
    int maxVideoHeight = 0;
    int maxAudioChannels = 0;
};

struct MediaPresentationProfile
{
    bool available = false;
    std::string profileId;
    MediaDeliveryProtocol protocol = MediaDeliveryProtocol::Progressive;
    MediaContainer container = MediaContainer::Unknown;
    MediaAdaptationClass adaptationClass = MediaAdaptationClass::PassThrough;
    MediaTrackAction videoAction = MediaTrackAction::Copy;
    MediaTrackAction audioAction = MediaTrackAction::Copy;
    int sourceVideoStreamIndex = -1;
    int sourceAudioStreamIndex = -1;
    MediaCodec targetVideoCodec = MediaCodec::None;
    MediaCodec targetAudioCodec = MediaCodec::None;
    int targetVideoWidth = 0;
    int targetVideoHeight = 0;
    bool deinterlaceVideo = false;
    MediaTranscodeWorkload videoTranscodeWorkload = MediaTranscodeWorkload::None;
    MediaVideoEncoderBackend videoEncoderBackend = MediaVideoEncoderBackend::SoftwareX264;
    MediaSoftwareEncoderPreset videoEncoderPreset = MediaSoftwareEncoderPreset::Veryfast;
    std::string videoHardwareDevice;
    bool videoEncoderPolicyResolved = false;
    int targetAudioChannels = 0;
    std::string reason;
};
