#include "PublicRecordingCollectionProjection.h"
#include "PublicRecordingNativeMatchProof.h"
#include "PublicRecordingIdentityRepository.h"
#include "Database.h"

#include <algorithm>
#include <cassert>
#include <string>
#include <vector>

int main()
{
    {
        // Fixed contract vector shared with SuiteOSD matchNativeRecording().
        const std::string rec = "rec_00000000000000000000000000000001";
        const std::string path = "/video/Film/2026-10-09.20.15.1-0.rec";
        const auto proof = publicRecordingNativeMatchProof("default", rec, path);
        assert(proof == "93d8f5e187dd8d5ea1e45f5ce1451c799399b6c4db582084c2310eff5870d8f2");
        assert(proof == publicRecordingNativeMatchProof("default", rec, path));
        assert(proof != publicRecordingNativeMatchProof("other", rec, path));
        assert(proof != publicRecordingNativeMatchProof("default", rec, path + "x"));
        assert(proof != publicRecordingNativeMatchProof(
            "default", "rec_00000000000000000000000000000002", path));
    }

    Database db;
    assert(db.open(":memory:"));
    PublicRecordingIdentityRepository identities(db);
    assert(identities.ensureSchema());
    PublicRecordingCollectionProjection projection(identities);

    VdrRecording first;
    first.backendId = "backend-a";
    first.backendNativeId = "/private/source/2026.rec";
    first.path = "/srv/vdr/video/Filme/Film/2026-10-09.20.15.00-0.rec";
    first.id = "backend-native-list-7";
    first.title = "Film";
    first.startTime = "2026-10-09T20:15:00Z";
    first.durationSeconds = 3600;
    first.recordingDurationKnown = true;
    first.sizeMb = 2048;
    first.metadata.native.description = "Beschreibung aus VDR";
    first.metadata.provider.overview = "Beschreibung aus Metadaten";

    const auto result = projection.project("backend-a", {first});
    assert(result.valid);
    assert(result.items.size() == 1);
    assert(result.items[0].recordingId.rfind("rec_", 0) == 0);
    assert(result.items[0].recordingId != first.id);
    assert(result.items[0].recordingId != first.backendNativeId);
    assert(result.items[0].backendId == "backend-a");
    assert(result.items[0].title == "Film");
    assert(result.items[0].recordedAt == first.startTime);
    assert(result.items[0].durationSeconds == 3600);
    assert(result.items[0].durationKnown);
    assert(result.items[0].description == "Beschreibung aus Metadaten");
    assert(result.items[0].sizeMb == 2048);
    // Folder paging has already selected and ordered rows in the shared
    // cache. Projection must not reorder each page by recording date.
    VdrRecording newer = first;
    newer.backendNativeId = "/private/source/newer.rec";
    newer.path = "/srv/vdr/video/Filme/Zweiter/2026-11-01.rec";
    newer.title = "Zweiter";
    newer.startTime = "2026-11-01T20:15:00Z";
    const auto chronological = projection.project("backend-a", {first, newer});
    const auto folder = projection.project("backend-a", {first, newer}, true);
    assert(chronological.valid && folder.valid);
    assert(chronological.items.size() == 2U && folder.items.size() == 2U);
    assert(chronological.items[0].title == "Zweiter");
    assert(folder.items[0].title == "Film");
    assert(folder.items[0].recordingId == result.items[0].recordingId);
    assert(folder.items[1].recordingId == chronological.items[0].recordingId);
    // Keep the payload bounded and preserve UTF-8 codepoint boundaries.
    first.metadata.provider.overview = std::string(2047, 'a') + "\xc3\xa4" + "end";
    const auto longResult = projection.project("backend-a", {first});
    assert(longResult.valid);
    assert(longResult.items[0].description.size() == 2047);
    assert(longResult.items[0].description == std::string(2047, 'a'));
    first.metadata.provider.overview.clear();
    assert(projection.project("backend-a", {first}).items[0].description ==
        "Beschreibung aus VDR");
    assert(projection.project("backend-a", {first}).items[0].recordingId ==
           result.items[0].recordingId);

    // Web recordings2-shared.js selects the actual title directory,
    // decodes #XX/_ and removes leading % only from the display.
    VdrRecording original = first;
    original.backendNativeId = "/srv/vdr/video/Filme/Der_Hobbit/2026-10-09.rec";
    original.path = original.backendNativeId;
    original.title = "Filme~Der_Hobbit";
    VdrRecording cut = original;
    cut.backendNativeId = "/srv/vdr/video/Filme/%Der_Hobbit/2026-10-09.rec";
    cut.path = cut.backendNativeId;
    cut.title = "Filme~%Der_Hobbit";
    const auto variants = projection.project("backend-a", {original, cut});
    assert(variants.valid);
    assert(variants.items.size() == 2U);
    assert(variants.items[0].title == "Der Hobbit");
    assert(variants.items[1].title == "Der Hobbit");
    assert(variants.items[0].recordingId != variants.items[1].recordingId);
    assert(variants.items[0].edited != variants.items[1].edited);
    assert(!variants.items[0].edited || !variants.items[1].edited);
    assert(variants.items[0].edited || variants.items[1].edited);

    VdrRecording escaped = first;
    escaped.path = "/srv/vdr/video/Serien/%Der#20Hobbit#2FTeil_2/"
        "2026-10-09.20.15.00-0.rec";
    escaped.backendNativeId = escaped.path;
    const auto encoded = projection.project("backend-a", {escaped});
    assert(encoded.valid);
    assert(encoded.items[0].title == "Der Hobbit/Teil 2");
    assert(encoded.items[0].edited);
    escaped.path = "/srv/vdr/video/Serien/#2525Der_Hobbit/"
        "2026-10-09.20.15.00-0.rec";
    escaped.backendNativeId = escaped.path;
    assert(projection.project("backend-a", {escaped}).items[0].edited);
    escaped.path = "/srv/vdr/video/Serien/100%_Abenteuer/"
        "2026-10-09.20.15.00-0.rec";
    escaped.backendNativeId = escaped.path;
    const auto percent = projection.project("backend-a", {escaped});
    assert(percent.items[0].title == "100% Abenteuer");
    assert(!percent.items[0].edited);
    escaped.path = "/srv/vdr/video/Serien/Der#E4_Hobbit/"
        "2026-10-09.20.15.00-0.rec";
    escaped.backendNativeId = escaped.path;
    assert(projection.project("backend-a", {escaped}).items[0].title ==
           "Der\xc3\xa4 Hobbit");

    // Some recordings have no usable native path: Web falls back to a
    // last-segment title, never presenting the folder prefix.
    escaped.path.clear();
    escaped.backendNativeId.clear();
    escaped.backendNativeId = "recording-id";
    escaped.title = "Serien~%Hobbit_Spezial";
    const auto byTitle = projection.project("backend-a", {escaped});
    assert(byTitle.valid && byTitle.items.size() == 1U);
    assert(byTitle.items[0].title == "Hobbit Spezial");
    assert(byTitle.items[0].edited);

    // RESTfulAPI can report both duration=-1 and event_duration=-1.
    // One old recording must not take down the entire flat collection.
    VdrRecording unknown = first;
    unknown.backendNativeId = "/private/source/legacy-unknown-duration.rec";
    unknown.path = "/srv/vdr/video/Alt/Archiv/2020-10-09.20.15.00-0.rec";
    unknown.title.clear(); // Path-derived presentation remains valid.
    unknown.durationSeconds = -1;
    unknown.recordingDurationKnown = false;
    const auto mixed = projection.project("backend-a", {first, unknown});
    assert(mixed.valid);
    assert(mixed.items.size() == 2U);
    const auto unknownItem = std::find_if(
        mixed.items.begin(), mixed.items.end(),
        [](const PublicRecordingReadItem& item) {
            return item.title == "Archiv";
        });
    assert(unknownItem != mixed.items.end());
    assert(unknownItem->recordingId.rfind("rec_", 0U) == 0U);
    assert(unknownItem->durationSeconds == 0);
    assert(!unknownItem->durationKnown);
    assert(projection.project("backend-a", {unknown}).items[0].recordingId ==
           unknownItem->recordingId);

    // The private HEVC .rec remains identifiable by its exact original
    // path, but is displayed as original-title.shrink, not a temp folder.
    VdrRecording candidate = first;
    candidate.path =
        "/.vdr-suite-shrink-2276JE/2015-12-15.12.29.17-0.rec";
    candidate.backendNativeId =
        "/srv/vdr/video.00/.vdr-suite-shrink-2276JE/"
        "2015-12-15.12.29.17-0.rec";
    candidate.title = "Original.shrink";
    const auto stage = projection.project("backend-a", {candidate});
    assert(stage.valid);
    assert(stage.items.size() == 1U);
    assert(stage.items[0].title == "Original.shrink");
    assert(stage.items[0].recordingId.rfind("rec_", 0U) == 0U);
    assert(stage.items[0].recordingId != result.items[0].recordingId);

    // Still fail closed for contradictory authoritative metadata.
    unknown.recordingDurationKnown = true;
    assert(!projection.project("backend-a", {unknown}).valid);

    assert(!projection.project("backend-b", {first}).valid);
    assert(!projection.project("*", {first}).valid);
    first.backendNativeId.clear();
    assert(!projection.project("backend-a", {first}).valid);
    assert(projection.project("backend-a", {}).valid);

    return 0;
}
