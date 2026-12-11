#!/usr/bin/env bash
# Root-only, offline Media Tools directory configuration after first install.
# --reconcile updates only the existing systemd path drop-in for an explicitly
# reviewed source inventory; it never replaces the web-managed inventory.
# The Backend Agent must be stopped by the administrator before running this.
set -Eeuo pipefail
stop() { printf 'MEDIA_TOOLS_CONFIG=STOP %s\n' "$*" >&2; exit 1; }

if [ "$#" -eq 1 ] && [ "$1" = --help ]; then
  echo 'Usage: configure_media_tools_paths.sh SOURCE_ROOT VIDEO_ROOT'
  echo '       configure_media_tools_paths.sh --reconcile VIDEO_ROOT SOURCE_ROOT [SOURCE_ROOT ...]'
  echo 'For reconciliation, provide the reviewed local media paths in inventory order.'
  echo 'Supply the actual import directory and video root of this VDR backend.'
  echo 'Stop the Backend Agent before using; restart it only after reviewing the result.'
  exit 0
fi
RECONCILE=0
if [ "${1:-}" = --reconcile ]; then
  RECONCILE=1
  shift
  [ "$#" -ge 2 ] || stop 'provide the actual VIDEO_ROOT and reviewed SOURCE_ROOT entries'
  VIDEO=$1
  shift
  SOURCES=("$@")
else
  [ "$#" -eq 2 ] || stop 'provide both actual SOURCE_ROOT and VIDEO_ROOT'
  SOURCES=("$1")
  VIDEO=$2
fi
[ "$(id -u)" -eq 0 ] || stop 'root required'
for cmd in realpath stat flock mktemp systemctl find grep id getent sed; do
  command -v "$cmd" >/dev/null || stop "missing tool $cmd"
done
BACKEND=$(sed -n 's/^BACKEND_ID=//p' /etc/vdr-suite/backend-agent.conf | head -n 1)
[[ "$BACKEND" =~ ^[A-Za-z0-9_.:-]{1,128}$ ]] &&
  [ "$BACKEND" != . ] && [ "$BACKEND" != .. ] || stop 'backend not configured'

# Do not interrupt an active/authorized Agent job: operator must stop it safely.
systemctl is-active --quiet vdr-suite-backend-agent &&
  stop 'Backend Agent running; stop it safely before reconfiguration'
# Source configuration grants no execution capability. Runtime package trust
# and user authorization are checked independently by Core and Agent.
AGENT_ACCOUNT=$(systemctl show -p User --value vdr-suite-backend-agent) ||
  stop 'cannot inspect Agent service account'
[[ "$AGENT_ACCOUNT" =~ ^[a-z_][a-z0-9_-]*[$]?$ ]] &&
  [ "$AGENT_ACCOUNT" != root ] &&
  id "$AGENT_ACCOUNT" >/dev/null 2>&1 ||
  stop 'unrecognized Backend Agent service account'

for dir in "${SOURCES[@]}" "$VIDEO"; do
  [[ "$dir" = /* && "$dir" != *$'\t'* && "$dir" != *$'\n'* ]] ||
    stop 'unsafe media path'
  [ -d "$dir" ] && [ "$(realpath -e "$dir")" = "$dir" ] ||
    stop "directory absent or noncanonical: $dir"
  if [ "$RECONCILE" -eq 1 ]; then
    [[ "$dir" != / && "$dir" != *[[:cntrl:]]* ]] ||
      stop 'unsafe media path for reconciliation'
  fi
done
for SOURCE in "${SOURCES[@]}"; do
  [ "$SOURCE" != "$VIDEO" ] || stop 'source equals video root'
  case "$SOURCE" in /home/*|/root/*|/run/user/*)
    stop 'source hidden by Backend Agent ProtectHome sandbox' ;;
  esac
done
if [ "$RECONCILE" -eq 0 ]; then
  command -v sudo >/dev/null || stop 'missing tool sudo'
  [[ "$VIDEO" =~ ^/[a-zA-Z0-9_./-]+$ ]] ||
    stop 'video root incompatible with systemd ReadWritePaths'
  sudo -u "$AGENT_ACCOUNT" test -r "${SOURCES[0]}" || stop 'Agent cannot read source'
  sudo -u "$AGENT_ACCOUNT" test -w "$VIDEO" || stop 'Agent cannot write video root'
else
  # The host account probe is advisory, not a service-namespace test.
  # Native DAC/ACL and systemd write paths are independent: do not prevent
  # configuring an explicitly reviewed write path when DAC still needs repair.
  if command -v sudo >/dev/null; then
    if sudo -u "$AGENT_ACCOUNT" test -w "$VIDEO" &&
       sudo -u "$AGENT_ACCOUNT" test -x "$VIDEO"; then
      echo 'MEDIA_TOOLS_HOST_ACCOUNT_TARGET=WRITABLE'
    else
      echo 'MEDIA_TOOLS_HOST_ACCOUNT_TARGET=NOT_WRITABLE'
    fi
  else
    echo 'MEDIA_TOOLS_HOST_ACCOUNT_TARGET=NOT_CHECKED'
  fi
fi

LEDGER_DIR=/etc/vdr-suite/addon-sources
OVERRIDE_DIR=/etc/systemd/system/vdr-suite-backend-agent.service.d
LEDGER=$LEDGER_DIR/media-import.tsv
OVERRIDE=$OVERRIDE_DIR/20-media-tools.conf
LOCK=/etc/vdr-suite/addon-approvals/rectools.import-running.lock

for dir in /etc/vdr-suite /etc/vdr-suite/addon-approvals "$LEDGER_DIR" /etc/systemd/system; do
  [ -d "$dir" ] && [ ! -L "$dir" ] &&
    [ "$(stat -c %u "$dir")" = 0 ] &&
    [ -z "$(find "$dir" -maxdepth 0 -perm /022 -print)" ] ||
    stop "unsafe root-controlled directory: $dir"
done
if [ ! -e "$OVERRIDE_DIR" ] && [ ! -L "$OVERRIDE_DIR" ]; then
  mkdir -m 0755 "$OVERRIDE_DIR" || stop 'cannot create service drop-in directory'
fi
[ -d "$OVERRIDE_DIR" ] && [ ! -L "$OVERRIDE_DIR" ] &&
  [ "$(stat -c %u "$OVERRIDE_DIR")" = 0 ] &&
  [ -z "$(find "$OVERRIDE_DIR" -maxdepth 0 -perm /022 -print)" ] ||
  stop 'unsafe service drop-in directory'
[ -f "$LOCK" ] && [ ! -L "$LOCK" ] &&
  [ "$(stat -c %u "$LOCK")" = 0 ] || stop 'maintenance lock missing or untrusted'
exec 9<>"$LOCK"
flock -n -x 9 || stop 'Media Tools maintenance in progress'

for file in "$LEDGER" "$OVERRIDE"; do
  if [ -e "$file" ] || [ -L "$file" ]; then
    [ -f "$file" ] && [ ! -L "$file" ] &&
      [ "$(stat -c %u "$file")" = 0 ] &&
      [ "$(stat -c %h "$file")" = 1 ] &&
      [ -z "$(find "$file" -maxdepth 0 -perm /022 -print)" ] ||
      stop "unsafe existing configuration: $file"
  fi
done
if [ "$RECONCILE" -eq 1 ]; then
  [ -f "$LEDGER" ] || stop 'no configured source inventory'
  mapfile -t entries < "$LEDGER"
  [ "${#entries[@]}" -eq "${#SOURCES[@]}" ] ||
    stop 'reviewed media roots do not match configured inventory'
  for index in "${!SOURCES[@]}"; do
    source_id=local-media-import
    if [ "$index" -gt 0 ]; then
      printf -v source_id 'local-media-root-%04d' "$index"
    fi
    expected="$BACKEND"$'\t'"$source_id"$'\t'"${SOURCES[index]}"$'\t'"$VIDEO"$'\t''*'
    # Accept both the legacy five-column and named six-column inventory.
    [[ "${entries[index]}" = "$expected" ||
       "${entries[index]}" = "$expected"$'\t'?* ]] ||
      stop 'reviewed media roots do not match configured inventory'
  done
elif [ -f "$LEDGER" ]; then
  mapfile -t entries < "$LEDGER"
  [ "${#entries[@]}" -eq 1 ] &&
    [[ "${entries[0]}" = "$BACKEND"$'\t'local-media-import$'\t'* ]] ||
    stop 'custom source inventory; refuse to overwrite'
fi
# The named drop-in may contain only the old Suite-generated service settings
# or the new path-only form. Never replace another administrator's directives.
if [ -f "$OVERRIDE" ]; then
  while IFS= read -r line; do
    case "$line" in
      ''|'[Service]'|'ExecStart='|'ExecStart=/usr/sbin/vdr-suite-backend-agent --config /etc/vdr-suite/backend-agent.conf --enable-media-import --enable-media-shrink --media-shrink-state-dir /var/lib/vdr-suite/backend-agent/media-shrink'|ReadWritePaths=*) ;;
      *) stop 'unrecognized Backend Agent override' ;;
    esac
  done < "$OVERRIDE"
fi

BACKUP=$(mktemp -d /root/vdr-suite-media-path-backup.XXXXXXXX) ||
  stop 'cannot create root backup'
[ ! -f "$LEDGER" ] || cp -p -- "$LEDGER" "$BACKUP/media-import.tsv"
[ ! -f "$OVERRIDE" ] || cp -p -- "$OVERRIDE" "$BACKUP/20-media-tools.conf"
echo "CONFIG_BACKUP=$BACKUP"

TEMP_LEDGER=
TEMP_OVERRIDE=
trap 'rm -f -- "${TEMP_LEDGER:-}" "${TEMP_OVERRIDE:-}"' EXIT
if [ "$RECONCILE" -eq 0 ]; then
  TEMP_LEDGER=$(mktemp "$LEDGER_DIR/.media-import.tsv.XXXXXXXX") ||
    stop 'cannot stage source inventory'
  printf '%s\tlocal-media-import\t%s\t%s\t*\n' \
    "$BACKEND" "${SOURCES[0]}" "$VIDEO" > "$TEMP_LEDGER"
  chmod 0644 "$TEMP_LEDGER"
  chown root:root "$TEMP_LEDGER"
fi
TEMP_OVERRIDE=$(mktemp "$OVERRIDE_DIR/.20-media-tools.conf.XXXXXXXX") ||
  stop 'cannot stage service override'
# One quoted systemd path per directive, with literal percent specifiers.
write_path() {
  local path=$1
  path=${path//\\/\\\\}
  path=${path//\"/\\\"}
  path=${path//%/%%}
  printf 'ReadWritePaths="%s"\n' "$path"
}
{
  printf '%s\n' '[Service]'
  if [ "$RECONCILE" -eq 1 ] && [ -f "$OVERRIDE" ]; then
    # Keep the known legacy ExecStart settings on an existing installation.
    grep '^ExecStart=' "$OVERRIDE" || true
  fi
  write_path "$VIDEO"
  for SOURCE in "${SOURCES[@]}"; do
    write_path "$SOURCE"
  done
} > "$TEMP_OVERRIDE"
chmod 0644 "$TEMP_OVERRIDE"
chown root:root "$TEMP_OVERRIDE"

# Agent stays stopped; reconciliation does not modify the source inventory.
if [ "$RECONCILE" -eq 0 ]; then
  mv -T -- "$TEMP_LEDGER" "$LEDGER" || stop 'cannot publish source inventory'
fi
mv -T -- "$TEMP_OVERRIDE" "$OVERRIDE" || stop 'cannot publish service override'
systemctl daemon-reload || stop 'systemd reload failed (Agent remains stopped)'

for SOURCE in "${SOURCES[@]}"; do
  echo "MEDIA_TOOLS_SOURCE=$SOURCE"
done
echo "MEDIA_TOOLS_VIDEO=$VIDEO"
echo 'MEDIA_TOOLS_CONFIG=PASS'
echo 'BACKEND_AGENT_RESTART=MANUAL_AFTER_REVIEW'
