# Image Gallery – optional VDR-Suite add-on

[Changelog](CHANGELOG.md) · [Roadmap](ROADMAP.md) · [Package metadata](../../modules/image/addon.json)

Local-first gallery for the browser and CEF frontend. No running VDR, Backend Agent or Image Next plugin is required. Remote backend transport is a later integration, not implemented here.

## Local installation and configuration

The optional `vdr-suite-addon-image` Debian binary package stages its UI separately from the daemon. Its Core handler is compiled into the daemon. Installation does not enable the gallery; enable it in Settings → Add-ons → Image Gallery. Add named local directories or mounted NAS paths there. On Ubuntu the initial source is `/srv/picture`; saved sources, including an explicitly empty list, take precedence. Sources are stored next to the daemon database in `image-sources.tsv`. The daemon needs read access to the selected directories. Originals are never modified.

Home shows a horizontal picture rail after all other media rails (including delayed rails) and before the backend inventory with a permanent gallery/folder shortcut using the approved camera artwork from `assets/gallery-camera.webp` and up to nine randomly sampled local photos. The sample is refreshed on entering Home, uses preview URLs, and opens the existing gallery viewer at the selected photo. Discovery is best-effort and bounded (64 folders, 8192 directory entries total, 1024 per folder, depth 12); it is not a uniform sample of an unbounded library. No polling or index is introduced.

The browser loads the gallery runtime only when enabled and available. Grid and Cover Flow, keyboard/D-pad, mouse/touch navigation, fullscreen rotation/zoom/info, slideshow and device-local display preferences are implemented; actual TV/CEF visual acceptance is pending. Thumbnails use the shared FFmpeg artwork preview implementation with a separate cache directory and 896px profile. FFmpeg is recommended for the standard formats. HEIC/HEIF uses the separately packaged libheif/libjpeg helper, decoding the primary still image (including tiled images and HEIF rotation/mirroring) under fixed process and pixel limits. Fullscreen HEIC/HEIF requests the existing preview route with `variant=fullscreen`: a browser-compatible JPEG of up to 3840px on the longest side and 2 MiB, without upscaling. Grid, Home and HEIF next-photo preload keep the 896px/256 KiB thumbnail profile; an unavailable fullscreen derivative falls back once to that thumbnail. The two derivatives have separate content-addressed cache keys and retain the existing cache bound. The original photo API continues to return unmodified bytes. This is higher-resolution SDR JPEG, not HDR display. A missing HEVC decoder or invalid image reports an unavailable preview rather than displaying a partial tile. Unsupported or unavailable previews do not substitute full originals. A single original is limited to 64 MiB. The gallery does not recursively enumerate arbitrary mounts.

## Public API v1

All gallery endpoints use the existing Core HTTP authorization path. The existing addon administration permission protects settings and activation; existing backend-scoped recording-view permission is used for read-only gallery access. No new role, database, Agent channel or polling loop is introduced.

| Method | Path | Purpose |
| --- | --- | --- |
| GET/POST | /api/v1/addons/image/activation | Existing audited desired-state and revision contract |
| GET/POST | /api/v1/addons/image/sources | Admin-only local source configuration |
| GET | /api/v1/addons/image/library | Enabled state and source IDs/titles; optional `sample=1` returns up to nine source-relative photos |
| GET | /api/v1/addons/image/browse | Current source-relative folder entries and covers |
| GET | /api/v1/addons/image/preview | Bounded JPEG preview |
| GET | /api/v1/addons/image/photo | Original bytes on demand |

GET requests carry `backendId`; browse/preview/photo also carry `sourceId` and `path`. The provider confines relative paths to configured roots. Admin source mutation uses the same percent-encoded TSV snapshot pattern as the source editor. Absolute source roots are returned only to administrators. Only local backend requests are implemented.

## Development / staging

The add-on owns `include/`, `src/`, `tests/` and `assets/` here. Its browser runtime remains in [`web/frontend/modules/image-gallery.js`](../../web/frontend/modules/image-gallery.js), and its metadata-only manifest stays in [`modules/image/`](../../modules/image/README.md). The daemon, shared API, permission model and installed file paths are unchanged.

`make stage-image-gallery-runtime DESTDIR=/isolated/root PREFIX=/usr` stages the metadata, gallery UI and libheif/libjpeg decoder in an explicitly selected isolated destination. Building requires pkg-config, libheif and libjpeg development files; the runtime needs a HEVC decoder for libheif (e.g. libheif-plugin-libde265 where separately packaged). The helper is installed to /usr/libexec/vdr-suite/addons/image/vdr-suite-heif-preview for PREFIX=/usr. The UI-only staging target remains available to plugin-only packaging tests. The ordinary base install excludes the UI. The generic `make stage-addon MODULE=image ...` and `make build-addon-deb MODULE=image ...` remain **metadata-only** contracts; they are not functional gallery package builds. See [Image module rules](../../modules/image/AGENTS.md), [ADR-0069](../../docs/adr/ADR-0069-optional-addons-and-source-packaging.md) and the [roadmap](ROADMAP.md). Metadata retains the existing inert manifest schema and does not grant rights or register arbitrary executable code.

### Read-only HEIC/HEIF diagnostics

The helper explicitly initializes libheif's dynamic plugins and honors the
distribution's linker flags. Check the actual installed helper without
needing a private photo:

```sh
/usr/libexec/vdr-suite/addons/image/vdr-suite-heif-preview --decoder-info
```

`HEVC_DECODER=AVAILABLE` means libheif can find a registered HEVC decoder,
not that every image decodes or that the daemon's service environment is
identical. For a known failing local photo, invoke the helper directly
with that file path as its only argument and discard stdout (the JPEG);
libheif's error code and message are on stderr. The existing daemon preview
runner suppresses stderr, so a failed browser preview alone does not
expose the library error in the journal. Originals are unchanged. Where
the distro splits plugins, include the actual HEVC decoder plugin and its
dependencies, not just libheif and libjpeg.

Focused tests: `test-addon-image-heif`, `test-addon-image-catalog`, `test-addon-image-local-browse`, `test-addon-image-source-settings`, `test-addon-image-api`, `test-addon-image-gallery-frontend`. Full CI, actual package installation/upgrade and device acceptance must be recorded separately. No live installation is part of this work.
