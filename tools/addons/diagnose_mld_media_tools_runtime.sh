#!/bin/sh
# MLD Media Tools: read-only runtime wiring check, no paths/secrets printed.
LC_ALL=C
export LC_ALL
printf '%s\n' '=== VDR-SUITE MLD MEDIA-TOOLS RUNTIME DIAG V4 ==='
printf 'TIME: '; date '+%Y-%m-%d %H:%M:%S %z'
if [ "$(id -u)" = 0 ]; then echo 'USER: ROOT'; else echo 'USER: NONROOT'; fi

pid=''
printf '\n%s\n' '=== AGENT SERVICE / LEGACY OPT-IN (OPTIONAL) ==='
if command -v systemctl >/dev/null 2>&1; then
  state=$(systemctl show vdr-suite-backend-agent -p LoadState -p ActiveState --value 2>/dev/null)
  if [ "$?" -eq 0 ] && [ -n "$state" ]; then
    printf '%s\n' "$state" | awk 'BEGIN{ORS=" "} {print} END{printf "\n"}' | sed 's/^/AGENT_SERVICE_LOAD_ACTIVE: /'
  else
    echo 'AGENT_SERVICE: DISCOVERY_UNAVAILABLE'
  fi
  if ! pid=$(systemctl show vdr-suite-backend-agent -p MainPID --value 2>/dev/null); then
    pid=''
  fi
  case "$pid" in
    ''|0|*[!0-9]*) echo 'RUNNING_AGENT_OPT_IN: UNKNOWN' ;;
    *)
      if [ -r "/proc/$pid/cmdline" ]; then
        if tr '\000' '\n' < "/proc/$pid/cmdline" | grep -Fqx -- '--enable-media-import'; then
          echo 'RUNNING_AGENT_OPT_IN: YES'
        else
          echo 'RUNNING_AGENT_OPT_IN: NO'
        fi
      else
        echo 'RUNNING_AGENT_OPT_IN: UNKNOWN'
      fi ;;
  esac
  effective=$(systemctl show vdr-suite-backend-agent -p ExecStart --value 2>/dev/null)
  if [ -z "$effective" ]; then
    echo 'UNIT_MEDIA_IMPORT_OPT_IN: UNKNOWN'
  elif printf '%s\n' "$effective" | grep -Fq -- '--enable-media-import'; then
    echo 'UNIT_MEDIA_IMPORT_OPT_IN: YES'
  else
    echo 'UNIT_MEDIA_IMPORT_OPT_IN: NO'
  fi
else
  echo 'SYSTEMCTL: NOT_AVAILABLE'
fi

printf '\n%s\n' '=== INSTALLED / RUNNING IMPORT DIAGNOSTIC MARKERS ==='
# Read binary contents only, not the environment, command line or credentials.
# A matching string confirms presence of this diagnostic, not exact provenance.
check_marker() {
  if [ ! -r "$2" ]; then
    printf '%s: UNREADABLE_OR_MISSING\n' "$1"
    return
  fi
  grep -aFq -- "$3" "$2" 2>/dev/null
  case $? in
    0) printf '%s: FOUND\n' "$1" ;;
    1) printf '%s: NOT_FOUND\n' "$1" ;;
    *) printf '%s: READ_ERROR\n' "$1" ;;
  esac
}
case "$pid" in
  0) echo 'RUNNING_AGENT_DIAG: NO_RUNNING_PID' ;;
  ''|*[!0-9]*) echo 'RUNNING_AGENT_DIAG: PID_NOT_ESTABLISHED' ;;
  *) check_marker RUNNING_AGENT_DIAG "/proc/$pid/exe" 'MEDIA_IMPORT_WORKER_DIAG' ;;
esac
check_marker INSTALLED_AGENT_DIAG /usr/sbin/vdr-suite-backend-agent 'MEDIA_IMPORT_WORKER_DIAG'
check_marker WORKER_DIAG /usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import 'recording promotion unsupported or invalid'

printf '\n%s\n' '=== IMPORT WORKER DIAGNOSTICS (LAST 24 HOURS) ==='
if command -v journalctl >/dev/null 2>&1; then
  if logs=$(journalctl -u vdr-suite-backend-agent.service --since '24 hours ago' \
      -n 4000 -o cat --no-pager 2>/dev/null); then
    # Print only the fixed diagnostic format, not unrestricted journal lines.
    if [ -z "$logs" ] || [ "$logs" = "-- No entries --" ]; then
      echo 'WORKER_DIAG_LINES: NO_VISIBLE_JOURNAL_ENTRIES'
    else
    printf '%s\n' "$logs" | awk '
      /^MEDIA_IMPORT_WORKER_DIAG operation=[a-zA-Z0-9_.:-]+ backend=[a-zA-Z0-9_.:-]+ exit=-?[0-9]+ reason=[a-z_]+$/ {
        recent[count % 20]=$0; count++
      }
      END {
        printf "WORKER_DIAG_LINES: %d\n", count
        start=(count>20 ? count-20 : 0)
        for(i=start;i<count;i++) print recent[i%20]
      }'
    fi
  else
    echo 'WORKER_DIAG_LINES: JOURNAL_UNAVAILABLE'
  fi
else
  echo 'JOURNALCTL: NOT_AVAILABLE'
fi

printf '\n%s\n' '=== ADD-ON FILES / LEGACY APPROVAL PRESENCE ==='
for name in vdr-suite-media-import vdr-suite-media-check vdr-suite-media-shrink; do
  path="/usr/libexec/vdr-suite/addons/rectools/$name"
  if [ -f "$path" ] && [ -x "$path" ]; then
    printf '%s: EXECUTABLE_PRESENT\n' "$name"
  else
    printf '%s: MISSING_OR_NOT_EXECUTABLE\n' "$name"
  fi
done
echo 'Legacy flags and approval JSON files are optional for matching trusted packages.'
for path in \
  /usr/libexec/vdr-suite/addons/rectools/addon.json \
  /usr/share/vdr-suite/addons/rectools/media-tools-install-inventory.json \
  /etc/vdr-suite/addon-approvals/rectools.json; do
  if [ -f "$path" ]; then
    printf '%s: PRESENT\n' "$path"
  else
    printf '%s: MISSING\n' "$path"
  fi
done
backend=''
conf=/etc/vdr-suite/backend-agent.conf
if [ -r "$conf" ]; then
  backend=$(awk '/^BACKEND_ID=/{n++;v=substr($0,12)} END{if(n==1) printf "%s",v}' "$conf")
fi
case "$backend" in
  ''|*[!a-zA-Z0-9_.:-]*)
    echo 'LOCAL_BACKEND_ID: INVALID_OR_MISSING'
    echo 'BACKEND_APPROVAL: NOT_CHECKED' ;;
  *)
    echo 'LOCAL_BACKEND_ID: PRESENT'
    if [ -f "/etc/vdr-suite/addon-approvals/rectools.$backend.json" ]; then
      echo 'BACKEND_APPROVAL: PRESENT'
    else
      echo 'BACKEND_APPROVAL: MISSING'
    fi ;;
esac

printf '\n%s\n' '=== IMPORT RUN LOCK (NOT AN APPROVAL) ==='
lock=/etc/vdr-suite/addon-approvals/rectools.import-running.lock
if [ -e "$lock" ] || [ -L "$lock" ]; then
  metadata=$(stat -c 'uid=%u mode=%a links=%h bytes=%s type=%F' "$lock" 2>/dev/null)
  printf 'IMPORT_RUN_LOCK: %s\n' "${metadata:-STAT_FAILED}"
else
  echo 'IMPORT_RUN_LOCK: MISSING_OR_INACCESSIBLE'
fi
echo 'Metadata alone does not establish Agent access or lock availability.'
for tool in ffmpeg ffprobe; do
  if command -v "$tool" >/dev/null 2>&1; then
    printf '%s: FOUND_IN_DIAGNOSTIC_PATH\n' "$tool"
  else
    printf '%s: NOT_FOUND_IN_DIAGNOSTIC_PATH\n' "$tool"
  fi
done

printf '\n%s\n' '=== SOURCE PATH EXISTENCE (NO PATHS) ==='
ledger=/etc/vdr-suite/addon-sources/media-import.tsv
if [ -r "$ledger" ]; then
  src=$(awk -F '\t' 'NR==1{print $3}' "$ledger")
  dst=$(awk -F '\t' 'NR==1{print $4}' "$ledger")
  if [ -n "$src" ] && [ -d "$src" ]; then echo 'IMPORT_DIRECTORY: EXISTS'; else echo 'IMPORT_DIRECTORY: MISSING'; fi
  if [ -n "$dst" ] && [ -d "$dst" ]; then echo 'RECORDING_DIRECTORY: EXISTS'; else echo 'RECORDING_DIRECTORY: MISSING'; fi
else
  echo 'SOURCE_LEDGER: MISSING_OR_UNREADABLE'
fi

printf '\n%s\n' '=== AGENT LOG COUNTS (LAST 24 HOURS) ==='
if command -v journalctl >/dev/null 2>&1; then
  if logs=$(journalctl -u vdr-suite-backend-agent --since '24 hours ago' \
    -n 1000 -o cat --no-pager 2>/dev/null); then
    if [ -z "$logs" ] || [ "$logs" = "-- No entries --" ]; then
      echo 'AGENT_LOG_COUNTS: NO_VISIBLE_JOURNAL_ENTRIES'
    else
    printf '%s\n' "$logs" | awk '
      /Media Import inventory observation unavailable/ {obs++}
      /MEDIA_IMPORT_HEARTBEAT_UNAVAILABLE=/ {heartbeat++}
      /Backend Agent synchronized/ {synced++}
      /Backend Agent heartbeat failed: accountability_unavailable/ {audit++}
      END {
        printf "SOURCE_OBSERVATION_FAILURES: %d\n",obs
        printf "IMPORT_HEARTBEAT_FAILURES: %d\n",heartbeat
        printf "SYNC_SUCCESSES: %d\n",synced
        printf "ACCOUNTABILITY_FAILURES: %d\n",audit
      }'
    fi
  else
    echo 'AGENT_LOG_COUNTS: JOURNAL_UNAVAILABLE'
  fi
else
  echo 'JOURNALCTL: NOT_AVAILABLE'
fi
printf '\n%s\n' '=== DAEMON ACCOUNTABILITY SQLITE FAILURES (LAST 24 HOURS) ==='
if command -v journalctl >/dev/null 2>&1; then
  if logs=$(journalctl -u vdr-suite-daemon --since '24 hours ago' \
    -n 4000 -o cat --no-pager 2>/dev/null); then
    if [ -z "$logs" ] || [ "$logs" = "-- No entries --" ]; then
      echo 'DAEMON_LOG_COUNTS: NO_VISIBLE_JOURNAL_ENTRIES'
    else
    printf '%s\n' "$logs" | awk '
      /accountability append .* failed: sqlite_rc=/ {
        code=$0
        sub(/^.*sqlite_rc=/, "", code)
        sub(/[^0-9].*$/, "", code)
        count++
        if (code == "5") busy++
        else if (code == "6") locked++
        else if (code == "19") constraint++
        else other++
      }
      /database is locked/ {lockedText++}
      END {
        printf "DAEMON_ACCOUNTABILITY_APPEND_FAILURES: %d\n",count
        printf "SQLITE_BUSY_RC5: %d\n",busy
        printf "SQLITE_LOCKED_RC6: %d\n",locked
        printf "SQLITE_CONSTRAINT_RC19: %d\n",constraint
        printf "SQLITE_OTHER_RC: %d\n",other
        printf "DAEMON_LOCKED_TEXT_LINES: %d\n",lockedText
      }'
    fi
  else
    echo 'DAEMON_LOG_COUNTS: JOURNAL_UNAVAILABLE'
  fi
else
  echo 'DAEMON_LOGS: NOT_AVAILABLE'
fi

echo 'Journal counts cover only visible bounded entries; no entries does not establish no failures.'
printf '%s\n' '=== END OF READ-ONLY DIAG ==='
