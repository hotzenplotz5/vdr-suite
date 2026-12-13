# VDR-Suite

![VDR-Suite logo](web/frontend/logo-vdr-suite.svg)

**A modern Web interface and control plane for [Video Disk Recorder (VDR)](https://www.tvdr.de/).** Browse TV channels and EPG, discover and manage recordings, use supported Live TV/recording playback, and connect first-party or external clients through bounded APIs. **VDR stays in charge of native recording, tuner, timer and plugin execution.**

## Start here

| I want to… | Open |
| --- | --- |
| See what VDR-Suite can do | [Feature overview](docs/project-status-dashboard.md) |
| **Install on Ubuntu / set up the first admin / configure VDR-Suite** | **[Erste Schritte nach der Installation (Deutsch)](docs/erste-schritte-nach-installation.md)** |
| Install and test the HbbTV stack | [HbbTV installation](docs/hbbtv-installation.md) |
| Explore an existing server or find the installation status | [Getting started](docs/getting-started.md) |
| Compile and test from a clean checkout | [Developer quickstart](docs/development/quickstart.md) |
| Contribute a change | [Contributing](CONTRIBUTING.md) |
| Build a client | [Public API guide](api/README.md) and [partial OpenAPI](api/openapi.json) |
| Understand architecture and roadmap | [Documentation home](docs/index.md) |

**Deutsch:** [Erste Schritte nach der Ubuntu-Paketinstallation](docs/erste-schritte-nach-installation.md) · [HbbTV installieren](docs/hbbtv-installation.md) · [Projektüberblick](docs/project-overview.de.md) · [Dokumentationsübersicht](docs/index.md)

**Ubuntu installation (experimental):** a maintainer-operated [VDR-Suite test PPA](https://launchpad.net/~hotzenplotz5/+archive/ubuntu/vdr-suite) and an active [Ubuntu/Debian packaging documentation](packaging/README.md) exist. These are **not a generally supported production installer or a verified in-place migration for existing yaVDR/manual installations**. Check the actual PPA package versions and platform/ABI compatibility before installing. Start with **[Erste Schritte nach der Installation](docs/erste-schritte-nach-installation.md)**; see also [packaging status](packaging/README.md) and the [deployment contract](docs/development/install-runtime-deployment-reliability.md).

Public API v1 F1–F7 is source-integrated on `main`; final F8 acceptance is open. See the [API guide](api/README.md). Music and IPTV are independent add-on workstreams, not prerequisites for this release. The [Music add-on](addons/music/README.md) is source-integrated ([merged PR #569](https://github.com/hotzenplotz5/vdr-suite/pull/569)); its packaging and real-runtime acceptance are tracked separately in its [roadmap](addons/music/ROADMAP.md). IPTV remains a separate development workstream ([PR #568](https://github.com/hotzenplotz5/vdr-suite/pull/568)).

## What you get

- **Live TV and programme guide:** Channels, EPG, metadata and playback on supported client/source combinations.
- **Recordings:** browse/search, metadata and artwork, supported playback profiles, and VDR-native editing boundaries.
- **Home and discovery:** Now/Next, recently recorded, film/genre and series browsing.
- **Recording plans:** backend-aware TimerIntent/TimerAssignment orchestration and protected VDR-native actions.
- **Secure clients:** persistent identities, server-enforced permissions, Device pairing and versioned Public-v1 contracts.
- **Multi-backend architecture:** Suite control plane and bounded Backend Agent instead of exposing plugin-provider URLs to every client.

For accepted scope versus ongoing/hardware-gated work, see the [feature dashboard](docs/project-status-dashboard.md) and [Current State](docs/CURRENT.md). **Merged source does not prove a particular machine or television is running that build.**

## Web and TV clients

The browser frontend lives in this repository under `web/frontend/`. The separate [Samsung Tizen client](https://github.com/hotzenplotz5/vdr-suite-samsung) and [VDR-Suite VIDAA client for Hisense televisions](https://github.com/hotzenplotz5/vdr-suite-vidaa) have their own installation, testing and real-TV acceptance status. It is not implied that an arbitrary TV already supports picture, sound, seeking or subtitles.

### Native VDR output and appliance development

- [VDR Suite OSD](https://github.com/hotzenplotz5/vdr-plugin-suiteosd) — native local-VDR television interface; distinct from the remote Samsung and VIDAA clients. Original code is [GPL-3.0-or-later](https://github.com/hotzenplotz5/vdr-plugin-suiteosd/blob/main/LICENSE); see its repository for hardware acceptance and supported scope.
- [VDR-Suite OS](https://github.com/hotzenplotz5/vdr-suite-os) — Ubuntu-based appliance development with HTPC and server profiles. See its repository for installer and package status.

### Screenshots — VDR-Suite Web frontend

#### Home — Was läuft jetzt / Now & Next

![VDR-Suite Web Home — Live TV, Now & Next and Was läuft jetzt](docs/media/web-home.png)

*Real capture of the VDR-Suite Web Home showing the current channel, programme information and “Was läuft jetzt”.*

#### Aufnahmen — Recording details

![VDR-Suite Web frontend — recording detail view](docs/media/web-recording-details.png)

*Real capture of the recordings detail view. This detail screen was chosen over the recording list to illustrate the UI.*

#### EPG — Zeitleiste / Timeline

![VDR-Suite EPG — programme timeline](docs/media/web-epg-timeline.png)

*Real capture of the EPG timeline with scheduled programme information.*

#### HbbTV

![VDR-Suite — HbbTV view](docs/media/web-hbbtv.png)

*Operator-supplied screenshot of the HbbTV view in VDR-Suite.*

#### OSDTeletext — Videotext

![VDR-Suite — OSDTeletext view](docs/media/web-osdteletext.png)

*Operator-supplied screenshot of the OSDTeletext interface.*

**Hisense VIDAA television:** **📷 Foto fehlt** — App running on a real TV. [Capture instructions](docs/screenshots.md#6-hisense-vidaa-tv).

These five Web captures illustrate the interfaces, not independently verified installed build identity, HbbTV interoperability or audio, seeking, subtitle or playback acceptance. Please redact private data and confirm that any visible programme artwork can be published before contributing further captures.

## How the pieces fit

```text
Web / TV / external clients
   -> VDR-Suite API and authenticated streaming gateway
   -> Suite daemon: identity, authorization, models, orchestration
   -> Backend Agent and explicitly owned private providers
   -> VDR native runtime
```

VDR remains authoritative for native devices, schedules, timers, recordings and OSD. Plugin access (RESTfulAPI, SVDRP, Streamdev, SuiteBridge, TVScraper) stays behind adapter boundaries; it does not automatically become a public contract.

## Optional add-ons

[Media Tools](addons/media-tools/README.md) · [Image Gallery](addons/image-gallery/README.md) · [Music](addons/music/README.md) · [Add-on overview](addons/README.md)

Source integration, package availability, activation and real-device acceptance are separate; consult the corresponding add-on documentation.

## For developers

[Media Tools: Installationsvoraussetzungen und sichere Backend-Agent-Diagnose (yaVDR)](docs/media-tools-installation.md).

Start with the [clean-checkout quickstart](docs/development/quickstart.md), then [Developer Onboarding](docs/development/developer-onboarding.md), the [current architecture](docs/development/current-architecture-state.md), [ADRs](docs/adr/index.md) and [source-tested API](api/README.md). The repository's detailed rules for automated changes are in [AGENTS](AGENTS.md), not prerequisites to *reading* or *trying* the project.

Phases 64–69 are completed within their historically accepted scopes. The next strict numbered phase is Phase 70; [current status](docs/CURRENT.md) and [roadmap](docs/planning/roadmap.md) distinguish later R2 work from original Phase-69.F compatibility acceptance.

## Project status and decision sources

[CURRENT](docs/CURRENT.md) is the **sole repository authority for volatile operational status**; always verify current GitHub refs and the installed runtime separately. [New Chat Handoff](docs/NEW-CHAT-HANDOFF.md) explains how to resume active repository work without mistaking historical checkpoints for current implementation.

**A chat discussion is not a binding VDR-Suite project decision** until represented by the appropriate repository ADR, roadmap, status or accepted implementation contract.

## License and publication status

The maintainer has selected **`GPL-3.0-or-later` for original VDR-Suite code they are authorized to license**, subject to the documented provenance boundaries; see [LICENSE](LICENSE). See the [GPLv3 compatibility and copyright review](docs/gplv3-compatibility-audit.md) and [publication readiness](docs/publication-readiness.md), also covering GitHub About metadata and verified product screenshots. Publicly readable source code is not by itself a redistribution permission.
