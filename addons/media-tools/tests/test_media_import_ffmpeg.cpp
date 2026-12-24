#include "MediaImportDecisionMarker.h"
#include "MediaImport.h"
#include "MediaImportRecordingEvidence.h"
#include "MediaCheck.h"
#include "MediaShrink.h"

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace vdrsuite::mediatools;

namespace {
struct Fixture {
    fs::path root, input, video, source;
    Fixture() {
        const char* tmp = std::getenv("TMPDIR");
        const fs::path parent = tmp && *tmp ? tmp : "/tmp";
        std::string pattern = (parent / "suite-real-ffmpeg-XXXXXX").string();
        std::vector<char> buffer(pattern.begin(), pattern.end());
        buffer.push_back('\0');
        char* created = ::mkdtemp(buffer.data());
        if (!created) throw std::runtime_error("mkdtemp failed");
        root = created;
        input = root / "source";
        video = root / "video";
        fs::create_directory(input);
        fs::create_directory(video);
        source = input / "RealSample.mp4";
    }
    ~Fixture() {
        std::error_code error;
        fs::remove_all(root, error);
    }
};

struct NativeFfmpegWithSyntheticVdrIndex final : ProcessRunner {
    NativeProcessRunner tools{std::chrono::seconds(90)};
    int indexRequests = 0;
    ProcessResult run(const std::vector<std::string>& command, bool capture) override {
        assert(!command.empty());
        if (command[0] != "/usr/bin/vdr") {
            const auto result = tools.run(command, capture);
            if (command[0] == "/usr/bin/ffprobe" &&
                std::find(command.begin(), command.end(), "s") != command.end())
                std::cout << "BITMAP_FIXTURE_PROBE=" << std::filesystem::path(command.back()).filename()
                          << " exit=" << result.exitCode << "\n" << result.output << std::flush;
            if (result.exitCode != 0 && command[0] == "/usr/bin/ffmpeg") {
                // Test fixture only: re-run failed FFmpeg against our own
                // disposable file, printing bounded diagnostic stderr.
                const pid_t pid = ::fork();
                if (pid == 0) {
                    ::alarm(15);
                    ::dup2(STDOUT_FILENO, STDERR_FILENO);
                    std::vector<char*> argv;
                    for (const auto& arg : command)
                        argv.push_back(const_cast<char*>(arg.c_str()));
                    argv.push_back(nullptr);
                    ::execv(argv[0], argv.data());
                    _exit(127);
                }
                if (pid > 0) {
                    int status = 0;
                    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
                }
            }
            return result;
        }
        ++indexRequests;
        if (capture || command.size() != 2 ||
            command[1].rfind("--genindex=", 0) != 0)
            throw std::runtime_error("invalid simulated VDR invocation");
        const fs::path recording(command[1].substr(11));
        if (!recording.is_absolute() || recording.extension() != ".rec" ||
            !fs::is_regular_file(recording / "00001.ts") ||
            !fs::is_regular_file(recording / "info"))
            throw std::runtime_error("VDR recording structure invalid");
        const char* realVdr = std::getenv("MEDIA_TOOLS_TEST_REAL_VDR");
        if (realVdr && std::string(realVdr) == "1") {
            const auto result = tools.run(command, capture);
            if (result.exitCode != 0) {
                std::cerr << "REAL_VDR_INDEX=FAILED exit="
                          << result.exitCode << " retry_diagnostic=START\n";
                // CI fixture only: re-run with native stderr attached to
                // Actions console. No shell or access to installed recordings.
                const pid_t pid = ::fork();
                if (pid == 0) {
                    ::alarm(15);
                    ::dup2(STDOUT_FILENO, STDERR_FILENO);
                    std::vector<char*> argv;
                    for (const auto& arg : command)
                        argv.push_back(const_cast<char*>(arg.c_str()));
                    argv.push_back(nullptr);
                    ::execv(argv[0], argv.data());
                    _exit(127);
                }
                if (pid > 0) {
                    int status = 0;
                    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
                }
            }
            return result;
        }
        // Synthetic fallback must never count as actual VDR index proof.
        std::ofstream index(recording / "index", std::ios::binary);
        index << "TEST_ONLY_SYNTHETIC_INDEX";
        if (!index) throw std::runtime_error("index fixture creation failed");
        return {0, ""};
    }
};
}

int main(int argc, char** argv) {
    const bool bitmapOnly = argc == 2 && std::string(argv[1]) == "--bitmap-only";
    assert(argc == 1 || bitmapOnly);
    Fixture fixture;
    NativeFfmpegWithSyntheticVdrIndex runner;
    const auto generated = runner.tools.run({
        "/usr/bin/ffmpeg", "-nostdin", "-hide_banner", "-v", "error",
        "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=25",
        "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
        "-t", "6", "-c:v", "libx264", "-preset", "ultrafast",
        "-g", "25", "-keyint_min", "25",
        "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "96k",
        "-y", fixture.source.string()
    }, false);
    if (generated.exitCode != 0 || !fs::exists(fixture.source))
        throw std::runtime_error("real FFmpeg source generation failed");
    const auto originalBytes = fs::file_size(fixture.source);
    if (originalBytes == 0)
        throw std::runtime_error("real source unexpectedly empty");

    const auto plan = inspectImport({fixture.input, fixture.video, fixture.source});
    const auto recording = executeRemuxImport(
        plan, runner, [](const ImportPlan&) {});
    assert(runner.indexRequests == 1 && recording.extension() == ".rec");
    assert(fs::is_regular_file(recording / "index") &&
           fs::file_size(recording / "index") > 0);
    assert(fs::file_size(fixture.source) == originalBytes);
    assert(fs::is_regular_file(recording / "00001.ts"));
    const auto report = checkRecordingTransportStream(
        fixture.video, recording.lexically_relative(fixture.video));
    assert(report.segments == 1 && report.packets > 0);
    assert(report.syncErrors == 0 && report.transportErrors == 0);
    assert(report.trailingBytes == 0);
    assert(report.status() != "errors");

    // Original, tiny, synthetic PGS display and clear; no commercial media.
    const std::string hex =
        "504700015f9000015f90160013078004381000008000000100000040006400c8"
        "504700015f9000015f9017000a0100006400c800020002"
        "504700015f9000015f9014000c0000001080800001eb8080ff"
        "504700015f9000015f90150013000000c000200020101000001010000"
        "504700015f9000015f90800000"
        "504700041eb000041eb016000b0780043810000100000000"
        "504700041eb000041eb0800000";
    const auto sup = fixture.root / "fixture.sup";
    {
        std::ofstream output(sup, std::ios::binary);
        for (std::size_t i = 0; i < hex.size(); i += 2)
            output.put(static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16)));
        assert(output.good());
    }
    // Deterministic 741-byte subtitle-only Matroska fixture. Generated from
    // the synthetic PGS rectangle above with FFmpeg 7.1.5 dvdsub, then
    // stream-copied to Matroska. FFmpeg 8.0.1's PGS -> DVD encoder fixture
    // can produce an empty stream; do not make an import test depend on it.
    // Contains one DVD bitmap packet at 0 ms, duration 2000 ms.
    const std::string dvdHex =
        "1a45dfa3a34286810142f7810142f2810442f381084282886d6174726f736b61"
        "42878104428581021853806701000000000002b1114d9b74c0bf84829c61104d"
        "bb8b53ab841549a96653ac81a14dbb8b53ab841654ae6b53ac81ef4dbb8c53ab"
        "841254c36753ac8201cc4dbb8c53ab841c53bb6b53ac820291ec010000000000"
        "0053000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000001549a966c9bf844dbfe39b"
        "2ad7b1830f42404d808c4c61766636312e372e31303357418c4c61766636312e"
        "372e31303373a490db099fc105d01839a1fcf09bd5bdfc47448988409f400000"
        "0000001654ae6b40d7bf842805318dae01000000000000c8d7810173c588ca4a"
        "b3dcae03db089c810022b59c83756e648881008688535f564f42535542838111"
        "55ee810063a2409873697a653a203139323078313038300a70616c657474653a"
        "203030303030302c203030303066662c203030666630302c206666303030302c"
        "206666666630302c206666303066662c203030666666662c206666666666662c"
        "203830383030302c203830383066662c203830303038302c203830666638302c"
        "203030383038302c206666383038302c203535353535352c206161616161610a"
        "1254c3674081bf84a01eaa1d73739f63c08067c89945a387454e434f44455244"
        "878c4c61766636312e372e3130337373d663c08b63c588ca4ab3dcae03db0867"
        "c8a145a387454e434f4445524487944c61766336312e31392e31303120647664"
        "73756267c8a145a3884455524154494f4e44879330303a30303a30322e303030"
        "303030303030001f43b675b9bf84ac8207ede78100a0aea1a881000000002400"
        "0690900000001e0300700400f0050640650c80c9060004000500ff00af001e02"
        "ff9b8207d01c53bb6b9bbf84f1d009febb93b38100b78ef78101f1820253f081"
        "09b28207d0";
    const auto dvd = fixture.root / "dvd.mks";
    {
        std::ofstream output(dvd, std::ios::binary);
        for (std::size_t i = 0; i < dvdHex.size(); i += 2)
            output.put(static_cast<char>(std::stoi(dvdHex.substr(i, 2), nullptr, 16)));
        assert(output.good());
    }
    assert(fs::file_size(dvd) == 741);
    const auto bitmapSource = fixture.input / "BitmapSample.mkv";
    const auto bitmapCreated = runner.tools.run({
        "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-y",
        "-i", fixture.source.string(), "-itsoffset", "2", "-i", sup.string(),
        "-itsoffset", "3", "-i", dvd.string(),
        "-map", "0:v", "-map", "0:a", "-map", "1:s", "-map", "2:s", "-c", "copy",
        "-metadata:s:s:0", "language=deu", "-metadata:s:s:0", "title=Deutsch Forced",
        "-disposition:s:0", "forced", "-metadata:s:s:1", "language=eng",
        "-disposition:s:1", "default", bitmapSource.string()
    }, false);
    assert(bitmapCreated.exitCode == 0);
    // Prove the generated input is populated before blaming the importer.
    const auto sourcePacketInventory = [&](const fs::path& file) {
        const auto result = runner.tools.run({
            "/usr/bin/ffprobe", "-v", "error", "-select_streams", "s",
            "-count_packets", "-show_entries", "stream=index,codec_name,nb_read_packets",
            "-of", "compact=p=0:nk=0", file.string()
        }, true);
        std::cout << "BITMAP_INPUT_PACKETS=" << file.filename() << "\n"
                  << result.output << std::flush;
        assert(result.exitCode == 0 && !result.output.empty());
        assert(result.output.find("nb_read_packets=N/A") == std::string::npos);
    };
    sourcePacketInventory(dvd);
    sourcePacketInventory(bitmapSource);
    const auto bitmapBytes = fs::file_size(bitmapSource);
    const auto bitmapRecording = executeRemuxImport(
        inspectImport({fixture.input, fixture.video, bitmapSource}),
        runner, [](const ImportPlan&) {});
    const auto bitmapSidecar = bitmapRecording / "subtitles.bitmap.mks";
    assert(fs::is_regular_file(bitmapSidecar) &&
           fs::is_regular_file(bitmapRecording / "00001.ts") &&
           fs::is_regular_file(bitmapRecording / "index") &&
           fs::file_size(bitmapSource) == bitmapBytes);
    for (const std::string track : {"s:0", "s:1"}) {
        const auto packetProbe = [&](const fs::path& file) {
            return runner.tools.run({
                "/usr/bin/ffprobe", "-v", "error", "-select_streams", track,
                "-show_entries", "packet=pts_time,duration_time,data_hash",
                "-show_data_hash", "sha256", "-of", "compact=p=0:nk=0", file.string()
            }, true);
        };
        const auto before = packetProbe(bitmapSource);
        const auto after = packetProbe(bitmapSidecar);
        assert(before.exitCode == 0 && after.exitCode == 0 &&
               !before.output.empty() && before.output == after.output);
    }
    const auto metadata = runner.tools.run({
        "/usr/bin/ffprobe", "-v", "error", "-select_streams", "s:0",
        "-show_entries", "stream_tags=title,language:stream_disposition=forced",
        "-of", "default=nw=1", bitmapSidecar.string()
    }, true);
    assert(metadata.exitCode == 0 &&
           metadata.output.find("Deutsch Forced") != std::string::npos &&
           metadata.output.find("language=deu") != std::string::npos &&
           metadata.output.find("forced=1") != std::string::npos);
    // The same Matroska content under a foreign extension keeps its bitmap
    // tracks, is never executed, and can be cleaned up as a duplicate.
    {
        const auto disguised = fixture.input / "Disguised Film.php";
        fs::copy_file(bitmapSource, disguised);
        const auto recording = executeRemuxImport(
            inspectImport({fixture.input, fixture.video, disguised}),
            runner, [](const ImportPlan&) {});
        assert(fs::is_regular_file(recording / "00001.ts") &&
               fs::is_regular_file(recording / "subtitles.bitmap.mks") &&
               fs::is_regular_file(recording / "index") &&
               fs::is_regular_file(recording / "info"));
        for (const auto& entry : fs::directory_iterator(recording))
            assert(entry.path().extension() != ".php");
        const auto plan = inspectImportPreview(
            {fixture.input, fixture.video, disguised});
        assert(confirmedMediaImportDuplicate(plan));
        // The duplicate marker precedes deletion, exactly as in production.
        const auto marked = fixture.input / "Disguised Film.duplicate.php";
        fs::rename(disguised, marked);
        LocalMediaImportSource source{fixture.input, fixture.video, marked};
        source.sourceDevice = plan.sourceDevice;
        source.sourceInode = plan.sourceInode;
        source.sourceBytes = plan.sourceBytes;
        source.sourceMtimeSeconds = plan.sourceMtimeSeconds;
        source.sourceMtimeNanoseconds = plan.sourceMtimeNanoseconds;
        const auto evidence = mediaImportSourceEvidence(
            marked, plan.sourceDevice, plan.sourceInode, plan.sourceBytes,
            plan.sourceMtimeSeconds, plan.sourceMtimeNanoseconds);
        assert(cleanupConfirmedDuplicateSource(source, evidence) ==
               MediaImportCleanupOutcome::removed);
        assert(!fs::exists(marked) && fs::exists(recording / "00001.ts"));
    }

    // Dozens of text subtitle tracks must not overflow the inventory probe.
    {
        const auto srt = fixture.root / "many.srt";
        std::ofstream(srt) << "1\n00:00:00,100 --> 00:00:00,900\nhi\n";
        const auto many = fixture.input / "Many Subtitles.mkv";
        std::vector<std::string> mux{"/usr/bin/ffmpeg", "-nostdin", "-v",
            "error", "-i", fixture.source.string(), "-i", srt.string(),
            "-map", "0"};
        for (int i = 0; i < 50; ++i) mux.insert(mux.end(), {"-map", "1"});
        mux.insert(mux.end(), {"-c", "copy", "-c:s", "srt"});
        for (int i = 0; i < 50; ++i)
            mux.insert(mux.end(), {"-metadata:s:s:" + std::to_string(i),
                "language=ger"});
        mux.insert(mux.end(), {"-y", many.string()});
        assert(runner.tools.run(mux, false).exitCode == 0);
        const auto recording = executeRemuxImport(
            inspectImport({fixture.input, fixture.video, many}),
            runner, [](const ImportPlan&) {});
        assert(fs::is_regular_file(recording / "00001.ts"));
    }

    std::cout << "MEDIA_IMPORT_BITMAP_SUBTITLES=PASS codecs=PGS,DVD packets_and_timestamps_preserved=YES\n";

    if (bitmapOnly) return 0;

    // Exercise the same real FFmpeg/FFprobe and real or simulated VDR index
    // against the committed disposable .rec. The original MUST remain intact.
    const auto originalRecordingSize = fs::file_size(recording / "00001.ts");
    const auto originalIndexSize = fs::file_size(recording / "index");
    const auto shrinkPlan = inspectShrink(
        fixture.video, recording.lexically_relative(fixture.video));
    const auto candidate = stageShrink(shrinkPlan, runner);
    assert(candidate.extension() == ".rec");
    assert(fs::is_regular_file(candidate / "index"));
    assert(fs::is_regular_file(candidate / "00001.ts"));
    assert(fs::file_size(candidate / "00001.ts") < originalRecordingSize);
    assert(fs::file_size(recording / "00001.ts") == originalRecordingSize);
    assert(fs::file_size(recording / "index") == originalIndexSize);
    const auto published = publishShrinkCandidate(
        shrinkPlan, candidate, runner);
    assert(published.extension() == ".rec");
    assert(fs::exists(published / "00001.ts") &&
           fs::exists(recording / "00001.ts"));
    const auto shrinkingResult = checkRecordingTransportStream(
        fixture.video, published.lexically_relative(fixture.video));
    assert(shrinkingResult.segments == 1 &&
           shrinkingResult.packets > 0 &&
           shrinkingResult.syncErrors == 0 &&
           shrinkingResult.transportErrors == 0);
    // A separate unsupported VP9/Opus source must be transcoded through
    // the same real importer into VDR-readable H.264/AAC without deletion.
    const fs::path legacySource = fixture.input / "LegacyCodec.webm";
    const auto generatedLegacy = runner.tools.run({
        "/usr/bin/ffmpeg", "-nostdin", "-hide_banner", "-v", "error",
        "-f", "lavfi", "-i", "testsrc2=size=160x90:rate=25",
        "-f", "lavfi", "-i", "sine=frequency=660:sample_rate=48000",
        "-t", "6", "-c:v", "libvpx-vp9", "-deadline", "realtime",
        "-cpu-used", "8", "-b:v", "350k", "-c:a", "libopus",
        "-b:a", "64k", "-y", legacySource.string()
    }, false);
    assert(generatedLegacy.exitCode == 0 && fs::is_regular_file(legacySource));
    const auto legacyLength = fs::file_size(legacySource);
    const auto legacyPlan = inspectImport({
        fixture.input, fixture.video, legacySource
    });
    // Codec preview is read-only; a stock Agent request cannot authorize
    // this VP9/Opus video transcode. The source must remain untouched.
    assert(probeImportVideoCodec(legacyPlan, runner.tools) == "vp9");
    assert(importVideoNeedsReencode("vp9"));
    bool blockedWithoutApproval = false;
    try {
        (void)executeRemuxImport(legacyPlan, runner,
                                [](const ImportPlan&) {});
    } catch (const std::exception&) {
        blockedWithoutApproval = true;
    }
    assert(blockedWithoutApproval && fs::file_size(legacySource) == legacyLength);
    const auto converted = executeRemuxImport(
        legacyPlan, runner, [](const ImportPlan&) {}, true);
    assert(fs::exists(converted / "index") &&
           fs::exists(converted / "00001.ts") &&
           fs::file_size(legacySource) == legacyLength);
    const auto convertedCodec = runner.tools.run({
        "/usr/bin/ffprobe", "-v", "error", "-select_streams", "v:0",
        "-show_entries", "stream=codec_name",
        "-of", "default=nw=1:nk=1",
        (converted / "00001.ts").string()
    }, true);
    assert(convertedCodec.exitCode == 0 &&
           parseProbedVideoCodec(convertedCodec.output) == "h264");
    const auto convertedAudio = runner.tools.run({
        "/usr/bin/ffprobe", "-v", "error", "-select_streams", "a:0",
        "-show_entries", "stream=codec_name",
        "-of", "default=nw=1:nk=1",
        (converted / "00001.ts").string()
    }, true);
    assert(convertedAudio.exitCode == 0 &&
           parseProbedVideoCodec(convertedAudio.output) == "aac");
    const auto convertedCheck = checkRecordingTransportStream(
        fixture.video, converted.lexically_relative(fixture.video));
    assert(convertedCheck.segments == 1 && convertedCheck.packets > 0 &&
           convertedCheck.syncErrors == 0 &&
           convertedCheck.transportErrors == 0);
    std::cout << "MEDIA_IMPORT_REAL_CODEC_FALLBACK=PASS"
              << " video=h264 audio=aac source_preserved=YES\n";

    // A subtitle event after the last video frame lengthens only the source
    // container. The complete recording must still be published, and the
    // recovery proof must distinguish published from unpublished sources.
    const auto srt = fixture.root / "late.srt";
    std::ofstream(srt) << "1\n00:00:20,000 --> 00:00:21,000\nlate\n";
    const auto lateSource = fixture.input / "LateSubtitle.mkv";
    const auto lateMux = runner.tools.run({
        "/usr/bin/ffmpeg", "-nostdin", "-v", "error",
        "-i", fixture.source.string(), "-i", srt.string(),
        "-map", "0", "-map", "1", "-c", "copy", "-c:s", "srt",
        "-y", lateSource.string()}, false);
    assert(lateMux.exitCode == 0);
    const ImportRequest lateRequest{fixture.input, fixture.video, lateSource};
    assert(mediaImportProvablyUnpublished(lateRequest));
    // Same source ID, same actual archive, regardless of Agent generation.
    const auto expected = inspectImportPreview(lateRequest);
    const auto archiveIdentity = mediaImportArchiveIdentity(fixture.video);
    const auto archiveProof = mediaImportArchiveProof(archiveIdentity);
    assert(validMediaImportArchiveProof(archiveProof));
    assert(mediaImportUnpublishedArchiveIdentities({lateRequest}, {expected}) ==
           std::vector<std::string>{archiveIdentity});
    const auto differentArchive = fixture.root / "different-video";
    fs::create_directory(differentArchive);
    std::ofstream(differentArchive / ".vdr-suite-media-import.lock");
    const auto otherProof = mediaImportUnpublishedArchiveIdentities(
        {{fixture.input, differentArchive, lateSource}}, {expected});
    assert(!otherProof[0].empty() && mediaImportArchiveProof(otherProof[0]) != archiveProof);
    fs::remove_all(differentArchive);
    // Same path but a replacement directory (keep the old inode alive).
    const auto originalArchive = fixture.root / "original-video";
    fs::rename(fixture.video, originalArchive);
    fs::create_directory(fixture.video);
    std::ofstream(fixture.video / ".vdr-suite-media-import.lock");
    const auto replacement = mediaImportUnpublishedArchiveIdentities(
        {lateRequest}, {expected});
    assert(!replacement[0].empty() && mediaImportArchiveProof(replacement[0]) != archiveProof);
    fs::remove_all(fixture.video);
    fs::create_directory_symlink(originalArchive, fixture.video);
    assert(mediaImportArchiveIdentity(fixture.video).empty());
    assert(mediaImportUnpublishedArchiveIdentities({lateRequest}, {expected})[0].empty());
    fs::remove(fixture.video);
    fs::rename(originalArchive, fixture.video);
    assert(mediaImportArchiveIdentity(fixture.video) == archiveIdentity);
    auto changed = expected;
    ++changed.sourceMtimeNanoseconds;
    assert(mediaImportUnpublishedArchiveIdentities({lateRequest}, {changed})[0].empty());
    // A staging-like name cannot hide a recording anywhere in the archive.
    const auto hidden = fixture.video / "archive" / ".vdr-suite-import-hidden" /
        "2020-01-01.00.00.0-0.rec";
    fs::create_directories(hidden);
    std::ofstream(hidden / "info") << "T " << inspectImportPreview(lateRequest).title << "\n";
    assert(!mediaImportProvablyUnpublished(lateRequest));
    std::ofstream(hidden / "info") << "T Unrelated\n";
    assert(mediaImportProvablyUnpublished(lateRequest));
    for (const std::string marker : {"garbage\n",
            "vdr-suite-import-origin/1 1:2:3:4\n",
            "vdr-suite-import-origin/1 1:2:3:4:1000000000\n"}) {
        std::ofstream(hidden / ".vdr-suite-import-origin") << marker;
        assert(!mediaImportProvablyUnpublished(lateRequest));
    }
    std::ofstream(hidden / ".vdr-suite-import-origin")
        << "vdr-suite-import-origin/1 1:2:3:4:5\n";
    assert(mediaImportProvablyUnpublished(lateRequest));
    fs::remove_all(hidden.parent_path());
    const auto linked = fixture.video / "linked-recordings";
    fs::create_directory_symlink(fixture.root, linked);
    assert(!mediaImportProvablyUnpublished(lateRequest));
    fs::remove(linked);
    const auto incomplete = fixture.video / "incomplete.rec";
    fs::create_directory(incomplete);
    assert(!mediaImportProvablyUnpublished(lateRequest));
    fs::remove(incomplete);
    const int heldLock = ::open(
        (fixture.video / ".vdr-suite-media-import.lock").c_str(), O_RDWR);
    assert(heldLock >= 0 && ::flock(heldLock, LOCK_EX | LOCK_NB) == 0);
    assert(!mediaImportProvablyUnpublished(lateRequest)); // worker running
    ::close(heldLock);
    const HistoricalImportCheck checked{archiveIdentity,
        mediaImportSourceSnapshotIdentity(expected.sourceDevice, expected.sourceInode,
            expected.sourceBytes, expected.sourceMtimeSeconds, expected.sourceMtimeNanoseconds)};
    const auto refused = [&](const HistoricalImportCheck& check) {
        bool published = false;
        bool rejected = false;
        try {
            executeRemuxImport(inspectImportPreview(lateRequest), runner,
                [](const ImportPlan&) {}, false, nullptr, &published, nullptr, &check);
        } catch (const std::exception& e) {
            rejected = historicalImportPreflightExitCode(importWorkerDiagnosticExitCode(e.what()));
        }
        assert(rejected && !published && fs::exists(lateSource));
    };
    auto wrong = checked;
    wrong.archiveIdentity += "x";
    refused(wrong);
    wrong = checked;
    wrong.sourceSnapshot += "x";
    refused(wrong);
    const auto residual = fixture.video / ".vdr-suite-import-leftover";
    fs::create_directory(residual);
    refused(checked);
    assert(fs::is_directory(residual)); // never remove old staging automatically
    fs::remove(residual);
    const auto lateRecording = executeRemuxImport(
        inspectImport(lateRequest), runner, [](const ImportPlan&) {},
        false, nullptr, nullptr, nullptr, &checked);
    assert(fs::exists(lateRecording / "00001.ts"));
    assert(fs::exists(lateSource));
    assert(fs::exists(lateRecording / ".vdr-suite-import-origin"));
    refused(checked);
    assert(!mediaImportProvablyUnpublished(lateRequest)); // published
    fs::rename(fixture.video / ".vdr-suite-media-import.lock",
               fixture.root / "lock.moved");
    assert(!mediaImportProvablyUnpublished(lateRequest)); // no exclusion proof
    fs::rename(fixture.root / "lock.moved",
               fixture.video / ".vdr-suite-media-import.lock");

    // Recovery consistency check: one walk, several sources, doubts stay.
    {
        const auto other = fixture.input / "Unpublished.mkv";
        fs::copy_file(lateSource, other);
        const ImportRequest fresh{fixture.input, fixture.video, other};
        const auto batch = mediaImportProvablyUnpublished(
            std::vector<ImportRequest>{lateRequest, fresh});
        assert(batch.size() == 2 && !batch[0] && batch[1]);
        for (int i = 0; i < 3000; ++i) {
            const auto rec = fixture.video / "archive" / std::to_string(i) /
                "2020-01-01.00.00.0-0.rec";
            fs::create_directories(rec);
            std::ofstream(rec / "info") << "T Programme " << i << "\n";
        }
        assert(mediaImportProvablyUnpublished(fresh));
        const auto same = fixture.video / "tv" / "2020-01-01.00.00.0-0.rec";
        fs::create_directories(same);
        std::ofstream(same / "info") << "C S19.2E-1 x\nT Unpublished\n";
        assert(mediaImportProvablyUnpublished(fresh)); // broadcast, same title
        std::ofstream(same / "info") << "T Unpublished\n";
        assert(!mediaImportProvablyUnpublished(fresh));
        fs::remove_all(same.parent_path());
        const auto damaged = inspectImportPreview(fresh).titleDirectory /
            "2020-01-01.00.00.0-0.rec";
        fs::create_directories(damaged);
        assert(!mediaImportProvablyUnpublished(fresh)); // metadata missing
        fs::remove_all(damaged.parent_path());
        fs::create_directory_symlink(fixture.input,
            fixture.video / "linked.rec");
        assert(!mediaImportProvablyUnpublished(fresh));
        fs::remove(fixture.video / "linked.rec");
        assert(mediaImportProvablyUnpublished(fresh));
    }

    // Non-zero start timestamps must not defeat the subtitle correction, and a
    // really truncated recording must still be rejected.
    {
        const auto offset = fixture.input / "OffsetLate.mkv";
        assert(runner.tools.run({
            "/usr/bin/ffmpeg", "-nostdin", "-v", "error", "-i",
            lateSource.string(), "-map", "0", "-c", "copy",
            "-output_ts_offset", "100", "-y", offset.string()},
            false).exitCode == 0);
        const auto published = executeRemuxImport(
            inspectImport({fixture.input, fixture.video, offset}), runner,
            [](const ImportPlan&) {});
        assert(fs::exists(published / "00001.ts"));
        struct Truncating final : ProcessRunner {
            ProcessRunner& inner;
            explicit Truncating(ProcessRunner& r) : inner(r) {}
            std::string executable(MediaTool tool) const override {
                return inner.executable(tool);
            }
            ProcessResult run(const std::vector<std::string>& args,
                              bool capture) override {
                auto changed = args;
                if (std::find(args.begin(), args.end(), "mpegts") != args.end() &&
                    std::find(args.begin(), args.end(), "-i") != args.end())
                    changed.insert(changed.end() - 1, {"-t", "1"});
                return inner.run(changed, capture);
            }
        } truncating(runner);
        const auto cut = fixture.input / "Truncated.mkv";
        fs::copy_file(lateSource, cut);
        bool rejected = false;
        try {
            executeRemuxImport(inspectImport({fixture.input, fixture.video, cut}),
                truncating, [](const ImportPlan&) {});
        } catch (const std::exception& error) {
            rejected = std::string(error.what()).find("duration differs") !=
                std::string::npos;
        }
        assert(rejected);
        assert(mediaImportProvablyUnpublished({fixture.input, fixture.video, cut}));
    }

    std::cout << "MEDIA_SHRINK_REAL_FFMPEG_SMOKE=PASS"
              << " original_preserved=YES candidate_published_new=YES"
              << " hevc_packets=" << shrinkingResult.packets << "\n";
    std::cout << "MEDIA_IMPORT_REAL_FFMPEG_SMOKE=PASS"
              << " ts_packets=" << report.packets
              << " source_preserved=YES vdr_index="
              << (std::getenv("MEDIA_TOOLS_TEST_REAL_VDR") &&
                  std::string(std::getenv("MEDIA_TOOLS_TEST_REAL_VDR")) == "1"
                  ? "REAL" : "SIMULATED")
              << "\n";
}
