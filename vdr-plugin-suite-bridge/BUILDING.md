# SuiteBridge independently of the VDR-Suite daemon

The SuiteBridge VDR plugin can be compiled and staged by itself. No VDR-Suite daemon executable, database, or Backend-Agent process is required to **build** this plugin. Its source tree uses a shared C++ header from `../core/agent/include`, so the **full repository source checkout** is still required.

Prerequisites: the target VDR's `vdr-dev`/headers, a working `vdr.pc` pkg-config definition, GNU Make, g++, and the plugin's actual transitive build requirements. Always build against the VDR API of the target machine/distribution. Do not copy one distro's plugin binary to another VDR ABI.

## Direct build (no root)

From the repository root:

```sh
make -C vdr-plugin-suite-bridge
make -C vdr-plugin-suite-bridge check-build
```

Stage without touching the running VDR:

```sh
stage="$(mktemp -d)"
make -C vdr-plugin-suite-bridge install DESTDIR="$stage"
find "$stage" -type f -name 'libvdr-suitebridge.so.*' -print
```

The destination is derived from the installed VDR's `pkg-config --variable=libdir vdr` and `pkg-config --variable=apiversion vdr`. The stage is disposable; don't run `make install` without `DESTDIR` when merely testing.

## Only the plugin Debian binary package (no daemon build)

On a Debian/Ubuntu build environment with the appropriate build dependencies installed, at the repository root:

```sh
dpkg-buildpackage -B -Pplugin-only -us -uc
```

`plugin-only` is a Debian build profile. It excludes the daemon and Backend-Agent binary packages and skips all of their build and install Make targets. The plugin binary package does not depend on the VDR-Suite daemon; it does depend on the compatible VDR ABI.

For a normal combined packaging build, omit `-Pplugin-only`. A Launchpad PPA source upload normally builds the default profile, producing the packages independently installable through APT; a plugin-only PPA source recipe is a separate future option.

## Native VDR video-root discovery

The optional read-only `PLUG suitebridge VPATH 1` command returns
VDR's own `cVideoDirectory::Name()` (SVDRP reply 900, single absolute
normalized path). No startup override, write action or config-file parsing
is performed by this command. Unsupported schemas return 504; an invalid
VDR root returns 451. Older plugin builds simply lack this command.

The daemon probes only its matching SuiteBridge backend when no explicit
per-backend root policy is supplied. A valid response becomes an authoritative
mutation root with cross-root checks. An invalid successful response disables
writes; an old/offline plugin preserves Ubuntu's legacy default. For MLD,
configure `VDR_SUITE_RECORDING_VIDEO_ROOTS` explicitly until the new bridge
is deployed and the native endpoint verified. MLD recipe and real host validation
remain separate.

## Tests and safeguards

### HbbTV presentation batch read

The local SuiteBridge control-plane HBBPRES command supports an optional
`BATCH 2 <session> <revision> <offset> <maximum-bytes>` read. It reuses the
existing vdr-plugin-web Presentation-v2 provider ABI and combines at most two
49,152-byte provider chunks into one binary `HBP1` response. The response
remains below the existing 128 KiB local-control payload limit and avoids
base64 expansion. META/CHUNK remain unchanged for older plugin builds and the
SVDRP compatibility path. The daemon falls back to the existing CHUNK reads
only when the optional BATCH verb is explicitly unsupported.


## Live VDR recording margins (read-only)

The existing private NTCREATE EXEC request optionally accepts a trailing
`aux <hex>` pair for opaque plugin metadata. Empty AUX keeps the original wire
format. The callback appends the existing managed correlation marker and the
Core verifies plugin bytes separately on readback. Older receivers reject the
extended request rather than silently dropping metadata. No second writer.

`PLUG suitebridge NTCREATE MARGINS 1` reads the running VDR's
`Setup.MarginStart` and `Setup.MarginStop` values, which are also
persisted in its `setup.conf`. The typed reply includes the plugin's
provider instance epoch and generation/revision; the daemon validates
these before constructing new native EPG timers or inactive epgsearch
SearchTimers. Unknown, stale or invalid replies are not replaced with
hard-coded margins. This feature requires a rebuilt SuiteBridge plugin
and daemon. No real VDR installation or timer creation was performed
while preparing this source change.


```sh
python3 -m unittest discover -s tools -p 'test_packaging_*.py'
python3 tools/check_packaging_tracked_artifacts.py
```

`debian/rules` must be executable (mode 100755). Build artifacts are ignored by Git, but previously tracked artifacts remain tracked: the audit checks this and never removes any files. Do not run a package build, upload, or installation on production yaVDR until clean-root build and upgrade tests have passed.

## Private transport directories in the plugin package

Debian packaging of the independent plugin now additionally contains `/usr/lib/tmpfiles.d/vdr-suite-live.conf`. Its purpose is to provision VDR-owned, mode 0700 transport subdirectories under `/run/vdr` for Live-TV/HbbTV. The plugin-only Debian build profile stages this file from `packaging/systemd/vdr-suite-live.conf` without building the daemon; the plain `make -C vdr-plugin-suite-bridge install DESTDIR=...` path still stages the plugin library only. Do not run `systemd-tmpfiles --create` or change the live VDR service during package acceptance. Fresh-install execution of the tmpfiles lifecycle remains unvalidated pending isolated installation tests.


## Public API v1 F5 – live Timer DELETE with recording stop

SuiteBridge reuses the VDR 2.8.x `cRecordControls::Stop(timer)` path before
removing a fingerprint-matched actively recording Timer under the existing
native timer write lock, following VDR's own DELT behavior. The normal
native DELETE operation remains responsible for actor/Backend/Agent fences,
idempotency, no blind retry and authoritative absence readback. Pending
Timers and unrelated native flag changes remain excluded. The real VDR
stop/readback requires a separate operator-authorized test with a disposable
recording; no such live write is implied by a successful build.


## Native status change hints (PERF-E2E.3)

Private local control operation 25 (StatusSubscribe) has no request payload.
Acknowledgement and change hints use reply 900 with `status-changed-v1`.
It shares the existing event dispatcher, not the HbbTV presentation contract.
Native callbacks increment their existing counters and set one atomic dirty bit.
MainThreadHook transfers it with try-lock; a contended dispatcher retains the
bit for the next native main-thread hook. Socket writes remain in the control
plane, never in callbacks or the hook. The full SNAP is still authoritative;
subscription/reconnect triggers a readback, and old/remote plugins retain the
existing health cadence and backoff. No native mutation operation changed.
