# Image Gallery changelog

Notable user-visible changes to the optional VDR-Suite Image Gallery
(`image`, Debian package `vdr-suite-addon-image`) are recorded here.
The add-on manifest version and the shared VDR-Suite Debian package version
are distinct.

## [Unreleased]

## 0.1.0 — 2026-11-28

First functional Image Gallery release. Merged into VDR-Suite main on
2026-11-27 via [PR #567](https://github.com/hotzenplotz5/vdr-suite/pull/567).

### Added

- Optional photo gallery with a dedicated Pictures tab after Search Timers.
- Named, configurable local photo sources, including mounted NAS directories;
  add, edit and remove sources in the add-on settings. Ubuntu/yaVDR starts
  with `/srv/picture` unless a saved source configuration exists.
- Folder browsing with covers, natural sorting and Unicode filenames.
- Responsive dark photo grid, paginated for larger folders, and a
  three-dimensional Cover Flow carousel with dimmed neighboring photos,
  reflections and a highlighted selection.
- Mouse, touch and keyboard/D-pad navigation; locally remembered view
  preferences and selection preservation when switching views.
- Fullscreen photo viewer with previous/next, rotation, zoom and photo
  information; changes never modify the original files.
- Slideshow with start/pause, interval and repeat preferences and next-photo
  preloading.
- Media Home **Discover pictures** rail with the camera artwork as the
  permanent **My pictures** shortcut and up to nine randomly sampled previews.
  Selecting a preview opens the gallery viewer at that photo.
- German and English interface labels.

### Performance and integration

- Lazy thumbnail loading through the existing FFmpeg artwork preview
  infrastructure, with a separate gallery cache, 896-pixel preview profile
  and EXIF orientation handling.
- Up to 80 grid tiles per page and bounded carousel/discovery work.
  Original photo bytes are requested only on demand, with a 64 MiB limit
  per original.
- Public API v1 endpoints for activation, source settings, library browsing,
  thumbnails and originals, using existing backend-scoped authorization.
- Read-only access confined to configured roots. No new database, service,
  Backend Agent requirement, Image Next dependency or network polling.
- Separate optional Debian package; installation does not activate the add-on
  automatically.

### Related Media Home improvements

- Picture discovery follows all other media rails and precedes the backend
  inventory.
- Inventory now shows free recording storage, recording count, channels,
  timers and a browser-local clock/date instead of Snapshot and Events.
  Free recording storage comes from the selected VDR backend's existing
  RESTfulAPI status, not the web server's filesystem.

### Release and verification

- Release source: [88527b9](https://github.com/hotzenplotz5/vdr-suite/commit/88527b9bb3178c450764223c68bda56b96ee5b24).
- [Main regression CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46002674174)
  and [package CI](https://github.com/hotzenplotz5/vdr-suite/actions/runs/46002674094)
  passed on the identical pre-merge source tree, including all 23 package jobs.
- Maintainer's live yaVDR desktop-browser acceptance confirmed the grid,
  carousel, Home rail and updated inventory.
- First Daily-PPA publication confirmed by the maintainer for Ubuntu 24.04
  Noble and 26.04 Resolute (amd64). The Resolute source version is
  `0.14.1-1~exp2~daily2+202611272207+r3462+g88527b9bb~ubuntu26.04.1`.
  [Daily PPA](https://launchpad.net/~hotzenplotz5/+archive/ubuntu/vdr-suite-daily).
- Dedicated installation/readback of the published Image Gallery package
  and actual TV/CEF device acceptance remain unverified.

### Current scope

Local-first browser gallery. Remote-backend photo transport is not implemented
in this release; native Image Next and SuiteOSD integrations remain independent.
See the [README](README.md) for setup, API and development details.
