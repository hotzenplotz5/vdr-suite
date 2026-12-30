# IPTV.6f — XMLTV publication contracts (ExtEPG and epgd)

Source investigation: 2026-12-27. Scope: documented upstream behavior, not an installed-backend acceptance or new implementation. Suite baseline `1b148483614f4b2b3253e120de46325c1f027099`; root AGENTS.md blob `192692601f1519ea95d2fda1981556f3f14540eb` unchanged; no addons or addons/iptv subordinate AGENTS.md found. No runtime, IPTV.2b, packaging, database or permission changes.

## 1. Verified upstream references

- [Zabrimus/epgd-plugin-xmltv at 713753b](https://github.com/Zabrimus/epgd-plugin-xmltv/tree/713753b5a99335394c2d26ea54248883164c441d), [README](https://github.com/Zabrimus/epgd-plugin-xmltv/blob/713753b5a99335394c2d26ea54248883164c441d/README.md), [implementation](https://github.com/Zabrimus/epgd-plugin-xmltv/blob/713753b5a99335394c2d26ea54248883164c441d/xmltv.cpp#L245-L560), [source name/version](https://github.com/Zabrimus/epgd-plugin-xmltv/blob/713753b5a99335394c2d26ea54248883164c441d/xmltv.h), [external-ID schema patch](https://github.com/Zabrimus/epgd-plugin-xmltv/blob/713753b5a99335394c2d26ea54248883164c441d/patches/epgd-dat-extend-externalid.diff).
- [horchi/vdr-epg-daemon 1.4.42, 87cb189](https://github.com/horchi/vdr-epg-daemon/tree/87cb1899c478c2a4e7a99c810117b6cf751407d0), [history](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/HISTORY.h#L27-L43), [signal setup](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/main.c#L208-L211), [update loop](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/update.c), [map reload](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/channelmap.c#L20-L89), [map format](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/configs/channelmap.conf), [configuration and merge documentation](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/README.md).
- [horchi/vdr-plugin-epg2vdr 1.2.35, e4390fd](https://github.com/horchi/vdr-plugin-epg2vdr/tree/e4390fdc0e3c52b0e02909f0c07f35b414b6bf8a), [SVDRP documentation](https://github.com/horchi/vdr-plugin-epg2vdr/blob/e4390fdc0e3c52b0e02909f0c07f35b414b6bf8a/README#L137-L153), [VDR update implementation](https://github.com/horchi/vdr-plugin-epg2vdr/blob/e4390fdc0e3c52b0e02909f0c07f35b414b6bf8a/update.c).
- MLD-6 meta-mld, wrynose-ng head observed `8b34d35c017bf9de2493c409ead69b587b1ea56f`: [actual channelmap update script](https://gitlab.com/MLD-6/meta-mld/-/blob/8b34d35c017bf9de2493c409ead69b587b1ea56f/meta/recipes-multimedia/epg-daemon/files/epgd-channelmap-update.sh), [epgd recipe](https://gitlab.com/MLD-6/meta-mld/-/blob/8b34d35c017bf9de2493c409ead69b587b1ea56f/meta/recipes-multimedia/epg-daemon/epg-daemon.bb), [XMLTV recipe](https://gitlab.com/MLD-6/meta-mld/-/blob/8b34d35c017bf9de2493c409ead69b587b1ea56f/meta/recipes-multimedia/epgd-plugin-xmltv/epgd-plugin-xmltv.bb). The recipe labels epgd 1.4.40+git and uses AUTOREV; the XMLTV recipe builds against epgd source with both SRCREVs AUTOREV, links zlib and depends on gzip. This is packaging evidence, not the exact installed versions.
- [ExtEPG server fork b4b5ac6](https://github.com/hotzenplotz5/extepg-server/tree/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d), [HTTP insertion](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/src/main/java/extepg/rest/InsertXmltvEpg.java), [mapping and merge semantics](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/README.md). Suite existing [extepg.py](https://github.com/hotzenplotz5/vdr-suite/blob/1b148483614f4b2b3253e120de46325c1f027099/addons/iptv/extepg.py), blob `8497bdb4622d2ff32436778d4552a4aad0074ca1`.

## 2. epgd XMLTV data and identity

The importer is the epgd shared library libepgd-xmltv.so, not the VDR epg2vdr plugin. Its fixed source is `xmltv` (XMLTV_VERSION 0.0.1 is not a sufficient feature fingerprint). It reads a single configured `xmltv.input` (local file or HTTP(S)); optional `xmltv.getdata` runs before import and a nonzero script status aborts. For the inspected commit, plain XML and gzip are detected by contents, not suffix; gzip support was added in that commit. Earlier packages must not be assumed to have it. Use plain XML as the compatible candidate unless the capability is confirmed. Day 0 handles the complete input; other days are skipped.

Channelmap grammar is source:external-ID[:merge[:vps]] = native-VDR-channel-ID(s). A mapped XMLTV ID is matched exactly to the programme channel attribute after transformation. Source is fixed, unlike ExtEPG's per-provider src. Multiple Suite providers therefore require one coordinated combined XMLTV input, provider-qualified collision-free stable IDs, rewritten channel definitions/programme references, and a mapping to verified native VDR IDs. Do not silently replace another owner's input or exceed the installed schema: the upstream patch expands fileref.extid and channelmap.extid from 10 to 50. Inspect actual schema and compatible clients; don't assume all installations have the patch or edit/migrate the schema automatically. If needed, design deterministic compact IDs and collision checks in IPTV.6g/j. Preserve foreign feed data. Eismann can help propose mappings, not import data.

epgd merge values: 0 no DVB merge, 1 leading (default for external sources), 2 fallback, 3 fallback with replacement pictures. DVB source defaults to 0; VPS setting is separate (1.4.40 support, epg2vdr >= 1.2.33 for default VPS on timers). Do not apply ExtEPG's source ordering as if it were the same merge model. Existing DVB EIT, manual mappings, other sources and priorities stay authoritative. Native ID and timer stability matter; the 1.4.38 history also records a timer reassignment fix.

## 3. Paths, import trigger and hash

Resolve the effective daemon configuration directory (-c), plugin directory (-p), configured input and service identity; channelmap is in that config directory. Defaults /etc/epgd and /var/cache/epgd are examples only. CachePath may be overridden by the database/web UI cachePath parameter, especially in the current 1.4.41+ settings model. Do not infer the effective path from distro name. The configured acquisition hook may overwrite published bytes; integration must cooperate with that owner.

Scheduled epgd updates or SIGHUP trigger external EPG acquisition and merge (not a source-specific trigger). epg2vdr UPDATE loads new data from the database into VDR, RELOAD drops and reloads all EPG; neither imports XMLTV. Avoid RELOAD as the routine path. Verify native EPG readback after asynchronous processing.

Xmltv::processDay hashes the decompressed XML with std::hash<string> in hexadecimal. Local input uses input-path.hash; HTTP uses effective CachePath/xmltv/input.hash. Identical digest skips mapping processing, irrespective of fullupdate. The hash is not a stable cryptographic identity across builds; Suite SHA-256 checkpoints stay independent. Missing/empty input returns success without publishing; corrupt gzip and failed script/download return failure. Per-mapping parse failure increments rejected but the loop can still write the hash and return success; per-channel commits mean this is not an all-or-nothing transaction. Interrupt prevents the final hash write. A matching hash or success status alone is not proof of complete import. Preserve last-good input on failed/partial acquisition, check per-channel coverage and native events; no destructive database cleanup.

Channelmap changes and XSL edits are not part of the XML hash. For a mapping-only update the upstream README identifies removing the corresponding hash as a way to reimport; coordinate targeted invalidation with the actual owner when mapping is committed and reload confirmed. Never indiscriminately delete hashes or other sources' files. XSL is initialized on daemon startup; editing it is not part of routine integration.

## 4. Reload without restart and MLD ownership

1.4.38 (24 December) introduced channelmap reload without restart; in the inspected 1.4.42, SIGURG is wired to the settings/cache/map trigger, handled in the standby loop. reloadChannelmap checks a content stamp, loads the current map, applies database mapping changes, and schedules an update in 10 seconds when changes exist. SIGHUP is the separate EPG trigger. Do not conflate sending a signal with successful reload. Validate version and supported service control, wait for the map application before retrying import, and coordinate with the XML hash. Syntax errors don't replace the DB map in the inspected version. Pre-1.4.38 behavior and backports need explicit verification; no speculative daemon restart, no global EPG clear. Upstream web editing additionally preserves previous map as .bak; do not race that writer.

MLD's inspected epgd-channelmap-update.sh is an active writer:
- It handles installed xmltv/tvm/sngtv plugins by default (or an explicitly selected source), with environment-selectable configuration, channel list, map, plugin and helper paths. Defaults include /etc/epgd/epgd.conf, /etc/vdr/channels.conf, /etc/epgd/channelmap.conf and /usr/lib/epgd/plugins.
- ChannelmapCount defaults to 30. The desired set is first N non-group, nonempty lines of channels.conf. Existing matching source rows are retained within that set (first row per target), merge values aligned when a third colon field exists; mappings outside the set are removed, missing ones appended from candidates. XMLTV candidates use epgd-channelmap; aliases can supplement candidates. Foreign source lines and comments survive, but the vdr source may also be maintained if XMLTV is selected or vdr rows exist.
- Merge defaults xmltv=1, tvm=2, sngtv=3; per-source positive numeric config overrides (the script does not enforce the upstream maximum). This is not a generic append-only mapping API; multi-target rows are not parsed as an independent target set by the script. It writes the resulting contents back by shell redirection, not atomic rename; no cross-writer lock is evident. It defaults to restarting epg-daemon with errors ignored, --no-restart suppresses that action. Calling the script is **not** a safe general publication/reload or proof of import.
- Therefore do not blindly append Suite-owned xmltv rows to an MLD-generated map or invoke that script as a generic adapter. Establish a single map owner/coordinated integration with MLD (including preservation beyond its selection limit, manual and foreign entries and web edits) before enabling writes; use existing permissions and configured paths. If no compatible integration is available, retain the existing EPG service and explain the unavailable publication operation rather than changing global behavior. Inspect actual installed script, revision, effective settings and service unit on MLD/yaVDR.

## 5. Existing ExtEPG workflow and next slice

| Concern | ExtEPG (existing) | epgd candidate |
| --- | --- | --- |
| Input | filtered XML passed via loopback POST /extepg/insertxmltvepg?src=iptv-<source-id>; server calls insert_xml | one configured XML file/URL through fixed xmltv plugin |
| Identity | distinct per-source namespace; verified native bindings and mapping preview | stable qualified external IDs inside one shared source; protect existing provider rows/feed |
| Refresh | provider fetch or local input, preview digest, scoped last-good/coverage check and scheduled unchanged-body suppression | atomic input replacement after complete validation, serialized owner-managed map update, targeted hash handling and supported asynchronous import |
| Authority | ExtEPG server owns database and mapping; source 1 defines grid, later ones add detail | epgd owns merge/DB; epg2vdr owns VDR readback; native VDR scheduling unchanged |
| Evidence | Suite checkpoint, HTTP acceptance and native readback are distinct | file publication, mapping reload, import and native readback are four distinct outcomes |

Reuse extepg.py's private source acquisition, SSRF protections, revision/activation-scoped preview, atomic checkpoint, provider-qualified verified bindings, timezone/shift and coverage checks; do not duplicate fetching, jobs, or scheduling. The existing HTTP route, source names and ExtEPG behavior remain unchanged. The shared abstraction needs to separate normalized guide validation from backend-specific serialization; ExtEPG mapping/XML IDs must not leak into a different backend without explicit projection. Preserve valid events for other sources; no direct SQL, new privilege or service requirement.

Next: IPTV.6g common guide design, then 6h–l as already planned. Required focused fixtures include independent provider ID collisions and length limits, manual/foreign channelmap rows and priorities, MLD first-N removal and concurrent writers, unchanged XML vs changed map/hash, corrupt/empty/partial input, rejected channels despite hash, restart-free reload ordering, DVB EIT and timer preservation, DST and provider switching. Installed versions/schema, effective paths/permissions, signal handling, source-owner coordination and native EPG/timer/recording acceptance on MLD and yaVDR remain NOT_VERIFIED. No installation or daemon build in this source-only investigation.

Status: IPTV.6f source-contract investigation complete; runtime backend support NOT_IMPLEMENTED / NOT_VERIFIED. No change to IPTV.2b.

## 6. Common guide administration and publication boundary (IPTV.6g / 6i)

Design and source implementation checkpoint, 27.12.2026. Baseline
`7365e52a849ec7d52546df51be67a5a675e3a015`. No new user-visible API,
storage schema, worker, service, permission, or deployment.

### Common owner and identity

- The existing guide settings and native VDR EPG owner are the administration
  and readback boundaries. DVB EIT stays enabled/authoritative as configured;
  the external guide is optional and its merge policy belongs to the chosen
  backend. Do not copy external events into a separate Suite event store or
  invent new event IDs for timers. API v1 reads existing native event IDs;
  timer, recording and playback owners remain unchanged.
- Common input: backend ID, source identity/revision, verified native channel
  identity, explicit provider XMLTV key and shift. The provider key is scoped
  to its source; equal keys in different sources need not describe the same
  station. Existing IPTV bindings use verified native IDs, unique playlist
  hints and explicit guide overrides. IPTV.2b catalog suggestions are not
  automatically authoritative guide bindings, and feed IDs need a verified
  projection to actual XMLTV keys. Manual guide overrides retain precedence.
  The current executable scope is IPTV; for DVB reuse the native channel
  inventory and existing mapping owner, never fabricate IPTV TIDs or
  reassign DVB IDs. DVB administration UI and a verified DVB mapping input
  are future integration work, not claimed by this slice.
- Acquisition, strict XMLTV parse/filter, UTC normalization (including DST),
  shift, coverage, snapshot recheck and existing due/unchanged/uncertain
  workflow remain common in `extepg.py`. The current normalized body uses
  provider-local IDs. No name-only match, no implicit source replacement.
  Distinct sources targeting the same native channel require explicit
  backend-defined merge policy; don't infer ordering from arrival time.
  Duplicate channel IDs remain unresolved; duplicate programme reconciliation
  and cross-source conflicts still need backend-specific fixtures and native
  readback in 6l. Current coverage checks protect scheduled future intervals
  but do not certify editorial correctness or native import.
- User-facing future administration shows provider, bound native channel,
  unresolved mappings, last known result and next due time. Reuse existing
  settings/status/SSE owners and API v1; no new polling, duplicate scheduler
  or mandatory external backend. Backend selection is per source (6h/k);
  preserve configured choice and existing ExtEPG behavior. Do not publish
  to both backends as an automatic fallback.

### Minimal publication seam implemented in the existing script

`main()` binds the existing ExtEPG port to `ExtEpgPublication` and passes
the factory into the same `process()` used for previews and scheduled
updates. The factory takes source ID, ordered native-to-provider mapping
and the already validated XML bytes; construction is side-effect free.
It supplies the preview fragment, backend-specific preview/scope fingerprints,
and one publication operation that returns a truthful acceptance message.
The common workflow owns pending state, coverage, content digest, snapshot
recheck, scheduling and checkpoint/status writes. The adapter does not fetch
the provider, write mapping files or manage checkpoints. Keeping it in the
same script preserves the existing isolated Python `-I -B` entrypoint and
does not require new packaging.

ExtEPG uses the exact previous wire XML, source name, mapping ordering,
loopback POST, timeout and 2xx handling. Existing preview SHA-256 values,
checkpoint scope/content, status strings and private path formats are
unchanged. A legacy checkpoint remains valid for the same approved scope;
an uncertain send remains pending rather than being replayed. A successful
send means HTTP acceptance only, not confirmation of server processing or
native VDR events.

For epgd (6j), construct a separate projection from the same validated plan:
qualify IDs by provider and respect the installed external-ID width; combine
with other owned and foreign input through the single configured acquisition
owner. Its fingerprints must cover the selected backend/target, effective
qualified map, merge priorities and publication bytes. The current common
content digest is of the source-local normalized body, not the combined epgd
file: 6j must account for independent combined-input/map changes and owner
coordination before using unchanged suppression. Reuse the current
checkpoint lifecycle rather than treating an epgd hash as native success.
Do not add a competing channelmap writer, modify MLD's first-N management
blindly, or send reload/import signals without the verified owner contract
in sections 2–4. File placement, map application, importer acceptance and
native readback must stay distinct. No epgd writes or discovery in 6g/i.

### Evidence and remaining work

- Existing four Python tests pass on the baseline and on the extracted
  adapter. The added compatibility test and legacy checkpoint fixture
  verify the old fragment, preview digest, scope digest, target/identity
  sensitivity, HTTP handoff, scheduled unchanged update and pending failure
  behavior. The disposable SQLite/loopback fixture invokes the real CLI
  under isolated Python `-I -B`. Five tests pass, UNIT/CONTRACT and
  source-level CLI composition only.
- Existing native mapping authorization/activation, API v1 and timers are
  untouched. No real ExtEPG/epgd/VDR imported events, service performance,
  DVB UI or installed MLD/yaVDR acceptance verified. 6h, 6j, 6k and 6l
  remain open; the new adapter seam is not a claim of epgd support.

## 7. epgd projection: first slice (IPTV.6j)

The side-effect-free `project_epgd(backend, source, mapping, body, merge)`
consumes the already validated, shifted and filtered common IPTV plan.
It rewrites channel definitions and programme references to a stable
10-character ASCII external ID: `s` plus the first nine lowercase base32
characters of SHA-256 over an unambiguous JSON tuple of backend, source
and provider channel ID. This is compatible with both documented database
widths, without schema migration. It is not a guarantee of mathematical
uniqueness: collision detection fails closed, not by changing established
IDs. The map proposal uses the fixed `xmltv` source and explicit per-native
merge priorities (0–3); same external ID/priority mappings can share a row.
The existing ExtEPG source and wire format are unchanged.

`combine_epgd(projections, foreign_body, reserved_ids)` assembles a complete
desired set of projected sources into a single XMLTV document with an
optional owner-supplied foreign XML snapshot. Foreign XML content, root
attributes and in-document comments/processing instructions are retained
semantically, not byte-for-byte; the output is UTF-8. IDs from foreign
definitions, programme references and owner-supplied reservations are
checked case-insensitively against all projected sources. Duplicate native
targets across Suite projections are rejected pending explicit conflict
handling. Input and output have the common 64 MiB bound. The result is XML
bytes and a proposed Suite map fragment, not a replacement channelmap.
The live owner must supply the complete source set and authoritative
foreign reservations and check foreign native-target conflicts, existing
manual rows, VPS settings and priorities. No inference of ownership from
an ID prefix; no silent deletion of another source.

Focused synthetic fixtures cover stable and source-distinct IDs, shifted
timestamps, multiple native targets, explicit priority, preserved foreign
XML, reserved and case-folded ID collisions, forced hash collisions,
duplicate native targets and the size limit. Existing ExtEPG compatibility
and isolated CLI handoff still pass (six tests total, UNIT/CONTRACT).

### Remaining 6j integration

No epgd publication is wired into the live workflow yet. Resolve and
verify the installed XMLTV acquisition owner and effective schema/paths;
coordinate channelmap changes with its existing writer (particularly the
MLD first-N rule in section 4). Verify ownership and permissions without
introducing new privileges. An owner-approved atomic replacement and
recovery protocol must cover the combined XML, effective mapping and
checkpoint fingerprints; a source-local unchanged hash alone is insufficient.
Only then apply the supported map reload and EPG import mechanisms in
order, confirm their results, and read back native events. Foreign mapping
preservation, concurrent updates, failure recovery and real MLD/yaVDR
acceptance remain NOT_VERIFIED. No host files, services or signals are
changed by this slice.

## 8. Conditional owner-side change preparation (IPTV.6j)

The inspected upstream [channelmapfile.c at 87cb189](https://github.com/horchi/vdr-epg-daemon/blob/87cb1899c478c2a4e7a99c810117b6cf751407d0/channelmapfile.c)
uses LF-delimited lines, removes ASCII whitespace and slash comments,
and parses source, external ID, optional merge and VPS, and comma-separated
native channels. Its web store resolves symlinks, preserves a backup and
atomically renames a temporary map. This does not provide a coordinated
external publication API, nor a transaction with the XMLTV acquisition
owner.

`prepare_epgd_update()` is a pure, conditional proposal for that existing
owner, not a second map writer. It takes the authoritative target identity,
current map bytes and decompressed XML snapshot, separately maintained
foreign XML, complete desired Suite projections and the owner's exact
previously committed Suite fragment. It never infers ownership from the
generated ID prefix. A claimed prior row must exist exactly once and match
the generated format; missing, edited or duplicated rows fail closed.
Unchanged owned and all unowned lines retain order and bytes, including
manual comments, merge values and VPS. A separator newline is added only
if needed to append new rows. Unrecognized or invalid mapping syntax is
rejected conservatively rather than "fixed." XMLTV external IDs from the
foreign map are reserved even when not in the current XML. Conflicting
non-VDR external native targets are rejected until the owner supplies an
explicit conflict policy. Native VDR/EIT mappings remain untouched.

The proposal returns full candidate XML and map, exact new owned fragment,
expected SHA-256 of both snapshots, change flags and a fingerprint covering
target plus both old and new SHA-256 pairs. It identifies unchanged input
with a changed map as requiring targeted hash/reimport handling; it does
not remove the importer hash or guarantee import. Snapshot verification
must be performed by the owner at commit time, within its actual
serialization boundary: a preflight hash alone does not close a race.
If both map and XML change, the owner must still confirm map application
before relying on importer results (reload can itself schedule an update).
Do not repurpose the existing ExtEPG checkpoint or clear any epgd hash
outside this verified owner workflow. For an installed owner unable to
serialize its writers and acquisition, the publication remains unavailable.

Eight focused tests PASS, including unchanged snapshots, explicit removal,
mapping-only updates, manual/VPS preservation, reserved IDs, conflicting
native targets, stale/duplicated prior rows, target/snapshot-sensitive
fingerprints and original ExtEPG CLI handoff. No installed map or input
was written, no signal sent, no service/permission changed. Real atomic
publication, owner-specific serialization/recovery and readback remain
NOT_VERIFIED; the proposal is not wired into the live scheduler.

## 9. Read-only backend discovery (IPTV.6k)

The existing helper can now be invoked separately from any source/database:

```sh
python3 -I -B addons/iptv/extepg.py --discover-backends
```

Run on the actual EPG host as an existing authorized user, optionally with
`--port PORT` for the configured ExtEPG loopback endpoint. No installation,
privilege expansion, configuration write, import or service activation.
The legacy preview, publish and scheduled CLI arguments remain unchanged.

The pinned ExtEPG [README](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/README.md)
documents its OpenAPI endpoint, and
[build.gradle](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/build.gradle)
includes SmallRye OpenAPI and Health. The diagnosis makes bounded, timed
loopback GET requests only. It requires the exact documented XMLTV POST
operation in JSON OpenAPI before querying readiness; a generic health
response alone is not ExtEPG evidence. Disabled endpoints, inaccessible
services, malformed/oversized responses or redirects do not authorize a
backend. Readiness is API evidence, never proof of a successful import.

For epgd, a bounded one-shot procfs observation looks for running `epgd`
instances and a mapped executable `libepgd-xmltv.so` (including versioned
names). Multiple instances are ambiguous; deleted mappings are excluded.
Restricted procfs visibility, process exits and permission errors can make
the observation incomplete: not observed does not mean not installed.
No process environment, configuration credentials, filesystem paths
or HTTP response bodies are emitted. Package presence, plugin observation
or process existence alone cannot confirm effective input, acquisition
owner, schema, reload capability or import. The result always indicates
that owner integration is required for epgd publication.

The JSON output is advisory and identifies the existing publication
implementation (ExtEPG), not a newly inferred per-source configuration.
No automatic fallback or selection is initiated, even with both services
observed. It does not impose a new health gate on the legacy upload or
scheduler. Integrating a selectable backend into existing source
settings/status/SSE must follow owner-approved epgd publication (6j);
this first discovery slice is not the finished 6k UI.

Ten focused tests PASS: the original ExtEPG handoff and epgd preparation,
loopback HTTP success/down/missing/invalid/oversize/redirect cases,
isolated CLI invocation, synthetic procfs plugin/ambiguity cases and
no automatic switching. Actual installed MLD/yaVDR probes and native
import are NOT_VERIFIED.


## 10. Provider selection and mapping preview (IPTV.6d/6e)

Eismann at [1a8856f](https://github.com/Zabrimus/eismann/tree/1a8856fbfbd49321766b8dd1b6f43be266c481c3) exposes XMLTV and other EPG provider selection in [VdrComponent.java](https://github.com/Zabrimus/eismann/blob/1a8856fbfbd49321766b8dd1b6f43be266c481c3/src/main/java/vciptvman/component/VdrComponent.java#L120-L121); [StreamComponent.java](https://github.com/Zabrimus/eismann/blob/1a8856fbfbd49321766b8dd1b6f43be266c481c3/src/main/java/vciptvman/component/StreamComponent.java#L111-L137) exports a site/language/XMLTV-ID/site-ID channel list. This is reference behavior, not an import service or copied code.

The existing local administrator helper supports `--mapping-preview` with the explicitly chosen local XMLTV file or the existing `--provider` private per-source HTTPS input. The output is JSON with provider kind, source/generation/revision and guide version, plus rows keyed by verified native IDs. It gives the current valid provider key (manual guide override first, else existing unique playlist hint), proposal from an accepted IPTV.2 catalog mapping, and independent states. The mapping identity is identical to the existing C++ owner: backend/source and exact name/group/kind/FNV hint key of the current bound live entry. Never infer identity by name, never strip a regional feed, and do not silently apply a suggested correction or replace an existing guide setting. Missing, ambiguous, unsupported, incomplete and malformed programme entries are shown as such. A valid proposal still uses the existing explicit guide mapping and regular publication preview. Neither raw playlist locators nor provider URL nor unmatched playlist hints are emitted. The current snapshot is checked again after read; a changed source or correction is not presented as current. No state/checkpoint writes or publish request in this mode.

[iptv-org/epg README at ce14283](https://github.com/iptv-org/epg/blob/ce1428384a1235f6cd69861d8a7770964cf42490/README.md) describes a separate external Node.js grabber, site-specific channel lists, gzip output, scheduling, and community-contributed guides. IPTV-org channel/feed metadata is not programme data; a catalog match does not establish a provider or permission to scrape. Do not select a default third-party guide or install a second scheduler, Node runtime or Docker. The existing approved local-file or private HTTPS input can consume externally prepared XMLTV, now also bounded gzip local files. The existing scheduler and publication/coverage checkpoints remain intact. Provider credentials stay in existing private state; no playlist URL hints are followed automatically. Direct real-provider acquisition and rights are not verified; external grabber and service deployment are outside this source-only slice.

The web settings still need a user-facing provider picker/preview connection to the existing administrator workflow. Regional `@feed` IDs are supported since section 17.

## 11. Claude IPTV.6h/j/k/l integration review (28.12.2026)

Candidate `4f901a8b519e7a3f727cf4d9a5940a96a3753bd4` (parent
`4441c87229bf2d261424f4116c4c32d2ba413285`) was supplied as a patch and
incremental bundle. The bundle verified against its exact main prerequisite;
applying the patch yielded the identical Git tree. All eight changed files
were reviewed. Original candidate: 12 existing EPG tests, 9 new owner tests
(not 10 as claimed by the candidate documentation), 2 recording checks PASS.

**Retained safe slice:** the existing administrator helper now provides
`--epgd-preview` using the same scoped acquisition, validated mapping, and
existing pure epgd projection. Output is a JSON proposal with source,
generation, revision, guide version, proposed merge value 1 (not an applied
priority), fragment, projected XML SHA-256, completeness and
`publication=owner_integration_required`. The current source snapshot is
rechecked. It neither generates a publication approval nor writes an EPG
file, checkpoint or map, signals a daemon, or switches the configured
backend. Unresolved mappings remain visible. Explicit local XMLTV or the
existing private HTTPS provider input works; no new state or permissions.
The candidate's DST/midnight regression is retained and extended to the
epgd projection. ExtEPG publication, scheduler, CLI and checkpoint are
otherwise unchanged.

**Live owner implementation not integrated:**

- Reproduced: after an injected map write failure left XML published and a
  journal pending, calling the candidate's `unchanged()` wrote the live
  map via `locked()/recover()` and returned true. That path ran before the
  final source snapshot recheck. Journal recovery must not be a side effect
  of an unchanged/read check. A new approved mutation must not implicitly
  replay another pending scope; recovery needs the actual owner and durable
  reconciliation of source and backend state.
- Reproduced: a mapping-only update deleted a deliberately unrelated file
  named `unrelated.hash` when supplied as `input_hash`; suffix validation
  does not establish that it is the active XMLTV importer's hash.
- Atomic rename of each file is not an atomic two-file operation. The
  candidate journal does not serialize epgd's reader/acquisition hook or
  MLD's external map writer. Existing MLD contract section 4 documents
  first-N removal, multi-target limitations, non-atomic shell redirection
  and lack of a shared lock. An administrator boolean is not coordination;
  no demand to disable that service/script or abandon its channel ownership
  is introduced. Actual installed MLD owner/version still NOT_VERIFIED.
- The replacement helper preserves mode but not necessarily group, ACLs,
  xattrs or effective service access. It demands matching effective uid,
  follows realpath and assumes the configured paths belong to the correct
  service. No chmod/chown/ACL/sudo fix, privilege change or global restriction
  is adopted. Verify effective owner and paths rather than force ownership.
- Signalling a process selected only by comm does not establish its
  installed reload contract, plugin instance or readback. SIGURG and hash
  invalidation order need verified map application; old versions may not
  reload. No signal or hash deletion is adopted.
- Proposed backend switching left ExtEPG events after entering epgd,
  required removal before switching back, and had no verified source-wide
  reconciliation after interruption or owner-contract changes. No change
  to existing backend behavior, service arguments or scheduling is adopted.

Next: coordinate publication with the actual installed map/acquisition
owner (including MLD, without a competing writer), prove effective
permissions and a scoped import/reload/readback sequence, and agree any new
persistent owner state or required restrictions before implementation.
Do not treat proposal hashes as approval or evidence of installed epgd
support. Same for retained DST fixture. No UI, native DVB administration,
backend switch or real import is claimed. Real MLD/yaVDR/VDR remains
NOT_VERIFIED.

### Scoped preview runtime handoff (IPTV.6d)

The optional IPTV runtime stages the existing helper at
`share/vdr-suite/iptv/extepg.py` (under the configured install prefix). No job,
service or provider is installed by this staging step. For a future authorized
browser worker, the read-only `--mapping-preview` command now accepts
`--expected-revision`, `--expected-generation` and
`--expected-guide-version` as a complete scope, with up to 100 distinct
`--preview-native-id` arguments. The helper validates the scope and requested
native IDs before contacting a provider; after acquisition it checks the
snapshot, catalog corrections and the private provider URL again. A replaced
URL is rejected rather than returning evidence for the old provider. The
existing unscoped CLI is retained for local administration. No provider URL,
programme payload, or publication approval is emitted by mapping preview.
The authorized asynchronous dispatch and private provider configuration in the
browser remain open. No epgd live write/owner contract changes.

## 12. Read-only owner snapshot reconciliation (IPTV.6l)

The existing conditional plan (section 8) now has a pure
`reconcile_epgd_update` companion. The owner supplies the previously reviewed
plan, independently retained exact target and fingerprint, and coherent
readback snapshots of the authoritative map and **decompressed** XMLTV input.
The helper checks the plan fingerprint, target and bounded bytes, and compares
both snapshots independently against the before/after hashes. A missing,
unreadable or oversized snapshot cannot be reported as a successful readback.

| State | Meaning |
| --- | --- |
| unchanged | Both snapshots equal both sides of an unchanged plan. |
| not_applied | All intended changes still have their original bytes. |
| map_only / xml_only | One of two intended changes is present; the other is still original. |
| applied | All intended changes are present, including single-file changes. |
| conflict | At least one snapshot matches neither side; foreign changes may be present. |
| not_verified | No conflict was observed, but at least one usable snapshot is missing. |

Per-file states retain the distinction between unchanged, before, after,
conflict and not_verified. Every result explicitly has
`import_verified=False`. A target or plan fingerprint mismatch is rejected.
This fingerprint is not authorization, a concurrency guarantee, a journal
or proof of import. Byte comparisons do not infer ownership of foreign
entries and must not be used to replay a stale plan. The caller must establish
a coherent observation with the actual installed owner; reading two files
independently during concurrent mutation is insufficient. No recovery write,
automatic retry, lock, permission change, path discovery, hash invalidation,
backend selection or epgd signal has been added. Native reload/import/readback
and an owner-approved recovery strategy remain open.

## 13. Local owner inventory (IPTV.6j)

The staged helper now offers an explicit read-only administrator CLI:
`--inspect-epgd-owner --config-dir DIR [--channelmap-updater FILE]`.
Supply the actual absolute configuration directory after checking the running
daemon's service/arguments (`-c` in the inspected upstream `main.c`); optionally
supply the absolute path of the existing MLD map updater. No distro-specific
defaults or inferred script installation. The existing `--discover-backends`
remains unchanged and separately reports running/plugin observations.

The inspection reads a bounded regular `epgd.conf` and, when explicitly
provided, a bounded regular updater script for SHA-256 identification only.
It inventories the known file settings `xmltv.input`, `xmltv.getdata`, and
`ChannelmapCount`, as documented in sections 2–4. This is a conservative
subset, not a second epgd configuration parser. Repeated/malformed relevant
assignments are not verified; relative or ambiguous local inputs are not
resolved. The count is only the file value, not a proof of effective MLD
selection. Remote inputs are classified without fetching or guessing the
effective cache hash.

For a simple absolute local input it observes regular-file metadata
(uid, gid, mode) for map, input and the input-path.hash candidate. It reports
observed inode aliases between those files and the configuration file.
No guide/map/hash contents are read or changed. Final symlinks and special
files are not treated as regular; missing/unreadable paths are not proof
of absence. It returns neither configuration values containing secrets,
raw paths, provider URLs, hook commands nor script bodies. The optional
updater fingerprint is identification evidence only, not a statement that
the script is active or matches a particular MLD package.

This is local operator-supplied evidence: no verification that the running
daemon parsed that file, no coherent owner snapshot, no ACL/effective
access proof and no permission to publish, alter hashes or execute hooks.
In particular, file modes alone cannot certify service access, a missing
file cannot authorize creation, and no observed alias does not prove that
paths are independent. Publication remains `owner_integration_required`
and `importVerified=false`. Collect this evidence from real MLD/yaVDR
before implementing the coordinated owner adapter.

## 14. Publication without a channelmap writer (third candidate, 28.12.2026)

Evidence: UNIT/CONTRACT and CLI composition with synthetic files. PRODUCTION-INTEGRATION,
REAL-VDR and MLD: NOT_VERIFIED. The MLD script was not retrieved again; the
statements about it rest on section 4.

**Findings of the first candidate, addressed by design**

| Finding | Now |
| --- | --- |
| `unchanged()` resumed a write through recovery | no journal or recovery; `unchanged()` only compares |
| any configured `*.hash` could be deleted | no hash file is opened or removed |
| second unlocked map writer | the channelmap is only read |
| signals sent by process name | no signal |
| new state directory and lock | existing private state directory and source lock; an additional per-target registry and lock |

**Files** (`--epgd-xml`, `--epgd-fragment`, `--epgd-map`, optional `--epgd-foreign`).
XML and fragment are created empty by the administrator; the Suite never creates
them and so never chooses owner, group or mode. Replacement requires the
publisher's UID and primary GID, one link, no special mode bits and no extended
attributes (therefore no ACL). Each file is replaced atomically; the pair is not
a transaction.

**Order:** fragment first. The XML is written only when the channelmap file
carries every wanted row, and it names the rows (`vdr-suite-map`), so a mapping
change also changes the content epgd hashes. Until then the status is `pending`.
The map file carrying a row does not prove that epgd reloaded it.

**Recovery** is a new explicit `--publish` with a fresh preview digest, which is
bound to source generation and revision, configuration, mapping and all paths.
Source snapshot, provider and digest are rechecked inside the target lock before
output mutation. A pending checkpoint blocks scheduled runs.

**Ownership and several sources (V3, storage approved by the maintainer):**
all Suite sources of one epgd share the XML and fragment. A target is the private
Suite directory plus XML, map and fragment paths; XML root and fragment header
carry its ID. `epgd-<id>.sources` beside the existing guide checkpoints holds, per
source, the wanted and last applied projection, plus the shared foreign XML path, written
with the existing atomic private-state helper. A lock file per target serializes
its writers (bounded wait, no global lock). Another target's files, a foreign XML
or fragment and manual non-vdr rows for the same channel fail closed.

Every input, including the foreign feed, is validated and both outputs are
computed before the first output write. An omitted foreign path inherits the
shared configuration; conflicting explicit paths are rejected. The configuration
is persisted before output mutation, without advancing applied state. Only the
currently approved source may advance its projection when its rows are present.
Other sources retain their last applied projections even if their rows are
temporarily missing. The applied registry is written last. A new approved
publication of the same source can recover interrupted output writes; no read-only
operation resumes a write. Removal is scoped to the matching target, preserves
other sources and foreign XML, and can be repeated after interruption.

**Backend switch:** ExtEPG to epgd needs `--publish --switch-backend`. Leaving
epgd, or moving to another epgd target, needs `--epgd-remove` first; registry
membership is checked even without a checkpoint; a wrong-target removal cannot
clear another target’s checkpoint. Events already imported by the
previous backend remain until they expire; nothing is deleted there.

The read-only owner inventory (section 13) and reconciliation primitives
(section 12) are unchanged and are not used by this path.

**Proposal for MLD (separate, not applied):** the initial final-only filter
proposal has been superseded by the staged owner integration in section 16.
Without owner integration Suite publishes no XML for rows absent from the map.
On other systems the map administrator adds the fragment rows.


## 15. Explicit desired backend versus approved publication (IPTV.6k)

The existing revision/version-scoped `iptv_guide.settings` string accepts
`hours|minutes|mappings|extepg` or `hours|minutes|mappings|epgd`. The
existing three-field representation is the server default; an explicit
`|server` resets to it. A three-field write from an older client retains a
previous explicit choice for the same source revision. No table is added.

An explicit desired backend selects the corresponding adapter for the next
normal preview and `--publish`. The existing digest binds guide version and
target parameters; choosing epgd does not supply or create files. The
administrator must still give the configured `--epgd-xml`, `--epgd-map`
and `--epgd-fragment` arguments. The ExtEPG port remains the existing
operator-provided setting. Read-only mapping and epgd proposal modes stay
independent of this choice; `--epgd-remove` remains scoped to its explicit
target even if the desired backend has changed.

Scheduled runs use the last approved checkpoint backend when an explicit
choice is saved; they never switch simply because an administrator selected
a different backend. The legacy server-default configuration retains its
original CLI routing. Existing approval/scope/coverage and target membership
checks still apply. The actual handoff remains an explicit preview/publish
operation; changing preference does not itself write EPG, restart a service,
or confirm import. MLD integration, configured service permissions and native
import are NOT_VERIFIED.

## 16. Concrete optional MLD channelmap owner hook (IPTV.6j)

The actual [MLD updater at 8b34d35c](https://gitlab.com/MLD-6/meta-mld/-/blob/8b34d35c017bf9de2493c409ead69b587b1ea56f/meta/recipes-multimedia/epg-daemon/files/epgd-channelmap-update.sh)
was inspected on 28.12.2026 (file revision 15d94805). Its `apply_source`
rewrites the merge priority of retained rows, deletes rows beyond the first
ChannelmapCount and writes the map after each source. Appending a filter only
at the end would therefore let the existing Suite rows participate in native
selection. The concrete call site is before ChannelmapCount processing.

- [MLD source patch](proposals/mld-channelmap-owner.patch) enables an optional
  owner-only hook for an existing map. The original behavior is unchanged
  without both explicit owner settings. Initial map creation stays native.
- [Owner adapter](proposals/mld-channelmap-owner.py) calls the same native
  updater against a private staged map via its existing CHANNELMAP_CONF
  override, strips previous complete managed blocks first, invokes the
  requested native source with --no-restart, then adds the validated snapshot
  of the Suite fragment using the existing filter. Native/manual competing
  mappings retain priority. An empty fragment withdraws managed rows. A missing
  or malformed fragment does not stop native channel management: the native
  updater still runs, the Suite rows already adopted in complete blocks are
  kept (native/manual rows still win) and a warning is written. A fragment that
  aliases the map is refused. If the fragment disappears during identity
  checking, the same native-update fallback applies.
- The owner serializes cooperating calls using the directory inode, checks
  the existing map again before replacement, preserves owner/group/mode and
  all readable extended attributes (including ACLs), fsyncs and atomically
  replaces the map; ambiguous symlinks/hardlinks and metadata failures abort.
  No changes to the live file's permissions, no new lock file, no recovery
  journal or automatic replay. An external writer ignoring the owner lock
  can still race the final comparison/rename; MLD must coordinate all writers.
  A directory fsync failure after rename can mean the new bytes are already
  visible; reread the map before a new explicit owner run.
- Only the outer MLD updater retains its normal restart behavior and only on
  successful adapter return. The Suite never runs this hook, writes the map,
  touches hashes or sends signals. Existing native candidate acquisition
  remains tolerant of source failures, as in the upstream script.

For MLD maintainers: the source patch targets the pinned updater file above.
It requires Python 3 and the two trusted owner files installed together
(`mld-channelmap-owner.py` and `mld-channelmap-fragment.sh`) in a location not
writable by the Suite/service or other unprivileged user. Configure
`EPGD_SUITE_OWNER` as that absolute adapter path and
`EPGD_SUITE_FRAGMENT` as the explicitly chosen fragment path in the owner's
existing invocation environment; enable only after normal MLD map creation.
The configured map directory and its parents must be under trusted owner
control. No hardcoded production path, package/permission change, or Suite-side
installation is proposed. Other MLD writers must use the same owner path.

Validation: isolated native-style updater fixtures exercise pre/post filtering,
manual conflicts, withdrawal, malformed/missing input, failed native
processing, concurrent edit and file identity/metadata preservation. The
patch call sites were matched to the upstream source; the full MLD package,
actual service identities, xattr/ACL behavior on MLD, coordinated writers and
native XMLTV reload/import/readback remain NOT_VERIFIED. The source patch is
not installed or submitted upstream. A successful owner update is not evidence
of epgd import. A fixture runs the chain real Suite publication, owner adapter
with a stand-in native updater, XMLTV publication and removal. The Suite-side
source scope is complete; MLD adoption keeps IPTV.6j open.

The hook is active only when **both** variables are set for every invocation.
An invocation without them is the unchanged native updater, which removes
`xmltv` rows beyond the first N until the next hooked run. An IPTV channel
inside the first N may receive a native row, which wins: the Suite then refuses
the publication as a mapping conflict.

**Information needed from a real system before adoption**

1. Full text, path, SHA-256 and first line of the installed
   `epgd-channelmap-update.sh` (the adapter starts it with `sh`), and the result
   of `patch -p1 --dry-run` of the proposal against its source.
2. Every caller (unit, timer, setup menu, package script) and where their
   environment can set the two variables.
3. `epgd` version and command line (`-c`, `-p`), effective `xmltv.input`, and
   other channelmap writers, for example web editing.
4. Owner, group, mode, ACL/xattrs of the channelmap, its directory and the XML
   input, and the users of epgd, the updater and the Suite guide job.
5. Availability of `python3`, `sh` and `awk`; `ChannelmapCount` and the position
   of the IPTV channels in `channels.conf`.
6. After one update: whether epgd reloaded the map and imported the guide, and
   whether VDR shows the events.


## 17. Explicit browser preview and publication (IPTV.6k/6h)

In IPTV source settings, save the XMLTV provider, target and mappings, then
choose **EPG-Übergabe prüfen**. The existing authenticated source read
(`GET /api/v1/addons/iptv/sources` with `publicationPreview=1`, sourceId,
generation, expectedRevision, guideVersion and providerVersion) runs a
read-only full-source preview on the existing bounded IPTV worker. It returns
only source/generation/revision/guideVersion, selected and previous backend,
mapped/total counts and the opaque approval digest (empty when incomplete).
No provider URL, filesystem path, XMLTV body or map text goes to the browser.

The helper reuses the already documented private timer environment
`~/.config/vdr-suite/iptv-guide-<sourceId>.env` of the same service account,
even when the timer is not enabled. The file must contain the existing literal
SUITE_DB, BACKEND_ID and EXTEPG_PORT settings, with optional GUIDE_EXTRA_ARGS
containing only the existing absolute epgd target paths. It is parsed as data,
not sourced or executed; GUIDE_SCRIPT cannot select another executable.
Missing/unreadable/invalid owner configuration affects only this new browser
handoff, not existing CLI/timer or other IPTV functionality. No new file or
permission change is performed by Suite.

After the preview is complete, **EPG übergeben** and the explicit confirmation
submit a POST to `/api/v1/addons/iptv/guide-publish` with the existing admin
browser session, CSRF, writable local backend and Idempotency-Key contract.
Body order: backendId, sourceId, expectedRevision, generation, guideVersion,
providerVersion, digest, switchBackend. Core uses the existing IPTV worker
and mutation operation journal (`iptv.guide.publish`); progress and completion
use the existing actor-scoped operation read/SSE. Duplicate keys resolve the
same operation; changed fingerprints conflict; interrupted dispatches are
outcome_unknown, never replayed on startup. A new explicit preview/approval is
required for another dispatch. A helper failure after process launch may be
unconfirmed and must not be automatically repeated.

The web digest additionally binds the configured provider file version, Core
actor/backend generation/activation, and exact private target configuration
bytes. The provider feed is reacquired and its existing projection digest
verified before publication. The helper rechecks current native bindings,
guide settings, provider version/configuration and the same durable admin
identity/grant and generation before mutation (again under the epgd target
lock where applicable). CLI approval formats, prior scheduled routing and
existing native import/refresh operation scopes are unchanged. Backend switch
uses the existing explicit ExtEPG-to-epgd switch confirmation; removal of an
old epgd target remains the existing administrator CLI operation. No automatic
withdrawal or switch, no new permission, service, polling or target default.

The operation result is a confirmed handoff action or a pending owner
fragment, not verified epgd/VDR import. On success the UI reloads the last
guide status and labels it accordingly. No MLD updater invocation, live map
write, hash modification or signal is added by this UI.

Validation: 47 focused Python tests PASS (guide, publication incl. Web ExtEPG
and epgd fixtures, owner and recording), Public-v1 JS client and composed
settings DOM tests PASS (explicit confirmation, incomplete/foreign result,
source replacement, SSE completion); focused C++ mutation and browse parser
checks PASS and worker/worker-test syntax PASS. SQLite-backed C++ worker and
SecurityHttpGate execution and full daemon build require hosted CI or yaVDR
(SQLite development headers absent here). Installed target configuration,
real MLD/yaVDR operation and import readback NOT_VERIFIED. IPTVnator remains
a reference for easy guide setup; its equivalent native VDR owner publication
workflow is not verified. Existing Suite CLI and Web mapping behavior remain
the baseline; this integrates their explicit handoff rather than replacing them.

## 17. Exact regional XMLTV feed IDs (IPTV.6d)

An XMLTV key is `Channel` or `Channel@Feed`, at most 128 characters, one `@`.
Every lookup compares the whole string: a missing feed never falls back to the
channel without it or to a sibling feed, and a channel ID never selects a feed.

- **ExtEPG** (fork `b4b5ac6`, source inspected): `xmltv_channel.ext_id` is
  `text`, XML IDs are compared exactly, and the `channelmap.conf` pattern splits
  only at `:` and `=`. `@` is passed through unchanged.
- **epgd**: the Suite maps each key to a hashed external ID, so two feeds get two
  IDs and `@` never reaches the channelmap or epgd.

Manual overrides, the guide editor, the preview result check and the client
accept the same form; stored mappings without `@` are unchanged. A playlist
`tvg-id` carrying a feed that the provider offers exactly is now mapped where it
was previously skipped. That changes the publication scope, so a scheduled run
for such a source is refused until a new preview is approved.

UNIT/CONTRACT only. Real ExtEPG/epgd import and VDR readback: NOT_VERIFIED.

## 18. Common DVB/IPTV native EPG readback (IPTV.6g)

Settings → VDR & Backend → Fernsehprogramm (DVB / IPTV) now provides an
explicit, bounded native channel inventory read and a separate now/next
read for the exact selected backend/channel pair. It works independently
of IPTV activation and does not infer a binding from a channel name.
The view uses existing Public-v1 channels and EPG cache contracts, keeps
last successful channel pages on read failure and cancels stale requests
on selection, backend, settings-owner or session changes. No polling,
write, content store or new grant. The existing IPTV setup remains in
Add-ons; the DVB configuration and EIT/merge policy remain with the native
owner. Cached programme data is evidence of cache contents only, not a
provider attribution or proof of a just-completed import. A failed or empty
cache read does not diagnose the provider or change activation.

Still open: verified DVB provider-key mapping input and owner publication
coordination (6g/h/j), source-specific native import attribution and actual
MLD/yaVDR acceptance (6l). No DVB mapping or publication mutation is claimed.

## 19. Explicit DVB provider-key mapping preview (IPTV.6g)

The same XMLTV evidence function used by IPTV now accepts an explicit DVB
selection at the local operator boundary. Use the existing complete Public-v1
channel catalog response (`GET /api/v1/channels?backendId=BACKEND&view=catalog`,
existing authorization), saved as JSON, and a trusted local XMLTV file or
bounded gzip XMLTV. The helper verifies the full, nonpartial single-backend
envelope, unique exact channel IDs and requested DVB satellite/cable/terrestrial
identities including optional RID. It never uses channel name or number as
identity or constructs an IPTV binding for a DVB channel. The input is an
**exported snapshot**, not proof of current native state.

```sh
python3 -I -B addons/iptv/extepg.py --dvb-mapping-preview \
  --backend "$BACKEND_ID" --inventory "$CATALOG_JSON" --xmltv "$XMLTV" \
  --map 'S19.2E-1-1019-10301=Example.de@HD'
```

Repeat `--map` for explicitly selected XMLTV identifiers or `--native-id`
for selected DVB channels without an override (up to 100 unique targets).
Use actual native IDs from the current authorized catalog, not the example.
Optional `--minutes` uses the existing time correction; `--epgd-map` reads
the operator-specified existing map through the existing conservative parser.
A unique existing XMLTV row is a candidate only if its ID has the accepted
syntax; exact provider evidence is reported separately. `matches-request`
means the offered key equals the explicit requested key, not ownership or
import verification. Multiple XMLTV rows for a target remain ambiguous;
external source rows are counted, but not edited or treated as conflicts
requiring an automatic change. No source precedence or default merge value
is assigned. No raw foreign source identifiers or programme text are emitted.

No file writes, activation, daemon contact, checkpoints, approval digest,
publication, EIT changes, schedule, new grant or database schema. The CLI
refuses publication arguments because it is a separate read-only preview.
A browser/owner handoff must revalidate current native inventory and bind
provider and mapping revisions before a future publish; installed owner
coordination and native readback remain NOT_VERIFIED.

## 20. DVB XMLTV mapping preview in Settings (IPTV.6g)

Settings → VDR & Backend → Fernsehprogramm (DVB / IPTV) now includes an
explicit DVB XMLTV preview. Select a native DVB channel in the existing
list, open a local UTF-8 XMLTV or gzip file, search the XMLTV channel names
and IDs, select an exact provider key and check. Search is for navigation
only: it never establishes a binding, and regional keys are kept unchanged.
The browser reads the file locally (64 MiB input and expanded limit, strict
UTF-8, no DTD, no insertion of XML markup into the rendered document).
Gzip uses the browser's native decompression stream when available. The
XMLTV preview distinguishes missing, ambiguous, incomplete and invalid
programme data, including explicit timestamp offsets and DST.

On check, the existing authorized complete Public-v1 catalog read verifies
the selected exact native DVB identity and backend, independent of IPTV
activation. A partial/foreign/duplicate inventory or disappeared channel
does not return successful evidence; file/search/channel changes, new
requests and disposal discard outstanding results. No polling, upload,
provider request, persistent mapping, approval or publication. Existing
EPG cache checks and IPTV configuration remain independent.

The browser-local check is preliminary mapping evidence, not the native
owner's server-side validation. The local helper (section 19) remains
available for optional epgd owner-map evidence and explicit time shift.
A future actual mapping handoff must use the existing native owner and
recheck provider and native identity; no automatic change to DVB EIT,
merge priorities, channelmap or existing IPTV publication. Real browser
acceptance and native import remain NOT_VERIFIED.

## 21. Portable DVB mapping and owner proposal (IPTV.6g)

The local operator can retain a validated provider mapping independently of
IPTV activation. The exported JSON is a portable input file, not a second
runtime configuration store. Choose a stable, opaque 32-hex provider ID
(keep it for successive exports of the same provider), one native backend,
one target owner, exact native ID/provider key pairs, explicit per-channel
priority and optional time correction. Export and proposal both require a
complete backend-scoped Public-v1 catalog snapshot and local XMLTV (plain
or gzip). Example with operator-selected paths and IDs:

```sh
# Use a new filename; do not overwrite an existing mapping accidentally.
(
  set -C
  python3 -I -B addons/iptv/extepg.py --dvb-mapping-export \
    --backend local --source 0123456789abcdef0123456789abcdef \
    --target epgd --inventory catalog.json --xmltv guide.xml.gz \
    --map 'S19.2E-1-2-3=One.de@HD' --priority 'S19.2E-1-2-3=2' \
    > dvb-mapping.json
)
python3 -I -B addons/iptv/extepg.py --dvb-owner-preview \
  --mapping-file dvb-mapping.json --inventory catalog.json \
  --xmltv guide.xml.gz --epgd-map channelmap.conf
```

An unsuccessful export produces no JSON; discard the empty redirected
file before retrying. Re-export to a new file to revise the mapping/target.
Use the same provider identity for refreshed input, not a URL or secret.
The manifest is not a publication approval and is not proof of provider
identity, current native configuration or feed ownership. A fresh complete
snapshot must be obtained externally; a local file cannot prove freshness.
Changes to exact IDs or disappeared/ambiguous/incomplete programme data
prevent proposal generation.

For ExtEPG, choose target `extepg`, omit `--epgd-map` on proposal, and
explicitly choose source position 1 (grid) or 2 (detail) for every native
target. The proposal emits only rows for `dvb-<source-id>`, never
`vdr:0:0` or IPTV bindings. It does not determine the appropriate position
relative to existing native configuration. For epgd, choose merge 0–3
explicitly. XMLTV IDs are rewritten in a separate DVB-qualified namespace
using the existing compact deterministic algorithm. Other sources and
existing owner rows are not changed. Optional owner-map inspection reports
existing external rows for selected native targets and existing rows using
generated IDs (even exact matches do not establish ownership); a null
owner observation means not supplied, not conflict-free.

The returned JSON includes filtered XMLTV, proposed mapping fragment,
target, source and manifest/XML digests; it is intended for review by
the existing native configuration owner and is not an executable
publication command. No direct writes, new persisted runtime state,
scheduler, backend switch, EIT modification or publication approval.
The existing IPTV projection/publication is unchanged. Actual owner
validation, native configuration merge and application, subsequent import
and native readback, Settings export/import and installed acceptance
remain open.


## 22. DVB mapping list in Settings (IPTV.6g)

The common Settings → VDR & Backend → Fernsehprogramm (DVB / IPTV)
preview can now collect multiple exact DVB-channel/provider-key mappings
in a local mapping list. Choose the native channel above and its XMLTV
channel, then add it to the list. Choose ExtEPG or epgd, the explicit
priority for each row and a time correction. Changing the owner clears
the priority choices, rather than translating incompatible semantics.
Removing rows and starting a new empty list modify only the mounted draft.

Open a previously exported JSON file for the same backend to edit the
list; malformed, duplicate-key or foreign-backend files leave the
previous draft intact. The browser generates an opaque provider ID on the
first save and preserves it when reopening or updating that file. No
provider URL, credentials or programme payload are stored in the list.
The browser's file saving flow exports the section 21 manifest, not an
approval or an imported EPG. Keep the saved file to retain the mapping
after leaving Settings; nothing is written to suite server state.

Every save explicitly rechecks all mapped IDs against the existing
authorized, complete backend-scoped Public-v1 catalog and the current
browser-local XMLTV file, including exact regional keys, programme
completeness, timestamps and corrected date bounds. A missing target or
invalid guide prevents creation of that export; the draft remains
editable. File, channel, configuration and navigation changes invalidate
outstanding save evidence. No second EPG owner, server-side persistent
state, provider fetch/upload, polling, privilege change or automatic
publication. **Senderbestand für EPG-Übergabe speichern** now exports the complete
checked catalog as `vdr-suite-dvb-<source-id>-catalog.json`, with only
the existing helper's required backend/channel identity and completeness
fields (no channel names, provider URLs or other metadata). It uses the
same fresh scoped inventory/XMLTV validation as saving the mapping;
two explicit saves avoid an automatic multi-download. Old manifest files
and both local publication commands retain their existing formats. Use
the saved mapping, catalog and original XMLTV file in sections 23/24.
They are operator-owned snapshots, not authorizations or proof of a
current native mapping. The section 21 helper independently revalidates
them before preparing the native owner proposal.

Direct browser publication remains open: the existing IPTV publication
route requires a genuine IPTV source with current generation/revision and
configured private provider/target. Do not invent an IPTV source for DVB
or upload the local file through an unrelated existing route. An explicit
DVB API handoff would need its own approved input/owner contract and reuse
of the existing administrator authorization, worker and operation owner.
Native owner application, installed browser, EPG reload/import and VDR
cache acceptance remain NOT_VERIFIED.


## 23. Explicit DVB ExtEPG source import (IPTV.6g)

The existing ExtEPG REST contract exposes XMLTV import, but not a mapping
mutation or a mapping-export REST endpoint (see the pinned
[REST documentation](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/docs/rest-api_en.md#xmltv)
and [owner UI manual](https://github.com/hotzenplotz5/extepg-server/blob/b4b5ac6b5df53a9ab00c0e732ef01cd297f4b79d/docs/manual_en.md#channel-mapping)).
Its XMLTV insert creates source channels so that the owner can select
them in the existing web interface. Editing the backup channelmap file
is not live mapping configuration; startup may overwrite the database's
UI mappings. The Suite does neither, and does not infer a reload.

For a saved manifest with target `extepg`, obtain a current catalog
snapshot and the native ExtEPG UI's current channel mapping export.
Preview the import using the existing helper:

```sh
python3 -I -B addons/iptv/extepg.py --dvb-owner-preview \
  --database /path/to/suite.db \
  --mapping-file dvb-mapping.json --inventory catalog.json \
  --xmltv guide.xml.gz --extepg-map channelmap.conf --port 8080
```

The optional `extepgHandoff` evidence distinguishes
`unmapped_in_export`, `partial_in_export`, `complete_in_export` and
`conflict`. For the manifest's exact source only, the parser compares
native channel ID, external channel key and source position, including
duplicate/extra rows. A conflicting row in the same source scope is
not publishable: ExtEPG's source-level import deletes events not
delivered by that source. Foreign source/EIT rows are not changed.
Missing rows are permitted because first import makes the external
channels available for mapping. Snapshot evidence is not proof of the
owner's current database state or provider identity.

Copy the returned `extepgHandoff.publicationDigest` after reviewing the
source, port, mapping and XMLTV. Reuse the same input paths for the
one-shot command (replace the placeholder with the actual digest):

```sh
python3 -I -B addons/iptv/extepg.py --dvb-extepg-publish \
  --database /path/to/suite.db \
  --mapping-file dvb-mapping.json --inventory catalog.json \
  --xmltv guide.xml.gz --extepg-map channelmap.conf --port 8080 \
  --approval PREVIEW_SHA256
```

The helper independently revalidates the manifest, exact inventory,
guide and owner export and compares a digest of those effective inputs
and the loopback port. It reuses `send()` to POST the filtered XMLTV
under `dvb-<source-id>`. A successful HTTP 2xx is reported as
`publication=accepted`; nothing claims native import, merge, or VDR
readback. On first import, choose the newly available source channels in
the ExtEPG channel mapping editor, using the proposed rows/positions,
then export the map once more and check the new snapshot. For a failed
or interrupted import, inspect the owner and explicitly preview again;
no automatic recovery or signal is sent. The existing IPTV publication
path and epgd owner are untouched. Section 25 adds coordinated DVB
backend withdrawal using the existing private checkpoint directory.
Actual native map/EPG acceptance remains open.


## 24. Explicit DVB epgd publication (IPTV.6h)

For target `epgd`, the local operator reuses the existing IPTV epgd
publisher from section 14 rather than adding a second XMLTV/map writer.
The existing private guide directory beside the Suite database is used
(`secrets/iptv`, existing owner/mode checks); the database is not opened
or modified by this action. The existing target paths and owner-created
output files must be used for both IPTV and DVB.

The registry uses the same wanted/applied projection fields and already
approved target lock. DVB entries have a distinct key
`<backend>/dvb:<source-id>` and the DVB-qualified compact XMLTV IDs from
section 21; IPTV entry keys, projections, priorities and checkpoint
format stay unchanged. Per-channel merge values are read from the
manifest. No new persisted state field, service, grant or table.
The optional MLD owner's existing managed block grammar accepts the
explicit generated DVB IDs (satellite, cable and terrestrial, including
optional RID) as well as the existing IPTV rows. Manual/native external
mappings retain precedence; EIT rows are not replaced.

Use the current complete catalog and local XMLTV input as before. The
database and epgd paths below are placeholders for the already
configured target on the actual system; never guess them or change
permissions. A separately managed foreign XMLTV feed, if already in
use, is inherited from the same existing registry or supplied via
`--epgd-foreign`.

```sh
python3 -I -B addons/iptv/extepg.py --dvb-epgd-preview \
  --database /path/to/suite.db --mapping-file dvb-mapping.json \
  --inventory catalog.json --xmltv guide.xml.gz \
  --epgd-xml /path/to/shared.xml --epgd-fragment /path/to/suite-rows.conf \
  --epgd-map /path/to/channelmap.conf
```

This checks existing owner files and the combined source projection,
returns the exact wanted source fragment, `owner_pending` or
`present_in_owner_file` and an approval digest, without creating a
lock, editing any file, contacting the daemon or changing registry
membership. The digest binds the source input files, target identity,
actual owner map snapshot, combined planned outputs and registry
projection. The existing target lock rechecks the approved plan and
caller inputs before writing. A concurrent IPTV/foreign source update
or owner map change requires another explicit preview; it is not
overwritten by the stale plan. Duplicate exact DVB wanted rows or
conflicting external rows are not treated as an adopted mapping.

```sh
python3 -I -B addons/iptv/extepg.py --dvb-epgd-publish \
  --database /path/to/suite.db --mapping-file dvb-mapping.json \
  --inventory catalog.json --xmltv guide.xml.gz \
  --epgd-xml /path/to/shared.xml --epgd-fragment /path/to/suite-rows.conf \
  --epgd-map /path/to/channelmap.conf --approval PREVIEW_SHA256
```

The first publish ordinarily returns `owner_pending`: the fragment is
provided to the existing owner and the previous combined XML is
preserved. The native owner must apply the rows (manual configuration
or the optional MLD proposal once adopted by MLD). Obtain a fresh
preview, then explicitly publish again. Only if the exact rows are
present does the validated DVB projection advance into the combined
XML; status `published` means the file was published, not that epgd
reloaded the mapping, imported programmes or VDR received them.
Existing IPTV and foreign feed projections are retained, and no
read-only check resumes interrupted writes. On interruption, repeat
the explicit preview/publish against the same target.

For explicit withdrawal, use `--dvb-epgd-remove` with the same database,
mapping file and three epgd paths (inventory/XMLTV input not needed).
Only the matching DVB registry membership is withdrawn, other sources
and EIT remain. The owner must adopt the changed fragment; already
imported events can remain until expiry. A source recorded on a
different target must be removed there first; this command does not
change any ExtEPG configuration. Cross-backend switch coordination is
not implemented by this slice: prior standalone DVB ExtEPG imports do
not have a shared checkpoint, so the operator must withdraw the
previous owner's mapping before deliberately choosing the other
backend. No automatic migration or duplicate import is claimed.

The MLD owner patch remains a proposal, not an installed or adopted
distribution change. Focused fixtures cover mixed IPTV/DVB providers
with identical provider ID/key, foreign feed, DVB EIT, per-channel
merge, missing/duplicate/conflicting map rows, owner adoption, stale
approval, interrupted write, concurrent IPTV update, and scoped
withdrawal. Real epgd mapping reload, XMLTV import and native VDR
readback, MLD and yaVDR acceptance remain NOT_VERIFIED.


## 25. Coordinated DVB backend withdrawal and switch (IPTV.6k)

Both local DVB publication paths now require the existing Suite database
location to identify the same private checkpoint directory. No database
access beyond resolving its location is needed. A source retains its
stable provider ID and native backend ID when changing guide owners.
The existing checkpoint fields and source lock record the chosen owner
and target before mutating publication. Pending/failed publication
also blocks publication to the other owner. Preview remains read-only;
an explicit new preview and approval authorize the next publication.
No scheduler, new schema, permission, native map writer or automatic
recovery is introduced.

To switch from ExtEPG, retain the old manifest, remove the source's
mapping in the native ExtEPG owner UI and obtain a fresh export. Check
withdrawal using the original port and database location:

```sh
python3 -I -B addons/iptv/extepg.py --dvb-extepg-remove \
  --database /path/to/suite.db --mapping-file old-extepg.json \
  --extepg-map channelmap.conf --port 8080
```

Only `withdrawn_in_export` releases that checkpoint. The export is
operator-provided snapshot evidence, not proof of the live database.
No HTTP deletion, signal or native mapping edit occurs. Then save a
manifest with the same source ID and new epgd target/merge priorities
and explicitly preview and publish as in section 24.

To switch from epgd, use `--dvb-epgd-remove` with the original manifest,
database and epgd paths. The source projection is withdrawn from the
shared input/fragment; the checkpoint stays bound to epgd while any
current or previously recorded compact external ID remains in its map.
The native owner must apply the revised fragment; repeat the explicit
remove until it reports `withdrawn`. Then use the new ExtEPG manifest,
current native export, and database-bound preview/publish (section 23).
Existing IPTV, EIT and foreign feed entries remain intact. Previously
imported events can remain until expiry; no blanket event purge occurs.

Untracked standalone ExtEPG imports predating this coordination cannot
be discovered from the shared registry. The operator must verify and
withdraw the previous owner before the first managed publication. If
an explicit withdrawal observes legacy rows, the checkpoint blocks
switching until their absence is confirmed. Existing epgd registry
membership blocks ExtEPG regardless of the checkpoint. Do not use
different checkpoint roots to bypass ownership.

Real ExtEPG/epgd reload, import and native VDR readback are still
NOT_VERIFIED; the MLD owner proposal has not been adopted.


## 26. Native VDR airing readback and interrupted first publication (IPTV.6l)

Compare an exact XMLTV key and explicitly chosen native DVB/IPTV channel
against a fresh, read-only VDR SVDRP response. The existing
[`LSTE` command](https://github.com/vdr-projects/vdr/blob/master/svdrp.c)
accepts a native channel ID and a Unix timestamp; the
[EPG records](https://github.com/vdr-projects/vdr/wiki/VDR-File-Formats-and-Conventions#epg-data)
contain a native event identity, start, duration and title. No new
VDR/API command, service, polling or configuration is required.

On the intended VDR, use the exact native channel ID, XMLTV channel key
and the **original** XMLTV input used for publication. Set MINUTES to
the configured time correction (zero if none). Choose an airing which
is present in the input, using the same Unix timestamp for both commands:

```sh
(
  set -o pipefail
  CHANNEL='C-1-2-3'  # replace with the actual native channel ID
  KEY='One.de'      # replace with the exact guide key, including any @feed
  GUIDE='/path/to/original-guide.xml.gz'
  MINUTES=0
  AT=$(date +%s)
  timeout 15s svdrpsend LSTE "$CHANNEL" AT "$AT" |
    python3 -I -B addons/iptv/extepg.py --native-readback \
      --native-id "$CHANNEL" --xmltv-id "$KEY" --xmltv "$GUIDE" \
      --minutes "$MINUTES" --at "$AT"
)
```

The same command supports `--svdrp-output /path/to/saved-reply.txt`
instead of stdin if both commands were run at the same chosen timestamp.
The helper bounds the reply to 1 MiB and checks the response framing,
exact channel ID, completed events, and the requested time. A different
channel, truncated or failed reply is not a successful observation.
It compares the exact title and UTC start/end, including the configured
time correction; no fuzzy matching or replacement of native events.
Results contain counts, selected channel/time and only on an exact
match the native event ID. No programme titles or provider credentials
are returned.

| Comparison | Meaning |
| --- | --- |
| exact_in_native_reply | One XMLTV airing and one VDR event match title and times exactly (exit 0). |
| different_in_native_reply | Both present, but title or interval differs. |
| not_observed | No event returned by the complete LSTE reply for the chosen time. |
| no_expected_programme | Selected XMLTV channel has no airing at that timestamp. |
| ambiguous | More than one expected or observed event covers that time. |

Nonmatching valid observations exit 2; malformed/failed inputs exit 1.
A matching native event still does **not** prove which EPG backend
supplied it or that a just-completed import caused it. EIT or an existing
identical event may explain the match, as may the operator's supplied
saved reply. A nonmatch is not proof of failure; owner merge policy,
reload delay, feed differences and time settings must be considered.
All results retain `importVerified=false`. Do not trigger a retry,
delete hashes, clear EPG, change timers or restart VDR based on this
comparison. For real acceptance retain coherent before/after evidence
on the same host, observe the owner import, verify actual native event
detail, then separately test the existing timer/recording/playback flows
with operator approval. Resource and uninterrupted-operation measurements
remain real-system tasks.

The epgd regression fixture additionally simulates an interruption after
the first DVB fragment write but before registry commit: the already
persisted source checkpoint prevents an opposite-owner handoff, the
preview is read-only, and only explicit reapproval completes publication.
Existing IPTV and foreign inputs remain preserved. No new recovery
mechanism or persistent fields.


### Paired native observations (IPTV.6l)

For controlled acceptance, capture two complete read-only LSTE replies
on the same VDR, for the same channel and **fixed** Unix timestamp
before and after the separately approved owner handoff/import. Choose
an airing in the original XMLTV file, not a moving current-time query.
Keep the private raw replies locally (titles/descriptions are not
redacted there), and record the original guide file's SHA-256 before
handoff. Do not overwrite that guide or select a different generation
between the observations. No automatic import, wait loop or retry is
part of this procedure.

Example from the repository root, with the original variables from the
single-readback example above set in the operator's shell:

```sh
# Before the separately controlled publication/import:
EVIDENCE=$(mktemp -d)
sha256sum -- "$GUIDE"
(umask 077; timeout 15s svdrpsend LSTE "$CHANNEL" AT "$AT" > "$EVIDENCE/before.txt")
# Check the command succeeded before continuing; then observe actual
# provider-side mapping and import through the existing owner's controls.

# After the independently observed owner import, reuse the same AT:
(umask 077; timeout 15s svdrpsend LSTE "$CHANNEL" AT "$AT" > "$EVIDENCE/after.txt")
# Check the capture succeeded, then compare:
python3 -I -B addons/iptv/extepg.py --native-readback \
  --native-id "$CHANNEL" --xmltv-id "$KEY" --xmltv "$GUIDE" \
  --minutes "$MINUTES" --at "$AT" \
  --before-svdrp-output "$EVIDENCE/before.txt" \
  --svdrp-output "$EVIDENCE/after.txt"
```

The optional earlier reply reuses the exact existing bounded parser and
one prepared XMLTV airing. The result retains both comparison states,
counts and matching native event IDs, the corrected comparison scope,
and the SHA-256 of the original XMLTV bytes (including compression).
Compare this hash with the recorded pre-handoff hash. No programme
title, description, file path, source name, credential or raw reply is
printed. Results are classified as follows:

| Transition | Meaning |
| --- | --- |
| became_exact | No exact match before; exact title and interval observed after (exit 0). |
| already_exact | Exact before and after, even if the native event ID changed. |
| lost_exact | Exact before, no exact match after. |
| no_exact_observed | Neither complete reply contains an exact match. |
| inconclusive | Ambiguous airing/event or no expected airing. |

All other valid observations exit 2, malformed or unreadable inputs
exit 1 without a comparison. The original single-reply output and
exit-code contract remain unchanged. The caller supplies the order and
scope of saved replies; their chronology or authentication is not
verified by the helper. Even `became_exact` is an observed difference,
not proof of the importing backend, causation, fresh owner adoption
or complete guide coverage. Retain owner import evidence separately;
`sourceAttribution=not_verified` and `importVerified=false` remain
mandatory. Timer, recording and playback acceptance are separate.



## 27. Authorized DVB worker handoff adapter (IPTV.6g/6k)

The existing local DVB ExtEPG and epgd publishers now expose a bounded
worker-facing `--dvb-web-preview` / `--dvb-web-publish` entry in the same
Python helper. This is the first implementation slice of the maintainer's
approved direct Settings API/worker integration, **not an exposed HTTP
route**. No second EPG writer or operation journal is introduced.

The adapter takes trusted Core-owned temporary mapping, XMLTV and complete
catalog snapshots, plus a native ExtEPG export for that owner only.
The future caller must produce the channel inventory from the existing
backend-scoped snapshot owner on each preview/publish, not accept a
browser-supplied catalog or path. The files are private staged regular
files (0600); existing bounded reads and mapping/guide validation are
reused. The original CLI inputs/approvals remain compatible. The future
HTTP ingestion must bound uploads before allocating/staging data, keep
them out of logs and durable operation payloads and clean up on every
result. No such HTTP ingestion or upload is added by this adapter.

For target configuration, the worker takes the existing opaque
`iptv-guide-<id>.env` profile ID (default: the DVB provider ID). A
previously configured profile for the same backend can be reused by DVB
without inventing an IPTV source. Profile bytes are interpreted by the
existing literal-only `web_target`; only the configured loopback port and
epgd owner paths are used. No browser chooses a filesystem target or
executable. The existing profile is not written, no new config format or
rights are required. The actual configured owner still needs to exist.

The adapter reuses the durable admin identity/grant and backend
generation check (`web_authority`), independent of IPTV activation.
The original DVB plan digest is bound to admin identity, backend
generation, source, selected profile and exact profile bytes. The
publisher checks authority again inside the existing source/target locks
immediately before checkpoint/publication. A changed guide, target,
owner map, configuration, actor or backend generation invalidates
approval; pure preview remains read-only. Responses: scoped backend,
source, target, mapped count, mapping evidence, opaque digest (or null)
and `nativeImport=not_verified` for preview; `{"status":"sent"}` or
`{"status":"pending"}` for successful handoff. No XMLTV, map rows,
provider secrets or paths in the output.

Focused fixtures use a database with **no IPTV source or activation
tables**; test first epgd fragment/owner adoption, explicit publish from
restaged identical private snapshots, ExtEPG handoff, profile or content
change, foreign inventory, actor/permission and generation revocation
within the publication lock and CLI result redaction. Source-level
evidence only. Section 28 implements durable DVB-scoped reservation without an IPTV
SourceMetadata dependency. The caller must still recheck local backend
writability and current native inventory and connect the authenticated
admin/CSRF API and Settings preview/publish. C++ HTTP route, live uploads
and real native owner acceptance remain NOT_VERIFIED; no productive
deployment performed.



## 28. Durable DVB worker reservation (IPTV.6g/6k)

The existing C++ refresh worker accepts a DVB publication callback via
`startDvbGuide`. It shares the existing single worker, busy handling,
durable mutation journal and notification mechanism, but uses resource
`DvbGuide` and action family `dvb.guide.publish`. It does not read or
create an IPTV source row and does not invalidate the IPTV catalog.
No database migration, new service, grant or persistent payload is used.

The caller supplies a canonical 32-character lowercase hexadecimal DVB
source ID, 64-character approval and request digests, actor, backend,
backend generation, idempotency key and live admission callback. The
request digest must bind the exact intended private inputs; no raw XMLTV,
mapping, credentials or profile contents enter the journal. Same-scope
replay rechecks admission and returns the original operation only when
the approval, request and generation match. It never schedules a second
callback. Existing IPTV scopes remain distinct even with the same ID/key.

The worker checks admission before dispatch and passes a live admission
check to the callback. A sent or owner-pending result confirms handoff
only, not native import; an ambiguous result or exception after dispatch
is recorded as outcome unknown. Startup recovery marks accepted/queued
DVB operations as failed before dispatch and dispatching/executed-unverified
operations as outcome unknown. No publication is retried automatically.

The focused C++ lifecycle fixture with SQLite 3.46.1 covers existing IPTV
operations and DVB reservation, replay, changed inputs/generation,
revocation, shared contention, callback exception and startup recovery.
The future HTTP caller must still own input staging, bounds, native
inventory, admin/CSRF and backend checks and connect the Python adapter.
Full daemon integration, browser actions and installed owner acceptance
are not verified by this fixture.



## 29. Core-to-helper process bridge (IPTV.6g/6k)

`DvbGuideWorker` is the C++ caller interface for the existing Python
publisher. Its publication submission uses `startDvbGuide` and passes a
live admission callback and the worker stop flag to the same process
runner used by IPTV. No second worker or persistent request payload is
introduced. Preview returns a typed, scoped mapping status and optional
approval digest; only the declared redacted schema is accepted. A child
that did not start is not dispatched. A started child whose outcome is
not confirmed is unknown, never retried. A pending or sent response is
handoff only, not a native import.

The caller supplies the configured trusted helper/database paths, actor,
backend generation, opaque source/owner profile and input bytes; the
fresh complete inventory is acquired by a separate server-owned callback
on the existing worker, not supplied in the browser payload. The digest
of the exact request fields binds journal idempotency; the helper's
approval independently binds the fresh inventory, guide and owner data.
The helper explicitly compares Core's expected source and target with
the manifest before resolving/publishing the owner plan.

Existing helper input bounds (1 MiB mapping, 64 MiB guide and inventory,
16 MiB ExtEPG owner export) apply before staging. Each call creates an
exclusive private temporary directory and new 0600 files only; no
existing file permissions are changed. Only generated paths enter child
arguments. Staged files are removed on normal return, error or cancellation;
abrupt Core process death can leave a private temporary directory, and
does not authorize an automatic replay or deletion of other directories.
The helper and child-output limit remain the same existing bounded
process interface. No provider data, private path or arbitrary child
output is returned as status.

The focused fixture exercises the C++ bridge against the real Python
epgd helper and its private SQLite authorization fixture, including
owner pending, owner adoption, mismatched source/target, revoked
admission, private staging cleanup and redacted results. The durable
worker fixture separately uses SQLite with a child-process fixture to
prove reservation, handoff, replay and digest conflicts. ExtEPG preview
is covered without a real owner service.

Production HTTP integration still has to connect the existing admin/CSRF
gate, a bounded upload ingress before buffering, the native snapshot
owner and Settings UI to this interface. Nothing in this slice registers
a new HTTP route or claims an installed backend/import is verified.



## 30. DVB HTTP preview and publication (IPTV.6g/6k)

The existing administrator Browser Session/CSRF gate admits POST
`/api/v1/addons/iptv/dvb-guide-preview` and
`/api/v1/addons/iptv/dvb-guide-publish`. The current local backend write
policy, durable admin grant and runtime generation are reused without
requiring an active IPTV source or IPTV activation. No new permission or
service. The security audit does not extract operation IDs from uploaded
binary content. The existing worker and its journal remain authoritative.

Wire format: one UTF-8 JSON metadata line (maximum 2048 bytes, followed by
LF), then exactly `mappingBytes` mapping bytes, `xmltvBytes` raw or compressed
XMLTV bytes and `ownerBytes` ExtEPG owner-export bytes, in that order. The
metadata keys are ordered as in this example (lengths illustrative):

```json
{"backendId":"local","sourceId":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa","target":"epgd","profileId":"","approval":"","mappingBytes":100,"xmltvBytes":200,"ownerBytes":0}
```

The existing input bounds are 1 MiB mapping, 64 MiB guide and 16 MiB
ExtEPG export; epgd has zero owner bytes. The request uses fixed
Content-Length; malformed, duplicate or transfer-encoded length is
rejected with 400, exceeding the total wire limit with 413. These are
route-specific checks performed before receiving further body bytes.
Existing listener authentication runs on the complete request; this is
a per-request upload bound, not a pre-authenticated streaming transport
or a new global connection limit. No file paths, actor, generation or
native inventory are client fields. A malformed envelope returns 422.

Preview uses an empty approval and returns the existing redacted mapping,
digest and native-import status. Publication supplies that digest plus
the existing Idempotency-Key header, and returns 202 with operation ID and
state. It is not proof of imported EPG. Each complete request acquires
the existing native full-catalog projection on the serial Core owner,
validates completeness, backend and distinct IDs, and captures an
immutable sorted identity-only snapshot. This avoids reading the mutable
backend registry on the worker thread. Preview uses the existing deferred
read completion, publication the existing durable worker; the same
admin/generation callback is rechecked on both paths. Snapshot changes
between requests change the helper approval; no browser-supplied catalog
can substitute for it.

Focused tests cover binary envelope, mismatched lengths and private
metadata, complete native inventory, real TCP ingress for malformed and
oversized lengths, ordinary fragmented request regression and existing
admin/CSRF gate behavior. Core daemon initialization and HTTP router
syntax compilation passed. The full listener suite encountered a
native OSD Unix-socket fixture failure locally; the targeted TCP tests
passed independently. No production installation or live import
acceptance performed. Settings UI is still to be connected.

## 31. DVB Settings preview and explicit handoff (IPTV.6g/6k)

The common Settings → VDR & Backend mapping list retains its local checks
and portable mapping/catalog exports. Server preview is a separate user
action and uploads the original selected XMLTV file (plain or gzip), the
mapping draft and, for ExtEPG, the current owner export. An optional
existing 32-character profile identity selects the private profile; an
empty identity resolves to the draft's source identity. The browser
does not configure target paths or send inventory. The reference JS
client builds the section 30 byte envelope with raw Blobs and the
existing browser session CSRF headers. The server remains the authority
for authorization, inventory, profile and approval validation.

Preview must match the backend, source, target, mapping count and
supported owner-evidence state. Only a valid digest enables the separate
explicit publication button. Edits to the input file, mapping, target,
priority, time correction, profile or owner export invalidate the
approval and cancel pending previews. Preview is not publication.
Publication sends exactly the approved payload with a new opaque
idempotency key. Uncertain submission can be explicitly retried with
the identical payload and key while that preview remains mounted.
There is no automatic replay or automatic backend switch.

The existing actor-scoped operation SSE channel triggers scoped reads
on initial attachment, reconnect and relevant operation/resync events;
manual refresh remains available. A resolved handoff is not a
confirmed owner-file adoption or native VDR import. Only the opaque
operation identity and status survive a Settings rerender in memory,
not the original files or approval payload. Leaving the view closes
its stream and cancels reads, not an already submitted operation.
After a page reload or sign-out the in-memory association is lost;
verify an uncertain handoff through its known operation ID or the
native owner before requesting another publication.

Focused binary-framing and client/DOM tests cover stale preview,
explicit submission, unchanged retry and operation updates. The
installed browser, effective proxy upload limit, daemon runtime,
real MLD/yaVDR owner adoption and native import remain unverified.
No installation, new persistent state, permission or service.
