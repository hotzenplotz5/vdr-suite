#!/usr/bin/env python3
"""Guard the production Public-v1 flat Recording source against lazy-startup regression."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class RecordingCacheWiringTest(unittest.TestCase):
    def test_history_only_can_use_committed_inventory_during_refresh(self):
        source = (ROOT / "core/daemon/src/RecordingMediaHttpRuntime.cpp").read_text()
        history = source.split("if (history || target.rfind(continuePath", 1)[1].split(
            "const std::string progressPath", 1)[0]
        self.assertIn("!cacheStatus.hasReadableInventory()", history)
        self.assertIn("historyAdmission.admit(verifiedDevice, backendId, *publicId)", history)
        self.assertIn("recordingCache.statusForBackend(backend).hasReadableInventory()", history)
        self.assertIn("admitted.recording.backendNativeId == nativeId", history)
        self.assertIn('recordingCache.statusForBackend(backend).state == "ready"', source)
        self.assertNotIn("historyAdmission", source.replace(history, ""))

    def test_epg_page_transport_releases_shared_refresh_gate(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeEpgCache.cpp").read_text()
        page = source.split("bool processEpgTypeSnapshotPages(", 1)[1].split(
            "context.epgTypeSnapshotOffset = page.nextOffset", 1)[0]
        transport = page.split("runOutsideLease(refreshLease,", 1)[1].split("});", 1)[0]
        self.assertIn("requestEpgTypeSnapshot(", transport)
        self.assertNotIn("applyEpgTypeSnapshot(", transport)
        self.assertIn("applyEpgTypeSnapshot(", page)

    def test_flat_collection_reads_warmed_backend_cache(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        section = source.split("registerRecordingCollectionLookup(", 1)[1].split(
            "// Same Suite Genre index", 1)[0]
        flat = section.split("            // ADR-0035 intentionally skips recordings", 1)[1]
        self.assertIn("statusForBackend(request.backendId)", flat)
        self.assertIn("!cacheStatus.hasReadableInventory()", flat)
        self.assertIn("findAllForBackend(request.backendId)", flat)
        self.assertIn("cached.empty() && cacheStatus.totalCount > 0", flat)
        self.assertIn("projection.project(request.backendId, cached)", flat)
        self.assertNotIn("getRecordingsForBackend(", flat)
        self.assertIn("folderPageForBackendByPublicId(", section)
        self.assertIn("static_cast<int>(request.offset), page, true)", section)
        self.assertIn("page.singleRecordingLeafCount", section)
        folder = section.split("if (request.browseFolders)", 1)[1].split(
            "// ADR-0035 intentionally skips recordings", 1)[0]
        self.assertNotIn("cardPage.recordings.size() != nativeIds.size()", folder)
        self.assertIn("cardPage = GenreRecordingPage{};", folder)
        self.assertIn("findForBackendNativeIds(", folder)
        self.assertIn("projectPublicRecordingCard(request.backendId, artworkRecording, manual, cardPage, entry)", folder)
        self.assertIn("if (entry.preferredArtworkId.empty())", folder)
        self.assertIn("resolveContinueWatchingPreferredArtwork(", folder)

    def test_home_movies_use_persisted_card_artwork_and_public_bytes_owner(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        home = source.split("if (!request.homeView.empty())", 1)[1].split(
            "const auto cached =", 1)[0]
        self.assertIn("recordingCards(", home)
        self.assertNotIn('if (request.homeView == "new")', home)
        self.assertIn("projectPublicRecordingCard(", home)
        # Card enrichment is optional; the authoritative Home page must not
        # disappear because the secondary Genre query omits a recording.
        self.assertNotIn("cardPage.recordings.size() != page.items.size()", home)
        self.assertIn("cardPage = GenreRecordingPage{};", home)
        self.assertIn("if (!nativeIds.empty()", home)
        projector = source.split("void projectPublicRecordingCard(", 1)[1].split(
            "entry.card.cardTitle", 1)[0]
        self.assertIn("summary == cardPage.recordings.end()", projector)
        self.assertIn("publicSearchPreferredArtworkId(", projector)
        artwork = source.split("registerRecordingArtworkLookup(", 1)[1].split(
            "// ADR-0035:", 1)[0]
        self.assertIn("resolver.resolveForRead(", artwork)
        self.assertIn("loadPublicMetadataArtwork(", artwork)
        self.assertIn("loadResolvedRecordingArtwork(", artwork)

    def test_detail_reuses_shared_artwork_projection_and_bytes_owner(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        detail = source.split("registerRecordingDetailLookup(", 1)[1].split(
            "registerGenreCollectionLookup(", 1)[0]
        self.assertIn("VdrRecordingFolderController::publicMetadataArtwork(", detail)
        self.assertNotIn("!(nativeDetail.exists() && nativeDetail.metadata.found)", detail)
        artwork = source.split("registerRecordingArtworkLookup(", 1)[1].split(
            "// ADR-0035:", 1)[0]
        self.assertIn("loadPublicMetadataArtwork(", artwork)
        self.assertIn("loadResolvedRecordingArtwork(", artwork)

    def test_warming_does_not_hide_committed_artwork_details_or_search(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        detail = source.split("registerRecordingDetailLookup(", 1)[1].split(
            "registerGenreCollectionLookup(", 1)[0]
        artwork = source.split("registerRecordingArtworkLookup(", 1)[1].split(
            "// ADR-0035:", 1)[0]
        for section in (detail, artwork):
            self.assertIn(".hasReadableInventory()", section)
            self.assertNotIn('.state != "ready"', section)
            self.assertIn("resolver.resolveForRead(", section)
        search = source.split("GlobalSearchApiRuntime::instance().searchPublic(", 1)[1].split(
            "registerRecordingCollectionLookup(", 1)[0]
        self.assertIn(".hasReadableInventory()", search)

    def test_genre_projects_the_same_membership_cache_row(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        section = source.split("registerGenreCollectionLookup(", 1)[1].split(
            "registerEpgGenreLookup(", 1)[0]
        self.assertIn("genres.recordingPage(", section)
        self.assertNotIn("findForBackendNativeIds(", section)
        self.assertIn("found.recordingDurationKnown = item.recordingDurationKnown", section)
        self.assertIn("VdrRecordingMetadataCacheCodec::decode(item.metadataPayload)", section)
        self.assertIn("resolveOrCreatePage(", section)
        self.assertIn("projectPublicGenreRecordingCard(", section)

    def test_detail_and_cards_share_one_native_match_proof_without_extra_reads(self):
        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
        self.assertNotIn("suiteosd-native-match/1", source)
        detail = source.split("registerRecordingDetailLookup(", 1)[1].split(
            "registerGenreCollectionLookup(", 1)[0]
        self.assertIn("publicRecordingNativeMatchProof(", detail)
        cards = source.split("registerRecordingCollectionLookup(", 1)[1].split(
            "// M1: the same warmed backend cache", 1)[0]
        # Folder leaf, folder recording, movie collection and New/Movies.
        self.assertEqual(cards.count("addPublicNativeMatchProof("), 4)
        self.assertNotIn("child.representativeRecording,\n                                entry", cards)
        genre = source.split("registerGenreCollectionLookup(", 1)[1].split(
            "registerEpgGenreLookup(", 1)[0]
        self.assertEqual(genre.count("addPublicNativeMatchProof("), 1)
        helper = source.split("bool addPublicNativeMatchProof(", 1)[1].split("\n}", 1)[0]
        for lookup in ("find", "Repository", "Controller", "resolve"):
            self.assertNotIn(lookup, helper)

    def test_startup_snapshot_stays_lightweight(self):
        source = (ROOT / "core/vdr/include/VdrSnapshotBuilder.h").read_text()
        startup = source.split("VdrSnapshot buildStartupSnapshot() const", 1)[1].split(
            "VdrSnapshot buildSnapshot()", 1)[0]
        self.assertNotIn("buildRecordings()", startup)
        self.assertNotIn("buildEvents()", startup)


if __name__ == "__main__":
    unittest.main()
