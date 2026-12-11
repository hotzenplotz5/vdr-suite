# Install-Runtime Deployment Reliability Contract

Status: **Binding operational contract for repository-built yaVDR runtime acceptance.**

This contract closes the gap between a correct repository/CI state and a partially
updated live installation. It does not introduce Debian packaging and it does not
change the future package-productization roadmap.

## Problem

The source tree is not the installed runtime tree.

`web/frontend` contains source-only tests and inputs, while `install-runtime`
also composes or aliases deployable frontend files through the root
`Makefile` and additive `mk/*.mk` install hooks. A direct source-to-live copy
can therefore leave a current `index.html` next to stale or missing runtime
assets even when source and CI are correct.

The canonical truth for deployable runtime files is the output of
`install-runtime` in a clean `DESTDIR`, never the raw source tree.

## Canonical workflow

From the intended repository head:

```bash
make stage-install-runtime RUNTIME_STAGE=/tmp/vdr-suite-runtime-stage
sudo make deploy-install-runtime \
  RUNTIME_STAGE=/tmp/vdr-suite-runtime-stage \
  LIVE_ROOT=/
make check-install-runtime-deployment \
  RUNTIME_STAGE=/tmp/vdr-suite-runtime-stage \
  LIVE_ROOT=/
```

### One-shot installation without leftover staging trees

For an explicitly approved **full** runtime installation, the managed Make
entrypoint runs the same canonical stage → deploy → verify sequence:

```bash
cd /home/yavdr/vdr-suite
make install-runtime-managed
```

The target uses the existing checkout's `BUILD_DIR` (by default
`.build`), including its reusable C++ object cache. It creates one
unique temporary `RUNTIME_STAGE`, never a fresh source checkout.
**Only when the final deployment check passes** does it remove that exact
stage tree; if build, deploy or verification fails, it prints the retained
stage path for diagnosis or recovery. It does not touch SQLite databases,
database backups, VDR recordings, Git worktrees or persistent daemon-only
candidate/rollback artifacts. It does not restart services or replace the
separate approval requirements for a real installation.

The three explicit Make targets below remain supported when stages must be
reviewed separately before deployment; such operator-managed stages are not
automatically deleted.

`stage-install-runtime`:

1. builds the current runtime binaries through the existing runtime build graph;
2. removes the previous staging root;
3. invokes the existing `install-runtime` target with `DESTDIR` and
   `PREFIX=/usr`, including every additive install hook;
4. seals the resulting tree with a manifest covering the complete directory set and modes plus SHA-256/mode identity for every installed file.

The seal prevents files, directories or their modes from being modified between staging and deployment without detection.

`deploy-install-runtime` consumes only the sealed staging tree. It does not
read deployable frontend files directly from `web/frontend`.

Existing files and directories below `/etc` are preserved, matching the repository's non-destructive configuration-upgrade rule. Existing directory modes remain unchanged, including `/usr`, `/usr/share`, `/var`, `/var/lib` and `/var/cache`, except the three Suite-owned public package directories `/usr/share/vdr-suite`, its `channel-logos` and `channel-logos/vdr-suite-brand`, which are repaired to 0755 on full deployment. No recursive permission changes. In particular, staging under `umask 077` must never make these shared system directories private. Newly created shared install-runtime directories use mode `0755`; only explicitly owned private runtime directories use `0700`. An existing private directory with an unexpected mode fails closed rather than being silently chmodded. Regular install-runtime files are replaced from staging, subject to the existing `/etc` preservation rule.

The staged frontend tree at
`/usr/share/vdr-suite/web/frontend` is deployed as one complete replacement
tree. Stale live-only base files are removed by that replacement. This prevents the
known half-upgraded state where only selected frontend files were copied.

Explicitly separate optional frontend assets, `modules/image-gallery.js`
from `stage-image-gallery-runtime` and `modules/music.js` from
`stage-music-runtime`, are preserved
if already present as a regular file and not owned by the sealed base stage.
The replacement links that existing file into the candidate before swapping
trees, retaining its bytes, mode and ownership. Both full and frontend-only
deployment use the same rule. No package or manifest is required for an
existing manually installed file; no missing add-on is installed or activated.
The base stage remains independent of optional packages and authoritative for
every path it owns. Unknown extras and symlinks are not preserved. Updating
the optional asset itself remains the responsibility of its separate installer.

## Required runtime acceptance

Repository/CI success is not sufficient evidence that yaVDR is running the same
runtime candidate.

After every repository-built runtime/frontend installation used for acceptance,
`check-install-runtime-deployment` is mandatory. Acceptance is valid only when
it prints:

```text
RUNTIME_DEPLOYMENT_MATCH=YES
```

The check compares the sealed install-runtime manifest with the live
installation. Existing shared ancestor directory modes are intentionally
excluded from stage-mode comparison, since they are host-owned and must be
preserved; the three public artwork directories are checked against 0755,
and private runtime directories and the managed frontend tree are still
mode-checked. For the frontend it additionally requires an exact base file-set
match, except for the explicit regular optional assets above when not part of
the sealed stage. Its content/version is outside base acceptance. Missing or
changed base files, unknown extras, and symlinks still fail the check.

Do not use `find web/frontend` versus the live frontend as deployment evidence.
That comparison mixes source-only and composed runtime artifacts and is not an
install contract.

Do not manually cherry-pick frontend files from the source tree into
`/usr/share/vdr-suite/web/frontend`.

For a frontend-only candidate, a daemon restart is not implied by this contract.
Browser acceptance must load a fresh document/runtime after the deployment.
If runtime binaries changed, service restart and the corresponding runtime
acceptance remain separately governed by the changed slice.

## Regression guard

`tools/test_install_runtime_stage.py` reproduces the discovered failure class:

- current `index.html`;
- stale frontend content;
- a missing composed frontend artifact;
- an extra stale live-only frontend artifact.

The guard proves that the pre-deployment check fails, deployment from the sealed
stage repairs the live tree, the post-deployment check passes, existing
configuration remains unchanged, and any post-seal staging mutation is rejected.
It also verifies both deployment paths preserve the installed gallery inode,
bytes and mode while removing unknown extras, do not install an absent
gallery, reject symlinks as drift, and respect sealed stage ownership.

The guard is part of `test-ci-packaging`.

## Non-goals

This slice does not add:

- `debian/` metadata;
- package maintainer scripts;
- package upgrade/remove/purge policy;
- automatic daemon restart or activation;
- a second frontend build/composition path;
- Phase 70 or another Multiuser slice.

The existing ADR-0037 staged-install boundary remains authoritative; this
contract adds the missing safe live-deployment and acceptance discipline on top
of that boundary.

## Frontend-only candidate installation without building runtime binaries

For a browser-only PR, `stage-install-runtime` would otherwise rebuild runtime
binaries and a full `deploy` would replace them. A frontend-only acceptance
must not modify the installed daemon, backend agent, private state or /etc.

The frontend-only operation reuses the **original canonical install-runtime
composition and seal**, using an isolated `BUILD_DIR` populated with copies
of the verified installed runtime executables instead of compiling any new
binary. The seven required installed binaries must all exist; otherwise stop.
Run `make install-runtime BUILD_DIR=... DESTDIR=... PREFIX=/usr CXX=/bin/false`
inside an isolated unprivileged PR checkout, then seal that complete stage
with `python3 tools/install_runtime_stage.py seal --stage-root ...`.

With this full sealed stage, `deploy-frontend` replaces only the
composed `usr/share/vdr-suite/web/frontend` tree using the canonical
atomic tree-replacement function. It does not deploy staged binaries,
write /etc, alter daemon/agent state, modify existing directory permissions,
or restart any service. `check-frontend` verifies the full staged frontend
file set, contents and modes and prints `FRONTEND_DEPLOYMENT_MATCH=YES`.

Full and frontend-only deployment share the same optional-file preservation rule. The partial
frontend check does not claim `RUNTIME_DEPLOYMENT_MATCH=YES` and must
not substitute for full runtime acceptance when binaries change.
