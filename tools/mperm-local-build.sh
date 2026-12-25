#!/bin/bash
# Build only; no installation or service restart.
REPO=/home/yavdr/vdr-suite
WORK=/home/yavdr/vdr-suite-mperm-worktree
PATCH=${1:?Specify consolidated patch path}
PATCH=$(realpath "$PATCH") || exit 1
BRANCH=work/media-permissions-simplification
git -C "$REPO" fetch origin "$BRANCH" || exit 1
if [ ! -d "$WORK" ]; then
 git -C "$REPO" worktree add --detach "$WORK" "origin/$BRANCH" || exit 1
fi
cd "$WORK" || exit 1
if git apply --check "$PATCH"; then
 git apply "$PATCH" || exit 1
elif git apply --reverse --check "$PATCH"; then
 echo 'Patch already applied'
else
 exit 1
fi
git diff --check || exit 1
make -j2 addon-media-fileop daemon backend-agent || exit 1
make test-addon-media-fileop || exit 1
python3 -B tools/test_packaging_backend_agent_autostart.py || exit 1
echo MPERM_BUILD=PASS
