#!/usr/bin/env bash
set +e
set +u
set +o pipefail
(
CORE_DIR="${CORE_DIR:-/home/yavdr/vdr-suite}"
OSD_DIR="${OSD_DIR:-/root/suiteosd-mediaplayer-work}"
TMP="$(mktemp -d /tmp/np3b.XXXXXX)" || { echo "ERGEBNIS: FEHLER (mktemp)"; exit 1; }
cat > "$TMP/core.patch" <<'NP3B_EOF'
diff --git a/api/openapi.json b/api/openapi.json
index c8c46c524..ca556fc37 100644
--- a/api/openapi.json
+++ b/api/openapi.json
@@ -17564,6 +17564,18 @@
               "default": 0
             },
             "description": "Offset in backend-scoped folder/genre view. Not a cursor."
+          },
+          {
+            "name": "nativeMatch",
+            "in": "query",
+            "required": false,
+            "schema": {
+              "type": "integer",
+              "enum": [
+                1
+              ]
+            },
+            "description": "Opt-in nativeMatchProof on recording cards of view=folders, new, movies and movie-collection only. Repeat it on every page. Folder groups carry no proof."
           }
         ],
         "responses": {
@@ -18154,6 +18166,18 @@
               ],
               "default": "de"
             }
+          },
+          {
+            "name": "nativeMatch",
+            "in": "query",
+            "required": false,
+            "schema": {
+              "type": "integer",
+              "enum": [
+                1
+              ]
+            },
+            "description": "Opt-in nativeMatchProof on each recording card. Repeat it on every page."
           }
         ],
         "responses": {
@@ -28145,6 +28169,11 @@
               "kind"
             ],
             "properties": {
+              "nativeMatchProof": {
+                "type": "string",
+                "pattern": "^[0-9a-f]{64}$",
+                "description": "Present only with nativeMatch=1. Same equality proof as the Recording detail; not an authorization or identity token."
+              },
               "subtitle": {
                 "type": "string"
               },
@@ -28489,6 +28518,11 @@
           "durationKnown"
         ],
         "properties": {
+          "nativeMatchProof": {
+            "type": "string",
+            "pattern": "^[0-9a-f]{64}$",
+            "description": "Present only with nativeMatch=1. Same equality proof as the Recording detail; not an authorization or identity token."
+          },
           "recordingId": {
             "type": "string",
             "pattern": "^rec_[0-9a-f]{32}$"
diff --git a/api/recording-browse-epg.md b/api/recording-browse-epg.md
index 6851e5e9d..7ae701c07 100644
--- a/api/recording-browse-epg.md
+++ b/api/recording-browse-epg.md
@@ -274,4 +274,20 @@ Kodi/Plex and real TV collection presentation have not yet been verified.
 
 `GET /api/v1/recordings?backendId=...&view=new&limit=12&offset=0` uses the same newest-recording query as Web Home. `view=movies` requires `movieReleaseYearFrom` and `movieReleaseYearTo` (inclusive) and reuses the Web owner's release-date order and manual metadata overlay. Both return the existing offset browse response with recording-only items and optional subtitle. Movie items additionally expose the effective `releaseDate` from the same native/manual query selection. Home cards optionally carry the existing opaque `preferredArtworkId`; a locked manual assignment takes precedence over cached artwork, with no fallback to old artwork when the selected manual poster is absent. No native path or extra permission. The legacy keyset and folder views remain unchanged.
 
+### Optional native match proof (NP.3b)
+
+`nativeMatch=1` adds `nativeMatchProof` (64 lowercase hex characters) to each
+recording card of `view=folders` (recording items and single-recording leaves),
+`view=new`, `view=movies`, `view=movie-collection` and
+`GET /api/v1/genres/recordings`. The value is identical to the one returned by
+`GET /api/v1/recordings/{recordingId}?backendId=...&nativeMatch=1`, so a local
+VDR integration needs no per-card detail read. It is computed from the row the
+card was projected from. Folder groups, their representative cover, genre
+facets and the flat cursor collection carry no proof; the latter two reject the
+parameter, as do repeated or other values. Offset paging is unchanged; send the
+parameter with every page. Without it the representation is unchanged.
+Authentication and the exact backend `recordings.view` grant are the existing
+ones, and no cache header is required for admission. The proof only shows
+equality; it never authorizes playback, deletion or another action.
+
 The Web recent-movies rail uses `view=movies`, passes original response pages to its existing Home cache ticket, and preserves its year labels, release-date order, load-more/prefetch, and the existing recording detail owner. Only missing older-route support or a first page lacking the additive release date uses the established legacy query; HTTP authorization and provider failures never trigger fallback. Poster requests use the existing `variant=home` preview. The optional persisted card cache admits only scoped, authenticated page evidence; its public artwork URLs are backend-bound, not credentials. Public artwork byte responses remain subject to the existing preview cache policy.
diff --git a/api/rest/include/PublicApiRuntime.h b/api/rest/include/PublicApiRuntime.h
index a17f36760..49a464122 100644
--- a/api/rest/include/PublicApiRuntime.h
+++ b/api/rest/include/PublicApiRuntime.h
@@ -398,6 +398,8 @@ struct PublicRecordingCollectionItem
     std::string preferredArtworkId = {};
     PublicRecordingCardPresentation card = {};
     std::vector<std::string> seriesCoverGroupKeys = {};
+    // Filled only for an explicit nativeMatch=1 recording card.
+    std::string nativeMatchProof = {};
 };
 
 struct PublicRecordingFolderItem
@@ -436,6 +438,7 @@ struct PublicRecordingCollectionRequest
     std::string homeView;
     int movieReleaseYearFrom = 0, movieReleaseYearTo = 0;
     std::string movieCollectionOf, movieCollectionKey;
+    bool nativeMatch = false;
 };
 
 struct PublicRecordingCollectionResult
@@ -628,6 +631,7 @@ struct PublicGenreCollectionRequest
     std::size_t limit = 30U;
     std::size_t offset = 0U;
     bool recordings = false;
+    bool nativeMatch = false;
 };
 
 struct PublicGenreItem
@@ -681,6 +685,8 @@ struct PublicGenreRecordingItem
     int seriesHierarchyEpisodeStart = 0;
     int seriesHierarchyEpisodeEnd = 0;
     int seriesHierarchyRevision = 0;
+    // Filled only for an explicit nativeMatch=1 recording card.
+    std::string nativeMatchProof = {};
 };
 
 struct PublicGenreCollectionResult
diff --git a/api/rest/src/PublicApiRuntime.cpp b/api/rest/src/PublicApiRuntime.cpp
index 9dd91f6e6..2582672de 100644
--- a/api/rest/src/PublicApiRuntime.cpp
+++ b/api/rest/src/PublicApiRuntime.cpp
@@ -990,6 +990,7 @@ struct PublicRecordingCollectionQuery
     std::string homeView;
     int movieReleaseYearFrom = 0, movieReleaseYearTo = 0;
     std::string movieCollectionOf, movieCollectionKey;
+    bool nativeMatch = false;
 };
 
 bool parsePublicRecordingCollectionQuery(
@@ -1089,6 +1090,11 @@ bool parsePublicRecordingCollectionQuery(
                 query.offset > 1000000U) return false;
             offsetSeen = true;
         }
+        else if (key == "nativeMatch")
+        {
+            if (query.nativeMatch || value != "1") return false;
+            query.nativeMatch = true;
+        }
         else if (key == "sort")
         {
             if (sortSeen || value != PublicRecordingCollectionSort)
@@ -1110,6 +1116,8 @@ bool parsePublicRecordingCollectionQuery(
         position = separator + 1U;
     }
     const bool yearsSeen = query.movieReleaseYearFrom != 0 || query.movieReleaseYearTo != 0;
+    // Only the compact card views carry the proof, not the flat cursor list.
+    if (query.nativeMatch && !query.browseFolders && query.homeView.empty()) return false;
     if (query.homeView == "movie-collection")
         return backendSeen && !folderSeen && !cursorSeen && !sortSeen && !orderSeen &&
             !yearsSeen && !query.movieCollectionOf.empty() && !query.movieCollectionKey.empty();
@@ -1358,6 +1366,7 @@ struct PublicGenreCollectionQuery
     std::size_t limit = PublicGenreMaximumLimit;
     std::size_t offset = 0U;
     bool recordings = false;
+    bool nativeMatch = false;
 };
 
 bool parsePublicGenreCollectionQuery(
@@ -1418,6 +1427,12 @@ bool parsePublicGenreCollectionQuery(
                 query.offset > 1000000U) return false;
             offsetSeen = true;
         }
+        else if (key == "nativeMatch")
+        {
+            // Genre facets have no Recording identity to prove.
+            if (!recordings || query.nativeMatch || value != "1") return false;
+            query.nativeMatch = true;
+        }
         else return false;
         if (sep == std::string::npos) break;
         position = sep + 1U;
@@ -4990,6 +5005,8 @@ void appendPublicRecordingBrowseItem(std::string& body,
             }
             body += "]";
         }
+        if (query.nativeMatch && !item.nativeMatchProof.empty())
+            body += ",\"nativeMatchProof\":\"" + jsonEscape(item.nativeMatchProof) + "\"";
     }
     body += "}";
 }
@@ -5169,6 +5186,8 @@ ApiResponse publicGenreCollectionResponse(
                 }
                 body += "]";
             }
+            if (query.nativeMatch && !item.nativeMatchProof.empty())
+                body += ",\"nativeMatchProof\":\"" + jsonEscape(item.nativeMatchProof) + "\"";
             body += "}";
         }
     }
@@ -8384,6 +8403,7 @@ bool PublicApiRuntime::tryHandleBrowseReadGet(
         read.movieReleaseYearTo = query.movieReleaseYearTo;
         read.movieCollectionOf = query.movieCollectionOf;
         read.movieCollectionKey = query.movieCollectionKey;
+        read.nativeMatch = query.nativeMatch;
         const auto page = lookupRecordingCollection(read);
 
         switch (page.status)
@@ -8617,6 +8637,7 @@ bool PublicApiRuntime::tryHandleBrowseReadGet(
         read.limit = query.limit;
         read.offset = query.offset;
         read.recordings = recordings;
+        read.nativeMatch = query.nativeMatch;
         const auto page = lookupGenreCollection(read);
         switch (page.status)
         {
diff --git a/api/rest/tests/test_public_recording_collection.cpp b/api/rest/tests/test_public_recording_collection.cpp
index bf6d4bd72..b3a20a49f 100644
--- a/api/rest/tests/test_public_recording_collection.cpp
+++ b/api/rest/tests/test_public_recording_collection.cpp
@@ -29,6 +29,8 @@ PublicRecordingCollectionItem recording(const char* id)
     value.durationKnown = true;
     value.description = "Kurzbeschreibung";
     value.sizeMb = 2048;
+    // Set unconditionally: the serializer must honour the opt-in.
+    value.nativeMatchProof = std::string(64U, id[35]);
     return value;
 }
 }
@@ -266,6 +268,50 @@ int main()
             "actor:tv", "home-invalid", "", invalidHome, "", "", {"backend-a"}));
         assert(invalidHome.statusCode == 400);
     }
+    const std::string proofField = "\"nativeMatchProof\":\"";
+    for (const auto* plain : {&folders, &children, &direct, &movies, &newly, &groupFirst})
+        assert(plain->body.find("nativeMatchProof") == std::string::npos);
+    const std::vector<std::pair<std::string, char>> provenViews = {
+        {"view=folders&limit=1&offset=1", '1'},
+        {"view=folders&limit=1&offset=2", '2'},
+        {"view=new&limit=1", '3'},
+        {"view=movies&movieReleaseYearFrom=2022&movieReleaseYearTo=2026&limit=1", '3'},
+        {"view=movie-collection&limit=1&movieCollectionOf=rec_00000000000000000000000000000003"
+         "&movieCollectionKey=mc1_0123456789abcdef0123456789abcdef", '1'}};
+    for (const auto& view : provenViews) {
+        ApiResponse proven;
+        assert(runtime.tryHandleGet(
+            "/api/v1/recordings?backendId=backend-a&" + view.first + "&nativeMatch=1",
+            "actor:tv", "browse-proof", "", proven, "", "", {"backend-a"}));
+        assert(proven.statusCode == 200);
+        assert(proven.headers.at("Cache-Control") == "no-store");
+        assert(proven.body.find(proofField + std::string(64U, view.second) + "\"") !=
+            std::string::npos);
+        assert(proven.body.find("backendNativeId") == std::string::npos);
+    }
+    // A folder group and its representative cover are not recording cards.
+    ApiResponse provenGroups;
+    assert(runtime.tryHandleGet(
+        "/api/v1/recordings?backendId=backend-a&view=folders&limit=1&nativeMatch=1",
+        "actor:tv", "browse-proof-group", "", provenGroups, "", "", {"backend-a"}));
+    assert(provenGroups.statusCode == 200 && provenGroups.body == folders.body);
+    for (const std::string& query : {
+        "nativeMatch=1", "view=new&nativeMatch=0", "view=new&nativeMatch=true",
+        "view=new&nativeMatch=", "view=new&nativeMatch=1&nativeMatch=1"}) {
+        ApiResponse bad;
+        assert(runtime.tryHandleGet("/api/v1/recordings?backendId=backend-a&" + query,
+            "actor:tv", "browse-proof-invalid", "", bad, "", "", {"backend-a"}));
+        assert(bad.statusCode == 400);
+    }
+    ApiResponse proofScope, proofAnonymous;
+    assert(runtime.tryHandleGet(
+        "/api/v1/recordings?backendId=backend-a&view=new&nativeMatch=1",
+        "actor:tv", "browse-proof-scope", "", proofScope, "", "", {"backend-b"}));
+    assert(proofScope.statusCode == 400);
+    assert(runtime.tryHandleGet(
+        "/api/v1/recordings?backendId=backend-a&view=new&nativeMatch=1",
+        "", "browse-proof-anon", "", proofAnonymous, "", "", {"backend-a"}));
+    assert(proofAnonymous.statusCode == 401);
     ApiResponse invalidFolder;
     assert(runtime.tryHandleGet(
         "/api/v1/recordings?backendId=backend-a&view=folders&folderId=/srv/private",
diff --git a/api/rest/tests/test_public_recording_genre_collection.cpp b/api/rest/tests/test_public_recording_genre_collection.cpp
index 9e4d0dba9..6005f25ea 100644
--- a/api/rest/tests/test_public_recording_genre_collection.cpp
+++ b/api/rest/tests/test_public_recording_genre_collection.cpp
@@ -30,6 +30,8 @@ int main()
                 item.recordedAt = "2026-10-09";
                 item.sizeMb = 2048;
                 item.genreIds = {"crime", "series"};
+                // Set unconditionally: the serializer must honour the opt-in.
+                item.nativeMatchProof = std::string(64U, i == 0U ? 'a' : 'b');
                 item.cardTitle = "Testserie";
                 item.cardMediaType = "series";
                 if (i == 0U)
@@ -132,6 +134,35 @@ int main()
     assert(artworkPos != std::string::npos);
     assert(recordings.body.find("\"preferredArtworkId\"", artworkPos + artworkField.size()) ==
         std::string::npos);
+    assert(recordings.body.find("nativeMatchProof") == std::string::npos);
+    assert(genres.body.find("nativeMatchProof") == std::string::npos);
+    ApiResponse proven;
+    assert(api.tryHandleGet(
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&limit=2&offset=0&nativeMatch=1",
+        "actor:tv","members-proof","",proven,"","",{"home"}));
+    assert(proven.statusCode == 200);
+    assert(proven.headers.at("Cache-Control") == "no-store");
+    assert(proven.body.find("\"nativeMatchProof\":\"" + std::string(64U, 'a') + "\"") != std::string::npos);
+    assert(proven.body.find("\"nativeMatchProof\":\"" + std::string(64U, 'b') + "\"") != std::string::npos);
+    assert(proven.body.find("backendNativeId") == std::string::npos);
+    assert(proven.body.find("\"limit\":2,\"offset\":0,\"totalCount\":1033,\"hasMore\":true") != std::string::npos);
+    for (const auto& invalid : {
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&nativeMatch=0",
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&nativeMatch=true",
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&nativeMatch=",
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&nativeMatch=1&nativeMatch=1",
+        "/api/v1/genres/recordings?backendId=outside&genreId=crime&nativeMatch=1",
+        "/api/v1/genres?backendId=home&nativeMatch=1"})
+    {
+        ApiResponse bad;
+        assert(api.tryHandleGet(invalid,"actor:tv","proof-invalid","",bad,"","",{"home"}));
+        assert(bad.statusCode == 400);
+    }
+    ApiResponse anonymousProof;
+    assert(api.tryHandleGet(
+        "/api/v1/genres/recordings?backendId=home&genreId=crime&nativeMatch=1",
+        "","proof-anon","",anonymousProof,"","",{"home"}));
+    assert(anonymousProof.statusCode == 401);
     ApiResponse largePage;
     assert(api.tryHandleGet(
         "/api/v1/genres/recordings?backendId=home&genreId=crime&limit=100&offset=100",
diff --git a/core/daemon/src/DaemonRuntimeInitialization.cpp b/core/daemon/src/DaemonRuntimeInitialization.cpp
index 05f77c2f6..7562e6f2c 100644
--- a/core/daemon/src/DaemonRuntimeInitialization.cpp
+++ b/core/daemon/src/DaemonRuntimeInitialization.cpp
@@ -64,6 +64,7 @@
 #include "PublicRecordingCollectionProjection.h"
 #include "PublicRecordingMetadataDetailProjection.h"
 #include "PublicRecordingPlaybackTargetResolver.h"
+#include "PublicRecordingNativeMatchProof.h"
 #include "DaemonMediaRecordingSourceResolution.h"
 #include "PublicRecordingActionReadback.h"
 #include "RestfulApiRecordingMapper.h"
@@ -213,6 +214,17 @@ void projectPublicRecordingCard(const std::string& backendId,
     entry.card.seriesHierarchyRevision = std::move(card.seriesHierarchyRevision);
 }
 
+// Proves the card against the same row it was projected from; no extra read.
+template <typename Request, typename Card>
+bool addPublicNativeMatchProof(const Request& request,
+    const VdrRecording& recording, Card& card)
+{
+    if (!request.nativeMatch) return true;
+    card.nativeMatchProof = publicRecordingNativeMatchProof(
+        request.backendId, card.recordingId, recording.backendNativeId);
+    return !card.nativeMatchProof.empty();
+}
+
 // The existing settings service owns persisted selections and image validation.
 using PublicSeriesCovers = std::map<std::string, SeriesArtworkCoverOverride>;
 
@@ -3842,7 +3854,9 @@ bool DaemonRuntime::initialize()
                     entry.singleRecordingLeaf = child.singleRecordingLeaf;
                     if (child.singleRecordingLeaf)
                     {
-                        if (!project(child.singleRecording, entry.singleRecording)) return result;
+                        if (!project(child.singleRecording, entry.singleRecording) ||
+                            !addPublicNativeMatchProof(request, child.singleRecording,
+                                entry.singleRecording)) return result;
                     }
                     else if (child.hasRepresentativeRecording)
                     {
@@ -3853,7 +3867,8 @@ bool DaemonRuntime::initialize()
                 for (const auto& recording : page.recordings)
                 {
                     PublicRecordingCollectionItem entry;
-                    if (!project(recording, entry)) return result;
+                    if (!project(recording, entry) ||
+                        !addPublicNativeMatchProof(request, recording, entry)) return result;
                     result.recordings.push_back(std::move(entry));
                 }
                 result.totalEntries = static_cast<std::size_t>(page.folderCount) +
@@ -3936,6 +3951,8 @@ bool DaemonRuntime::initialize()
                     entry.description = item.description;
                     entry.sizeMb = item.sizeMb;
                     projectPublicRecordingCard(request.backendId, *found, {}, members, entry);
+                    if (!addPublicNativeMatchProof(request, *found, entry))
+                        return PublicRecordingCollectionResult{};
                     if (entry.preferredArtworkId.empty())
                         entry.preferredArtworkId = resolveContinueWatchingPreferredArtwork(*found, {});
                     result.recordings.push_back(std::move(entry));
@@ -3997,6 +4014,8 @@ bool DaemonRuntime::initialize()
                     entry.edited = item.edited;
                     entry.description = item.description;
                     entry.sizeMb = item.sizeMb;
+                    if (!addPublicNativeMatchProof(request, row.recording, entry))
+                        return PublicRecordingCollectionResult{};
                     result.recordings.push_back(std::move(entry));
                 }
                 result.totalEntries = static_cast<std::size_t>(std::max(0, page.totalCount));
@@ -4170,20 +4189,11 @@ bool DaemonRuntime::initialize()
             out.recording.sizeMb = source.recording.sizeMb;
             if (request.nativeMatch) {
                 // Opt-in equality proof; never return the native path itself.
-                // Not a credential or an alternate public Recording identity.
-                const std::string input = "suiteosd-native-match/1\n" +
-                    request.backendId + "\n" + request.recordingId + "\n" +
-                    found.recording.backendNativeId;
-                unsigned char digest[EVP_MAX_MD_SIZE];
-                unsigned int length = 0;
-                if (EVP_Digest(input.data(), input.size(), digest, &length,
-                               EVP_sha256(), nullptr) != 1 || length != 32U)
+                out.nativeMatchProof = publicRecordingNativeMatchProof(
+                    request.backendId, request.recordingId,
+                    found.recording.backendNativeId);
+                if (out.nativeMatchProof.empty())
                     return PublicRecordingDetailResult{};
-                static constexpr char hex[] = "0123456789abcdef";
-                for (unsigned int i = 0; i < length; ++i) {
-                    out.nativeMatchProof.push_back(hex[digest[i] >> 4U]);
-                    out.nativeMatchProof.push_back(hex[digest[i] & 15U]);
-                }
             }
             out.metadataState = source.metadataState;
             out.metadataSettled = source.metadataSettled;
@@ -4349,6 +4359,8 @@ bool DaemonRuntime::initialize()
                             found, {});
                     if (!view.seriesGroupKey.empty() && view.seriesAncestorFolderIds.empty() &&
                         found.backendNativeId.empty()) return PublicGenreCollectionResult{};
+                    if (!addPublicNativeMatchProof(request, found, view))
+                        return PublicGenreCollectionResult{};
                     result.recordings.push_back(std::move(view));
                 }
                 result.totalCount = static_cast<std::size_t>(page.totalCount);
diff --git a/core/recordings/include/PublicRecordingNativeMatchProof.h b/core/recordings/include/PublicRecordingNativeMatchProof.h
new file mode 100644
index 000000000..1ade0925c
--- /dev/null
+++ b/core/recordings/include/PublicRecordingNativeMatchProof.h
@@ -0,0 +1,33 @@
+#pragma once
+
+#include <openssl/evp.h>
+
+#include <string>
+
+// Opt-in equality proof between one public Recording and the backend-native
+// recording a local VDR integration already knows. Detail and compact
+// collection projections must use this one implementation. It is not a
+// credential, a public identity or an authorization for playback or deletion.
+// Returns an empty string if the digest cannot be computed.
+inline std::string publicRecordingNativeMatchProof(
+    const std::string& backendId,
+    const std::string& recordingId,
+    const std::string& backendNativeId)
+{
+    const std::string input = "suiteosd-native-match/1\n" +
+        backendId + "\n" + recordingId + "\n" + backendNativeId;
+    unsigned char digest[EVP_MAX_MD_SIZE];
+    unsigned int length = 0;
+    if (EVP_Digest(input.data(), input.size(), digest, &length,
+                   EVP_sha256(), nullptr) != 1 || length != 32U)
+        return {};
+    static constexpr char hex[] = "0123456789abcdef";
+    std::string proof;
+    proof.reserve(64U);
+    for (unsigned int i = 0; i < length; ++i)
+    {
+        proof.push_back(hex[digest[i] >> 4U]);
+        proof.push_back(hex[digest[i] & 15U]);
+    }
+    return proof;
+}
diff --git a/core/recordings/tests/test_public_recording_collection_projection.cpp b/core/recordings/tests/test_public_recording_collection_projection.cpp
index 66e8e6899..f88729951 100644
--- a/core/recordings/tests/test_public_recording_collection_projection.cpp
+++ b/core/recordings/tests/test_public_recording_collection_projection.cpp
@@ -1,4 +1,5 @@
 #include "PublicRecordingCollectionProjection.h"
+#include "PublicRecordingNativeMatchProof.h"
 #include "PublicRecordingIdentityRepository.h"
 #include "Database.h"
 
@@ -9,6 +10,19 @@
 
 int main()
 {
+    {
+        // Fixed contract vector shared with SuiteOSD matchNativeRecording().
+        const std::string rec = "rec_00000000000000000000000000000001";
+        const std::string path = "/video/Film/2026-10-09.20.15.1-0.rec";
+        const auto proof = publicRecordingNativeMatchProof("default", rec, path);
+        assert(proof == "93d8f5e187dd8d5ea1e45f5ce1451c799399b6c4db582084c2310eff5870d8f2");
+        assert(proof == publicRecordingNativeMatchProof("default", rec, path));
+        assert(proof != publicRecordingNativeMatchProof("other", rec, path));
+        assert(proof != publicRecordingNativeMatchProof("default", rec, path + "x"));
+        assert(proof != publicRecordingNativeMatchProof(
+            "default", "rec_00000000000000000000000000000002", path));
+    }
+
     Database db;
     assert(db.open(":memory:"));
     PublicRecordingIdentityRepository identities(db);
diff --git a/core/security/tests/test_public_recording_collection_security.cpp b/core/security/tests/test_public_recording_collection_security.cpp
index 729783a52..acdc97699 100644
--- a/core/security/tests/test_public_recording_collection_security.cpp
+++ b/core/security/tests/test_public_recording_collection_security.cpp
@@ -119,6 +119,43 @@ int main()
         assert(decision.rejection.statusCode == 401);
     }
 
+    // nativeMatch=1 is a projection option: the existing exact backend
+    // recordings.view admission decides, with and without it.
+    for (const std::string& target : {
+        std::string(Route) + "?backendId=backend-a&view=new&nativeMatch=1",
+        std::string("/api/v1/genres/recordings"
+            "?backendId=backend-a&genreId=crime&nativeMatch=1")})
+    {
+        {
+            SecurityHttpGateBrowserTestFixture fixture;
+            assert(fixture.grantRepository.ensureGrant(
+                fixture.actorId, Permission, "backend-a"));
+            assert(fixture.gate.evaluate(browserGet(fixture, target)).allowed);
+        }
+        {
+            SecurityHttpGateBrowserTestFixture fixture;
+            assert(fixture.grantRepository.ensureGrant(
+                fixture.actorId, "channels.view", "backend-a"));
+            const auto denied = fixture.gate.evaluate(browserGet(fixture, target));
+            assert(!denied.allowed && denied.rejection.statusCode == 403);
+        }
+        {
+            SecurityHttpGateBrowserTestFixture fixture;
+            assert(fixture.grantRepository.ensureGrant(
+                fixture.actorId, Permission, "backend-b"));
+            const auto denied = fixture.gate.evaluate(browserGet(fixture, target));
+            assert(!denied.allowed && denied.rejection.statusCode == 403);
+        }
+        {
+            SecurityHttpGateBrowserTestFixture fixture;
+            HttpServerRequest anonymous;
+            anonymous.method = "GET";
+            anonymous.path = target;
+            const auto denied = fixture.gate.evaluate(anonymous);
+            assert(!denied.allowed && denied.rejection.statusCode == 401);
+        }
+    }
+
     // M1 detail is authenticated and requires the same per-backend
     // recordings.view grant as the flat Recording collection.
     const std::string detail =
diff --git a/tools/tests/test_public_recording_collection_cache_wiring.py b/tools/tests/test_public_recording_collection_cache_wiring.py
index 2cbb05773..0832556ca 100644
--- a/tools/tests/test_public_recording_collection_cache_wiring.py
+++ b/tools/tests/test_public_recording_collection_cache_wiring.py
@@ -108,6 +108,24 @@ class RecordingCacheWiringTest(unittest.TestCase):
         self.assertIn("resolveOrCreatePage(", section)
         self.assertIn("projectPublicGenreRecordingCard(", section)
 
+    def test_detail_and_cards_share_one_native_match_proof_without_extra_reads(self):
+        source = (ROOT / "core/daemon/src/DaemonRuntimeInitialization.cpp").read_text()
+        self.assertNotIn("suiteosd-native-match/1", source)
+        detail = source.split("registerRecordingDetailLookup(", 1)[1].split(
+            "registerGenreCollectionLookup(", 1)[0]
+        self.assertIn("publicRecordingNativeMatchProof(", detail)
+        cards = source.split("registerRecordingCollectionLookup(", 1)[1].split(
+            "// M1: the same warmed backend cache", 1)[0]
+        # Folder leaf, folder recording, movie collection and New/Movies.
+        self.assertEqual(cards.count("addPublicNativeMatchProof("), 4)
+        self.assertNotIn("child.representativeRecording,\n                                entry", cards)
+        genre = source.split("registerGenreCollectionLookup(", 1)[1].split(
+            "registerEpgGenreLookup(", 1)[0]
+        self.assertEqual(genre.count("addPublicNativeMatchProof("), 1)
+        helper = source.split("bool addPublicNativeMatchProof(", 1)[1].split("\n}", 1)[0]
+        for lookup in ("find", "Repository", "Controller", "resolve"):
+            self.assertNotIn(lookup, helper)
+
     def test_startup_snapshot_stays_lightweight(self):
         source = (ROOT / "core/vdr/include/VdrSnapshotBuilder.h").read_text()
         startup = source.split("VdrSnapshot buildStartupSnapshot() const", 1)[1].split(
NP3B_EOF
cat > "$TMP/osd.patch" <<'NP3B_EOF'
diff --git a/docs/roadmap-native-performance-parity.md b/docs/roadmap-native-performance-parity.md
index 9e99cf2..5e33eac 100644
--- a/docs/roadmap-native-performance-parity.md
+++ b/docs/roadmap-native-performance-parity.md
@@ -15,6 +15,7 @@ Stand: 24.12.2026 – Maintainer-Auftrag. Teilroadmap zu OSD.PERF und MP.6.10f.4
 - NP.2a: prozessweiter Warmstart für New/Movies im bestehenden NativeHomeCache, höchstens zwei kompakte First-Page-Projektionen à 12 Karten. Gültiger Recording-Scope und identische Device-/Profil-/SSE-Fence zwingend, 5 Sekunden Proof wie im Webfrontend, Refresh vor Ablauf nur bei sichtbarer Rail. Bestehende Closed-Menu-Priming-Abfragen nutzen nun dieselbe Seitengröße; nur sechs Cover vorladen. Sichtbare exakte Cover direkt aus dem 32-MiB-Rastercache per nicht blockierendem Try-Lock (keine Dekodierung/HTTP bei Hit), normale Worker bei Miss. SSE Hello/Update/Gap/Resync/Disconnect, Grant-/Credential-/Profilwechsel, verspätete Readbacks, fehlende Proofs und Ablauf verhindern Wiederverwendung. Lokaler erweiterter Video-/Cache-Test PASS; yaVDR `make check-core-admin-http` und `NATIVE_HOME_PROJECTION_CACHE`, Video-/Cache-Regression für 4bf6d44 ebenfalls PASS (24.12.2026), kein Neubau/keine Installation. Plugin-Build und TV noch offen.
 - NP.2b: New, Movies, Genres, Ordner und Serien nutzen denselben prozesslokalen Projektionscache. Zusammengeführte Verzeichnis-/Serienseiten tragen nur bei vollständiger, durchgehend gleicher autorisierter Recording-Scope den Proof weiter; fehlende/abweichende Proofs bleiben online-only, ohne Änderung ihrer bisherigen HTTP-Darstellung. LRU höchstens fünf Seiten und insgesamt 256 Karten einschließlich verschachtelter Kinder, keine gekürzten Navigationstrees; größere Projektionen verbleiben im bisherigen Online-Pfad. Retention bis 60 Sekunden, aber Anzeige nur unter aktuellem maximal fünf Sekunden altem Proof aus einer tatsächlichen erfolgreichen autorisierten Aufnahmeabfrage im identischen Device-/Profil-/SSE-Kontext. Andere autorisierte Rails können diesen Proof erneuern; Cache-Hits verlängern ihn nicht. Bei Schließen nur bei abgelaufenem Proof und noch vorhandenem Working Set das bestehende Closed-Menu-Priming erneut anfordern. Erweiterter lokaler Cache-/Video-Test PASS; HTTP-Mock ergänzt um identische, abweichende und fehlende Proofs auf Folgeseiten, yaVDR `make check-core-admin-http` für 7b42a11 PASS (24.12.2026), kein Neubau/keine Installation. Plugin-Build und TV NOT_VERIFIED. EPG, persönliche History und beliebige Genre-/Ordner-Unterabfragen haben keinen entsprechenden aktuellen Device-Proof; ihre bestehenden Ladepfade bleiben unverändert. Große Ordner/Serien und der Aufnahmenbrowser verbleiben für die kompakte Darstellung in NP.3; keine nachgewiesene Performance-Parität.
 - NP.3a: native Aufnahmebrowser-Karten vom bisherigen Einzelworker auf höchstens vier sichtbare Jobs (Home-Fallback weiterhin einer) erweitert; fokussierte Karte zuerst, identische Dateinamen nicht erneut enqueuen. Bereits exakt lokal gematchte Metadaten aus Genreabfrage, Detailansicht und Home-Detailreadback in vorhandenen 48-Einträge-/16-MiB-RecordingMeta-Arbeitscache übernehmen. Artwork-only-Read bei diesen bereits bestätigten Bindungen via bestehender autorisierter Recording-Artwork-API, keine erneute Titel-/Detailabfrage; kein Cachehit allein auf älterem Metadatenstand. Neu bestätigte exakte Detail-Referenzen dürfen vorhandene browsergroße Raster im bestehenden 32-MiB-PrivateArtworkCache wiederverwenden (eigene Variante, unveränderte Cache-Control-/Epoch-/Credential-Grenzen). Lokaler Worker-/Identitäts-/Video-/Cache-Test PASS; vollständiger Plugin-Build und reale TV-Abnahme offen. Unbekannte native Aufnahmen brauchen weiterhin die kanonische Suche und exakte Detailprüfung; Serien-/Genre-/Ordner-Bulkpfade ohne per-Karte-Identitätsauflösung bleiben NP.3b. Keine Titelheuristik zur Wiedergabe-/Löschbindung, kein neuer Grant oder Core-Endpunkt.
+- NP.3b Core-Vertrag (Patch gegen Core 180843b24): opt-in `nativeMatch=1` liefert den bestehenden Detail-Nachweis `nativeMatchProof` in Genre-/Serien-Genre-, Ordner-, New-, Movies- und Filmreihen-Aufnahmekarten; ohne Parameter unverändert, keine neuen Grants, Endpunkte oder Cache-Zulassungen. Fokussierte Core-Regressionen und `make daemon` in der Entwicklungsumgebung PASS; yaVDR, CI und reale Abnahme NOT_VERIFIED. SuiteOSD-Anbindung (N+1-Entfall) noch offen.
 - Die neue Teilroadmap erweitert die bereits freigegebene Performance-Vorgabe; sie ersetzt nicht die bestehenden Sicherheits-, API-, Layout-, Wiedergabe- oder Abnahmeregeln.
 
 ## Tatsächlicher Unterschied zum Webfrontend
NP3B_EOF

# apply_patch DIR BRANCH SHA PATCH
apply_patch() {
    cd "$1" || { echo "FEHLER: Verzeichnis fehlt: $1"; return 1; }
    top="$(git rev-parse --show-toplevel)" || return 1
    [ "$top" = "$(pwd -P)" ] || { echo "FEHLER: $1 ist nicht die Checkout-Wurzel"; return 1; }
    branch="$(git rev-parse --abbrev-ref HEAD)"; head="$(git rev-parse HEAD)"
    echo "Checkout=$top Branch=$branch HEAD=$head"
    [ "$branch" = "$2" ] || { echo "FEHLER: erwarteter Branch $2"; return 1; }
    [ "$head" = "$3" ] || { echo "FEHLER: erwarteter Commit $3"; return 1; }
    if git apply --reverse --check "$4" 2>/dev/null; then
        echo "Patch ist bereits angewendet."; return 0
    fi
    files="$(git apply --numstat "$4" | cut -f3)"
    dirty="$(git status --porcelain -- $files)"
    [ -z "$dirty" ] || { echo "FEHLER: lokale Änderungen an Patch-Dateien:"; echo "$dirty"; return 1; }
    git apply --check "$4" || { echo "FEHLER: git apply --check"; return 1; }
    git apply "$4" || { echo "FEHLER: git apply"; return 1; }
    echo "Patch angewendet."
}

apply_patch "$CORE_DIR" work/public-metadata-artwork 180843b2430586a29900fee4771eec83d39cab89 "$TMP/core.patch" || {
    rm -rf "$TMP"; echo "ERGEBNIS: CORE_NICHT_ANGEWENDET"; exit 1; }

failed=""
run() { echo "== $*"; "$@" || failed="$failed [$*]"; }
cd "$CORE_DIR" || exit 1
run git diff --check
for target in test-public-recording-collection-api test-public-recording-genre-api \
    test-public-recording-collection-projection test-public-recording-collection-security \
    test-public-recording-identity-repository test-public-recording-playback-target-resolver \
    test-genre-browser-controller test-daemon-runtime-modularity; do
    run make "$target" BUILD_DIR="$CORE_DIR/.build/np3b" OBJECT_CACHE_DIR="$CORE_DIR/.build/obj"
done
run python3 tools/check_public_v1_openapi.py
run python3 -m unittest discover -s tools/tests -p test_public_v1_openapi.py
run python3 tools/tests/test_public_recording_collection_cache_wiring.py
# Nur bauen: getrennte Ausgabe, vorhandener Objekt-Cache, keine Installation.
run make daemon BUILD_DIR="$CORE_DIR/.build/np3b" OBJECT_CACHE_DIR="$CORE_DIR/.build/obj"

roadmap="NICHT_ANGEWENDET"
apply_patch "$OSD_DIR" work/mediaplayer-library 71f3a014e065ade13f0b8e47dea9173c78b72b34 "$TMP/osd.patch" && roadmap="OK"
rm -rf "$TMP"

echo
echo "SUITEOSD_ROADMAP=$roadmap"
if [ -z "$failed" ]; then
    echo "ERGEBNIS: CORE_PATCH_ANGEWENDET, TESTS_UND_BUILD_PASS"
else
    echo "ERGEBNIS: CORE_PATCH_ANGEWENDET, FEHLGESCHLAGEN:$failed"
fi
)
