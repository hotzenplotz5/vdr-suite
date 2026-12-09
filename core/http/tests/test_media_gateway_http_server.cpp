#include "MediaGatewayHttpServer.h"

#include "Database.h"
#include "MediaAccessGrantAuthenticator.h"
#include "MediaHlsArtifactReader.h"
#include "MediaRouteLeaseRepository.h"
#include "MediaSessionIssuanceService.h"
#include "MediaSessionRepository.h"
#include "RecordingDirectSourceRegistry.h"
#include "RecordingSourceFingerprint.h"
#include "MediaFileSourceRegistry.h"
#include "MusicMediaSessionRuntime.h"

#include <cassert>
#include <chrono>
#include <cstddef>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <sys/stat.h>

namespace
{

class FallbackServer : public IHttpServer
{
public:
    HttpServerResponse handleRequest(const HttpServerRequest&) const override
    {
        HttpServerResponse response;
        response.statusCode = 418;
        response.body = "fallback";
        return response;
    }
};

class DeterministicEntropy
{
public:
    bool fill(unsigned char* output, std::size_t size)
    {
        if (output == nullptr || size == 0) return false;
        for (std::size_t index = 0; index < size; ++index) output[index] = next_++;
        return true;
    }
private:
    unsigned char next_ = 1;
};

std::chrono::system_clock::time_point futureClock()
{
    std::tm utc{};
    utc.tm_year = 130;
    utc.tm_mon = 0;
    utc.tm_mday = 1;
    return std::chrono::system_clock::from_time_t(timegm(&utc));
}

void writeFile(const std::filesystem::path& path, const std::string& value)
{
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(value.data(), static_cast<std::streamsize>(value.size()));
}

MediaSessionIssuanceRequest recordingRequest(const std::string& profile = "hls-fmp4")
{
    MediaSessionIssuanceRequest value;
    value.actorId = "actor-1";
    value.backendId = "default";
    value.resourceKind = "recording";
    value.resourceId = "42";
    value.presentationProfileId = profile;
    value.providerId = "local-vdr-recording";
    value.lifetimeSeconds = 21600;
    return value;
}

MediaSessionIssuanceRequest liveRequest()
{
    MediaSessionIssuanceRequest value;
    value.actorId = "actor-live";
    value.backendId = "default";
    value.resourceKind = "live-channel";
    value.resourceId = "S19.2E-1-1019-10301";
    value.presentationProfileId = "live-progressive-fmp4";
    value.providerId = "suitebridge-native-live";
    value.lifetimeSeconds = 21600;
    return value;
}

} // namespace

int main()
{
    Database database;
    assert(database.open(":memory:"));
    MediaSessionRepository sessionRepository(database);
    assert(sessionRepository.ensureSchema());
    MediaRouteLeaseRepository routeRepository(database);

    DeterministicEntropy entropy;
    MediaSessionIssuanceService issuer(
        sessionRepository,
        [&entropy](unsigned char* output, std::size_t size) {
            return entropy.fill(output, size);
        },
        [] { return futureClock(); });

    auto issued = issuer.issue(recordingRequest());
    assert(issued.issued);
    assert(sessionRepository.activateBundle(issued.session.sessionId));

    const auto root = std::filesystem::temp_directory_path() /
        "vdr-suite-media-gateway-http-test";
    const auto workspace = root / issued.session.workspaceId;
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(workspace);
    writeFile(workspace / "master.m3u8", "#EXTM3U\nsegment-000001.m4s\n");
    writeFile(workspace / "segment-000001.m4s", "media-bytes");

    const auto directDirectory = root / "direct.rec";
    std::filesystem::create_directories(directDirectory);
    const auto directFirst = directDirectory / "00001.ts";
    const auto directSecond = directDirectory / "00002.ts";
    writeFile(directFirst, "ABCDE");
    writeFile(directSecond, "FGHIJ");
    const std::vector<std::string> directSegments = {
        directFirst.string(), directSecond.string()};
    const RecordingSourceFingerprint directFingerprint =
        inspectRecordingSource(directDirectory.string(), directSegments);
    assert(directFingerprint.valid);

    auto directIssued = issuer.issue(recordingRequest("progressive-direct"));
    assert(directIssued.issued);
    RecordingDirectSourceRegistry directRegistry;
    RecordingDirectSourceRegistration directRegistration;
    directRegistration.recordingDirectory = directDirectory.string();
    directRegistration.segmentPaths = directSegments;
    directRegistration.sourceFingerprint = directFingerprint.value;
    directRegistration.readableBytes = directFingerprint.readableBytes;
    std::string directFailure;
    assert(directRegistry.registerCompleted(
        directIssued.session.sessionId,
        directRegistration,
        directFailure));
    assert(sessionRepository.activateBundle(directIssued.session.sessionId));

    MediaAccessGrantAuthenticator authenticator(sessionRepository, 300, 60);
    MediaHlsArtifactReader artifactReader(root.string());
    MediaFileSourceRegistry fileSources;
    bool publicAuthorized = true;
    MediaGatewayHttpServer gateway(
        std::make_unique<FallbackServer>(),
        authenticator,
        routeRepository,
        artifactReader,
        root.string(),
        &directRegistry,
        [&](const std::string& session,
            const std::string& actor,
            const std::string& backend,
            bool publicV1Path) {
            // Music Browser sessions have a registered source and exact owner.
            if(fileSources.lookup(session)) {
                const auto stored=sessionRepository.findSession(session);
                return publicAuthorized && publicV1Path && stored &&
                    stored->resourceKind=="music-track" && stored->actorId==actor &&
                    stored->backendId==backend;
            }
            // The direct-progression and live legacy sessions are unchanged.
            if (session != issued.session.sessionId)
                return !publicV1Path;
            return publicAuthorized && actor == "actor-1" &&
                backend == "default";
        }, &fileSources);

    const std::string prefix =
        "/api/media/sessions/" + issued.session.sessionId + "/hls/";

    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = "/api/not-media";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 418);
        assert(response.body == "fallback");
    }

    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = prefix + "master.m3u8";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
        assert(response.body.find("media_access_credential_required") != std::string::npos);
    }

    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = prefix + "master.m3u8";
        http.headers["Cookie"] =
            "other=x; vdr_suite_media=" + issued.session.accessCredential + "; theme=dark";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.headers.at("Content-Type") == "application/vnd.apple.mpegurl");
        assert(response.body == "#EXTM3U\nsegment-000001.m4s\n");
        assert(response.headers.at("Cross-Origin-Resource-Policy") == "same-origin");
        assert(response.streamBodyPath.empty());
    }

    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = prefix + "segment-000001.m4s";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.headers.at("Content-Type") == "video/iso.segment");
        assert(response.body == "media-bytes");
    }

    // Versioned media-plane path: the SAME per-request MediaAccessGrant
    // and active route lease must protect manifest and every segment.
    const std::string publicPrefix =
        "/api/v1/media/sessions/" + issued.session.sessionId + "/hls/";
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "master.m3u8";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "master.m3u8";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.body == "#EXTM3U\nsegment-000001.m4s\n");
        assert(response.headers.at("Cache-Control") == "no-store");
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "segment-000001.m4s";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.body == "media-bytes");
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "segment-000001.m4s";
        http.headers["Cookie"] =
            "vdr_suite_media=" + issued.session.accessCredential;
        assert(gateway.handleRequest(http).statusCode == 200);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "master.m3u8";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + directIssued.session.accessCredential;
        assert(gateway.handleRequest(http).statusCode == 401);
    }
    {
        HttpServerRequest http;
        http.method = "POST";
        http.path = publicPrefix + "master.m3u8";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        assert(gateway.handleRequest(http).statusCode == 405);
    }
    for (const std::string& invalidPath : {
        std::string("/api/v1/media/sessions/"),
        std::string("/api/v1/media/sessions/invalid/../../etc/passwd"),
        std::string("/api/v1/media/sessions?credential=forbidden"),
        std::string("/api/v1/media/sessions%2Fsession/hls/master.m3u8"),
        std::string("/api/v1/media/sessions-escape/"),
        publicPrefix + "master.m3u8?credential=forbidden",
        publicPrefix + "not-allowed.exe"
    }) {
        HttpServerRequest http;
        http.method = "GET";
        http.path = invalidPath;
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 404);
        assert(response.body.find("media_path_invalid") != std::string::npos);
        assert(response.body.find(root.string()) == std::string::npos);
    }

    // Bitmap assets share the existing recording media-plane authorization.
    const auto bitmapDir = workspace / "bitmap-subtitle-1";
    std::filesystem::create_directories(bitmapDir);
    writeFile(bitmapDir / "index",
        "VDRSUITE_BITMAP_SUBTITLE_INDEX_V1\nE 1000 * 1920 1080 1\n"
        "R 100 200 2 2 1 cue-0-0.png\nE 3000 * 1920 1080 0\n");
    const std::string bitmapBytes("\x89PNG\r\n\x1a\n", 8);
    writeFile(bitmapDir / "cue-0-0.png", bitmapBytes);
    const std::string bitmapPrefix = "/api/v1/media/sessions/" +
        issued.session.sessionId + "/recording/subtitles/subtitle-1/";
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = bitmapPrefix + "window-2000.json";
        assert(gateway.handleRequest(http).statusCode == 401);
        http.headers["Cookie"] = "vdr_suite_media=" + issued.session.accessCredential;
        const auto window = gateway.handleRequest(http);
        assert(window.statusCode == 200);
        assert(window.headers.at("Content-Type") == "application/json");
        assert(window.body.find("cue-0-0.png") != std::string::npos);
        http.path = bitmapPrefix + "cue-0-0.png";
        const auto png = gateway.handleRequest(http);
        assert(png.statusCode == 200);
        assert(png.headers.at("Content-Type") == "image/png");
        assert(png.body == bitmapBytes);
        publicAuthorized = false;
        assert(gateway.handleRequest(http).statusCode == 403);
        publicAuthorized = true;
        http.headers["Cookie"] = "vdr_suite_media=" + directIssued.session.accessCredential;
        assert(gateway.handleRequest(http).statusCode == 401);
        http.headers["Cookie"] = "vdr_suite_media=" + issued.session.accessCredential;
        http.path = bitmapPrefix + "../index";
        assert(gateway.handleRequest(http).statusCode == 404);
    }

    // After live device revocation, neither the Public-v1 nor the
    // equivalent legacy URL may serve the same Device-owned grant.
    publicAuthorized = false;
    for (const std::string& deniedPrefix : {
        publicPrefix,
        prefix
    }) {
        HttpServerRequest http;
        http.method = "GET";
        http.path = deniedPrefix + "master.m3u8";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        assert(gateway.handleRequest(http).statusCode == 403);
    }
    publicAuthorized = true;

    const std::string directPath =
        "/api/media/sessions/" + directIssued.session.sessionId +
        "/recording/stream.ts";
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Range"] = "bytes=0-4";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 400);
        assert(response.headers.at("Accept-Ranges") == "bytes");
        assert(response.body.find("media_byte_range_required") != std::string::npos);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=3-8";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 206);
        assert(response.headers.at("Content-Type") == "video/mp2t");
        assert(response.headers.at("Accept-Ranges") == "bytes");
        assert(response.headers.at("Content-Range") == "bytes 3-8/10");
        assert(response.body == "DEFGHI");
        assert(response.body.find(directDirectory.string()) == std::string::npos);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=-3";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 206);
        assert(response.headers.at("Content-Range") == "bytes 7-9/10");
        assert(response.body == "HIJ");
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=10-";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 416);
        assert(response.headers.at("Content-Range") == "bytes */10");
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=0-1,4-5";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 400);
        assert(response.body.find("media_byte_range_invalid") != std::string::npos);
    }

    writeFile(directSecond, "changed");
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=0-1";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 409);
        assert(response.body.find("recording_source_changed") != std::string::npos);
        assert(response.body.find(directDirectory.string()) == std::string::npos);
    }

    assert(sessionRepository.endBundle(directIssued.session.sessionId, "client_stop"));
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = directPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + directIssued.session.accessCredential;
        http.headers["Range"] = "bytes=0-1";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
        assert(response.body.find("media_access_inactive") != std::string::npos);
    }

    // Independent audio uses the same issued bundle and grant checks.
    auto musicRequest=recordingRequest("music-audio-direct");
    musicRequest.resourceKind="music-track"; musicRequest.providerId="local-vdr-music";
    auto music=issuer.issue(musicRequest);
    assert(music.issued);
    auto audioRoot=root/"music"; std::filesystem::create_directories(audioRoot/"album");
    std::string audio(2*MediaFileSource::ChunkBytes+11,'x');
    audio.replace(3,6,"abcdef");
    writeFile(audioRoot/"album"/"track.flac",audio);
    const auto deadline=MediaFileSource::Clock::now()+std::chrono::hours(1);
    auto source=MediaFileSource::openAudio(audioRoot.string(),"album/track.flac",deadline);
    assert(source && source->size()==audio.size());
    assert(!MediaFileSource::openAudio(audioRoot.string(),"../direct.rec/00001.ts",deadline));
    std::filesystem::create_symlink(audioRoot/"album"/"track.flac",audioRoot/"link.flac");
    assert(!MediaFileSource::openAudio(audioRoot.string(),"link.flac",deadline));
    std::filesystem::create_directory_symlink(audioRoot/"album",audioRoot/"linkdir");
    assert(!MediaFileSource::openAudio(audioRoot.string(),"linkdir/track.flac",deadline));
    assert(fileSources.registerSource(music.session.sessionId,source));
    assert(sessionRepository.activateBundle(music.session.sessionId));
    HttpServerRequest musicHttp;
    musicHttp.method="GET";
    musicHttp.path="/api/v1/media/sessions/"+music.session.sessionId+"/music/audio";
    assert(gateway.handleRequest(musicHttp).statusCode==401);
    musicHttp.headers["Cookie"]="vdr_suite_media="+directIssued.session.accessCredential;
    assert(gateway.handleRequest(musicHttp).statusCode==401);
    musicHttp.headers["Cookie"]="vdr_suite_media="+music.session.accessCredential;
    auto complete=gateway.handleRequest(musicHttp);
    assert(complete.statusCode==200 && complete.body.empty() && complete.streamBodyRead);
    assert(complete.headers.at("Content-Type")=="audio/flac");
    assert(complete.headers.at("Content-Length")==std::to_string(audio.size()));
    std::string received;
    for(;;) {
        auto bytes=complete.streamBodyRead();
        if(bytes.empty()) break;
        assert(bytes.size()<=MediaFileSource::ChunkBytes);
        received+=bytes;
    }
    assert(received==audio);
    musicHttp.headers["Range"]="bytes=3-8";
    auto partial=gateway.handleRequest(musicHttp);
    assert(partial.statusCode==206 && partial.headers.at("Content-Range")==
        "bytes 3-8/"+std::to_string(audio.size()));
    assert(partial.streamBodyRead()=="abcdef" && partial.streamBodyRead().empty());
    musicHttp.headers["Range"]="bytes=-3";
    auto suffix=gateway.handleRequest(musicHttp);
    assert(suffix.statusCode==206 && suffix.streamBodyRead()=="xxx");
    musicHttp.headers["Range"]="bytes="+std::to_string(audio.size())+"-";
    assert(gateway.handleRequest(musicHttp).statusCode==416);
    musicHttp.headers["Range"]="bytes=0-1,4-5";
    assert(gateway.handleRequest(musicHttp).statusCode==400);
    musicHttp.headers.erase("Range");
    auto inFlight=gateway.handleRequest(musicHttp);
    assert(inFlight.streamBodyRead().size()==MediaFileSource::ChunkBytes);
    fileSources.remove(music.session.sessionId);
    assert(inFlight.streamBodyRead().empty());
    assert(sessionRepository.endBundle(music.session.sessionId,"client_stop"));
    assert(gateway.handleRequest(musicHttp).statusCode==401);
    // File identity changes cannot redirect an existing opened session.
    auto changed=MediaFileSource::openAudio(audioRoot.string(),"album/track.flac",deadline);
    writeFile(audioRoot/"album"/"track.flac","changed");
    assert(changed && !changed->available() && changed->read(0,7).empty());

    // Real owner provisions a common MediaSession and binds only the
    // requested track. Another actor/backend cannot stop it.
    writeFile(audioRoot/"album"/"track.flac",audio);
    MusicMediaSessionRuntime musicRuntime(sessionRepository,issuer,fileSources);
    auto owner=musicRuntime.create("actor-1","default",17,audioRoot.string(),"album/track.flac");
    assert(owner.status==201 && owner.issuance.issued);
    const auto sessionId=owner.issuance.session.sessionId;
    auto stored=sessionRepository.findSession(sessionId);
    assert(stored && stored->resourceKind=="music-track" && stored->resourceId=="17");
    assert(musicRuntime.stop("other","default",sessionId)==MusicMediaSessionRuntime::Stop::NotFound);
    assert(musicRuntime.stop("actor-1","other",sessionId)==MusicMediaSessionRuntime::Stop::NotFound);
    musicHttp.path="/api/v1/media/sessions/"+sessionId+"/music/audio";
    musicHttp.headers["Cookie"]="vdr_suite_media="+owner.issuance.session.accessCredential;
    publicAuthorized=false;
    assert(gateway.handleRequest(musicHttp).statusCode==403);
    publicAuthorized=true;
    auto ownedResponse=gateway.handleRequest(musicHttp);
    assert(ownedResponse.statusCode==200 && ownedResponse.streamBodyRead);
    assert(ownedResponse.streamBodyRead().size()==MediaFileSource::ChunkBytes);
    assert(musicRuntime.stop("actor-1","default",sessionId)==MusicMediaSessionRuntime::Stop::Stopped);
    assert(ownedResponse.streamBodyRead().empty());
    assert(gateway.handleRequest(musicHttp).statusCode==401);
    auto concurrentA=musicRuntime.create("actor-1","default",17,audioRoot.string(),"album/track.flac");
    auto concurrentB=musicRuntime.create("actor-2","default",17,audioRoot.string(),"album/track.flac");
    assert(concurrentA.status==201 && concurrentB.status==201);
    assert(concurrentA.issuance.session.sessionId!=concurrentB.issuance.session.sessionId);
    assert(musicRuntime.stop("actor-1","default",concurrentA.issuance.session.sessionId)==MusicMediaSessionRuntime::Stop::Stopped);
    assert(fileSources.lookup(concurrentB.issuance.session.sessionId)->available());
    musicRuntime.revokeBackend("default");
    assert(!fileSources.lookup(concurrentB.issuance.session.sessionId));

    auto streamIssued = issuer.issue(recordingRequest("progressive-fmp4"));
    assert(streamIssued.issued);
    assert(sessionRepository.activateBundle(streamIssued.session.sessionId));
    const auto streamWorkspace = root / streamIssued.session.workspaceId;
    std::filesystem::create_directories(streamWorkspace);
    const auto recordingFifo = streamWorkspace / "recording.fmp4";
    assert(::mkfifo(recordingFifo.c_str(), 0600) == 0);
    const std::string recordingStreamPath =
        "/api/media/sessions/" + streamIssued.session.sessionId +
        "/recording/stream.mp4";

    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = recordingStreamPath;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = recordingStreamPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + streamIssued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.headers.at("Content-Type") == "video/mp4");
        assert(response.headers.at("Cache-Control") == "no-store");
        assert(response.headers.at("X-Accel-Buffering") == "no");
        assert(response.headers.find("Accept-Ranges") == response.headers.end());
        assert(response.headers.find("Content-Range") == response.headers.end());
        assert(response.headers.find("Content-Length") == response.headers.end());
        assert(response.body.empty());
        assert(response.streamBodyPath == recordingFifo.string());
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = recordingStreamPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + streamIssued.session.accessCredential;
        http.headers["Range"] = "bytes=0-1023";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.headers.find("Accept-Ranges") == response.headers.end());
        assert(response.headers.find("Content-Range") == response.headers.end());
        assert(response.streamBodyPath == recordingFifo.string());
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = recordingStreamPath + "?token=forbidden";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 418);
    }

    assert(sessionRepository.endBundle(streamIssued.session.sessionId, "client_stop"));
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = recordingStreamPath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + streamIssued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
        assert(response.body.find("media_access_inactive") != std::string::npos);
    }

    assert(sessionRepository.endBundle(issued.session.sessionId, "client_stop"));
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = publicPrefix + "master.m3u8";
        http.headers["X-VDR-Suite-Media-Authorization"] =
            "Bearer " + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
        assert(response.body.find("media_access_inactive") != std::string::npos);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = prefix + "master.m3u8";
        http.headers["Cookie"] =
            "vdr_suite_media=" + issued.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
        assert(response.body.find("media_access_inactive") != std::string::npos);
    }

    auto live = issuer.issue(liveRequest());
    assert(live.issued);
    assert(sessionRepository.activateBundle(live.session.sessionId));
    const auto liveWorkspace = root / live.session.workspaceId;
    std::filesystem::create_directories(liveWorkspace);
    const auto liveFifo = liveWorkspace / "live.fmp4";
    assert(::mkfifo(liveFifo.c_str(), 0600) == 0);

    const std::string livePath =
        "/api/media/sessions/" + live.session.sessionId + "/live/stream.mp4";
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = livePath;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 401);
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = livePath;
        http.headers["Cookie"] =
            "vdr_suite_media=" + live.session.accessCredential;
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 200);
        assert(response.headers.at("Content-Type") == "video/mp4");
        assert(response.headers.at("Cache-Control") == "no-store");
        assert(response.headers.at("X-Accel-Buffering") == "no");
        assert(response.body.empty());
        assert(response.streamBodyPath == liveFifo.string());
    }
    {
        HttpServerRequest http;
        http.method = "GET";
        http.path = livePath + "?token=forbidden";
        const auto response = gateway.handleRequest(http);
        assert(response.statusCode == 418);
    }

    assert(sessionRepository.endBundle(live.session.sessionId, "client_stop"));
    std::filesystem::remove_all(root);
    issued.session.clearSecret();
    directIssued.session.clearSecret();
    streamIssued.session.clearSecret();
    live.session.clearSecret();
    return 0;
}
