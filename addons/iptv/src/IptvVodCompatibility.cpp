// SPDX-License-Identifier: GPL-3.0-or-later
#include "IptvVodCompatibility.h"
#include "IptvVodHttpSource.h"
#include "MediaPresentationSelector.h"
#include "MediaProcessRunner.h"
#include "MediaAccessCredentialHttp.h"
#include "FfmpegLiveStreamCommandBuilder.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <sys/socket.h>
#include <thread>

namespace vdrsuite::iptv {
static MediaProcessCaptureResult probePrefix(const std::string& bytes,const FfprobeRecordingPlan& plan)
{
    if (bytes.empty()) return {};
    // Anonymous bounded storage: no provider URL, named cache or credentials.
    const int fd = ::memfd_create("iptv-vod-probe", MFD_CLOEXEC);
    if (fd < 0) return {};
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const auto written = ::write(fd, bytes.data() + offset, bytes.size() - offset);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) break;
        offset += static_cast<std::size_t>(written);
    }
    MediaProcessCaptureResult capture;
    if (offset == bytes.size() && ::lseek(fd, 0, SEEK_SET) == 0) {
        capture = MediaProcessRunner().runAndCapture(plan.argv,
            "/", std::chrono::seconds(5), 65536, {}, nullptr, {}, fd);
    }
    ::close(fd);
    return capture;
}
FfprobeRecordingResult probeVodEbml(const IptvVodHttpSource& source)
{
    const auto container = source.contentType() == "video/webm" ? MediaContainer::WebM :
        source.contentType() == "video/x-matroska" ? MediaContainer::Matroska : MediaContainer::Unknown;
    if(container==MediaContainer::Unknown)return {};
    const auto capture=probePrefix(source.readProbePrefix(),FfprobeRecordingSource().vodEbmlPlan());
    if(!capture.success||!source.available())return {};
    return FfprobeRecordingSource().parseVodEbml(capture.output,container);
}
std::string peekFiniteVodPrefix(const IptvLiveHttpInput& input,int fd)
{
    if(fd<0)return {};
    constexpr std::size_t limit=256*1024;
    std::string prefix(limit,'\0');
    std::size_t count=0;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    auto changed=std::chrono::steady_clock::now();
    while(std::chrono::steady_clock::now()<deadline){
        if(!input.failureReason().empty())return {};
        const auto n=::recv(fd,prefix.data(),prefix.size(),MSG_PEEK|MSG_DONTWAIT);
        if(n<0&&errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return {};
        if(n>0&&static_cast<std::size_t>(n)!=count){
            count=static_cast<std::size_t>(n);changed=std::chrono::steady_clock::now();
        }
        if(count==limit||input.finiteVodSelectionComplete()||
            (count>=16384&&std::chrono::steady_clock::now()-changed>=std::chrono::milliseconds(150)))break;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    const auto info=input.finiteVodInfo();
    if(!info||!count||!input.failureReason().empty())return {};
    prefix.resize(info->fragmentedMp4?count:count-count%188);
    return prefix;
}

std::optional<std::uint64_t> probeVodHlsBoundary(const std::string& bytes,bool fragmentedMp4)
{
    const auto capture=probePrefix(bytes,FfprobeRecordingSource().vodHlsBoundaryPlan(fragmentedMp4));
    if(!capture.success)return {};
    return FfprobeRecordingSource().parseVodHlsBoundary(capture.output);
}

std::optional<std::uint64_t> verifyVodHlsBoundary(const IptvFiniteVodInfo& reference,
    const IptvFiniteVodInfo& selected,std::uint64_t referencePts,std::uint64_t selectedPts)
{
    if(!reference.independentSegments||!selected.independentSegments||
        !reference.manifestFingerprint||reference.manifestFingerprint!=selected.manifestFingerprint||
        reference.firstMediaSequence!=selected.firstMediaSequence||
        reference.fragmentedMp4!=selected.fragmentedMp4||
        reference.segmentCount!=selected.segmentCount||
        !reference.declaredDurationMicroseconds||
        reference.declaredDurationMicroseconds!=selected.declaredDurationMicroseconds||
        reference.selectedMediaSequence!=reference.firstMediaSequence||reference.selectedStartMicroseconds!=0||
        selected.selectedMediaSequence<reference.firstMediaSequence||
        selected.selectedMediaSequence-reference.firstMediaSequence>=reference.segmentCount||
        selected.selectedStartMicroseconds>=*reference.declaredDurationMicroseconds||
        selectedPts<referencePts)return {};
    const auto relative=selectedPts-referencePts;
    const auto declared=selected.selectedStartMicroseconds;
    const auto error=relative>declared?relative-declared:declared-relative;
    if(error>1000)return {};
    return relative;
}

FfprobeRecordingResult probeVodHlsPrefix(const std::string& bytes,bool fragmentedMp4)
{
    const auto capture=probePrefix(bytes,FfprobeRecordingSource().vodHlsPlan(fragmentedMp4));
    if(!capture.success)return {};
    return FfprobeRecordingSource().parseVodHls(capture.output,fragmentedMp4);
}
MediaPresentationProfile selectVodHlsProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client,const MediaTranscodePolicy& policy)
{
    const auto& source=probe.source;
    if(!probe.valid||source.resourceKind!=MediaResourceKind::Vod||source.videoStreams.size()!=1||
        source.audioStreams.size()>1||source.videoStreams.front().width<=0||
        source.videoStreams.front().height<=0||
        (!source.audioStreams.empty()&&source.audioStreams.front().channels<=0))return {};
    return policy.apply(MediaPresentationSelector().select(source,client,-1,false));
}

MediaPresentationProfile selectVodEbmlProfile(const FfprobeRecordingResult& probe,
    const ClientMediaCapabilities& client, const MediaTranscodePolicy& policy)
{
    const auto& source = probe.source;
    if (!probe.valid || source.resourceKind != MediaResourceKind::Vod ||
        (source.container != MediaContainer::Matroska && source.container != MediaContainer::WebM) ||
        source.videoStreams.empty()) return {};
    // Direct bytes cannot select tracks: only claim a single video and at
    // most one audio track here. Unknown dimensions are not positive evidence.
    const auto direct = MediaPresentationSelector().select(source, client);
    if (direct.available && direct.adaptationClass == MediaAdaptationClass::PassThrough &&
        source.videoStreams.size() == 1 && source.audioStreams.size() <= 1 &&
        source.videoStreams.front().width > 0 && source.videoStreams.front().height > 0 &&
        (source.audioStreams.empty() || source.audioStreams.front().channels > 0))
        return direct;

    // The existing EBML worker emits only progressive H264/AAC fMP4.
    // Do not assume codecs supported in WebM can also be emitted by it.
    auto compatible = client;
    compatible.protocols.erase(std::remove(compatible.protocols.begin(), compatible.protocols.end(),
        MediaDeliveryProtocol::Hls), compatible.protocols.end());
    compatible.containers.erase(std::remove_if(compatible.containers.begin(), compatible.containers.end(),
        [](auto c){return c != MediaContainer::Fmp4;}), compatible.containers.end());
    compatible.videoCodecs.erase(std::remove_if(compatible.videoCodecs.begin(), compatible.videoCodecs.end(),
        [](auto c){return c != MediaCodec::H264;}), compatible.videoCodecs.end());
    compatible.audioCodecs.erase(std::remove_if(compatible.audioCodecs.begin(), compatible.audioCodecs.end(),
        [](auto c){return c != MediaCodec::Aac;}), compatible.audioCodecs.end());
    return policy.apply(MediaPresentationSelector().select(source, compatible));
}

static int openVodSeekInput(const IssuedMediaSession& session, int localMediaPort,
    std::uint64_t positionMs)
{
    // Match the existing issuer's opaque id and URL-safe secret alphabet.
    // This is script syntax validation, not a second authorization decision.
    const auto identifier = [](const std::string& value, const char* prefix) {
        return value.size() == 35 && value.compare(0, 3, prefix) == 0 &&
            std::all_of(value.begin()+3, value.end(), [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
    };
    const auto& credential = session.accessCredential;
    if (localMediaPort <= 0 || localMediaPort > 65535 ||
        !identifier(session.sessionId, "ms_") || !identifier(session.grantId, "mg_") ||
        credential.size() != 79 || credential.compare(0, 35, session.grantId) != 0 ||
        credential[35] != '.' ||
        !std::all_of(credential.begin()+36, credential.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_';
        })) return -1;

    const auto fraction = std::to_string(1000 + positionMs % 1000).substr(1);
    std::string script = "ffconcat version 1.0\nfile 'http://127.0.0.1:" +
        std::to_string(localMediaPort) + "/api/v1/media/sessions/" + session.sessionId +
        "/vod/video'\ninpoint " + std::to_string(positionMs / 1000) + "." + fraction +
        "\noption headers '" + MediaAccessCredentialHttp::AuthorizationHeader + ": Bearer ";
    script += credential;
    script += "'\noption http_proxy none\noption max_redirects 0\noption seekable 1\n"
        "option icy 0\noption rw_timeout 5000000\n"
        "option format_whitelist matroska,webm\noption protocol_whitelist http,tcp\n";

    // One small fixed script fits in a pipe, with no named credential file
    // and no credential in argv or an environment variable.
    int descriptors[2] = {-1, -1};
    const bool opened = ::pipe2(descriptors, O_CLOEXEC) == 0;
    std::size_t offset = 0;
    if (opened) {
        while (offset < script.size()) {
            const auto count = ::write(descriptors[1], script.data()+offset, script.size()-offset);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) break;
            offset += static_cast<std::size_t>(count);
        }
        ::close(descriptors[1]);
    }
    const bool complete = opened && offset == script.size();
    volatile char* bytes = script.data();
    for (std::size_t i = 0; i < script.size(); ++i) bytes[i] = 0;
    if (!complete) {
        if (opened) ::close(descriptors[0]);
        return -1;
    }
    return descriptors[0];
}

pid_t startVodSeekWorker(const IssuedMediaSession& session, int localMediaPort,
    std::uint64_t positionMs, const MediaPresentationProfile& profile,
    const std::string& workingDirectory, const std::string& outputPath,
    const std::string& logPath, bool trimPreroll, std::optional<std::int64_t> copyTimestampOffsetSeconds)
{
    const auto plan = FfmpegLiveStreamCommandBuilder().buildInheritedMatroskaSeek(profile,outputPath,trimPreroll,copyTimestampOffsetSeconds);
    if (!plan.valid) return -1;
    const int fd = openVodSeekInput(session,localMediaPort,positionMs);
    if (fd < 0) return -1;
    const auto child = MediaProcessRunner().spawnLogged(plan.argv,workingDirectory,logPath,fd,
        MediaProcessEnvironment::WithoutFfmpegReport);
    ::close(fd);
    return child;
}
}
