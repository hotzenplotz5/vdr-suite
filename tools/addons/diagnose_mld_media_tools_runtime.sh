#!/bin/sh
# MLD Media Tools: read-only runtime wiring check, no paths/secrets printed.
LC_ALL=C
export LC_ALL
printf '%s\n' '=== VDR-SUITE MLD MEDIA-TOOLS RUNTIME DIAG V5 ==='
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
check_marker WORKER_STAGE_DIAG /usr/libexec/vdr-suite/addons/rectools/vdr-suite-media-import 'MEDIA_IMPORT_STAGE='
case "$pid" in
  0|''|*[!0-9]*) echo 'RUNNING_AGENT_DETAILED_DIAG: NOT_CHECKED' ;;
  *) check_marker RUNNING_AGENT_DETAILED_DIAG "/proc/$pid/exe" 'diagnostic_exit='
     if [ -r "/proc/$pid/exe" ] && [ -r /usr/sbin/vdr-suite-backend-agent ]; then
       cmp -s "/proc/$pid/exe" /usr/sbin/vdr-suite-backend-agent
       case $? in
         0) echo 'RUNNING_INSTALLED_AGENT_BYTES: MATCH' ;;
         1) echo 'RUNNING_INSTALLED_AGENT_BYTES: DIFFERENT' ;;
         *) echo 'RUNNING_INSTALLED_AGENT_BYTES: NOT_CHECKED' ;;
       esac
     fi ;;
esac
printf '\n%s\n' '=== PACKAGE VERSIONS (IF AVAILABLE) ==='
if command -v opkg >/dev/null 2>&1; then
  opkg list-installed 2>/dev/null | awk '$1 ~ /^(vdr-suite($|-)|ffmpeg$|ffprobe$|vdr$)/ && $3 ~ /^[A-Za-z0-9.+:~_-]+$/ {print $1, $3}'
fi
if command -v dpkg-query >/dev/null 2>&1; then
  dpkg-query -W -f='${Package} ${Version}\n' 'vdr-suite*' ffmpeg vdr 2>/dev/null |
    awk '$1 ~ /^(vdr-suite($|-)|ffmpeg$|vdr$)/ && $2 ~ /^[A-Za-z0-9.+:~_-]+$/ {print $1, $2}'
fi

printf '\n%s\n' '=== IMPORT WORKER DIAGNOSTICS (LAST 7 DAYS, ALL VISIBLE BOOTS) ==='
if command -v journalctl >/dev/null 2>&1; then
  if logs=$(journalctl -u vdr-suite-backend-agent.service --since '7 days ago' \
      -n 8000 -o cat --no-pager 2>/dev/null); then
    # Print only the fixed diagnostic format, not unrestricted journal lines.
    if [ -z "$logs" ] || [ "$logs" = "-- No entries --" ]; then
      echo 'WORKER_DIAG_LINES: NO_VISIBLE_JOURNAL_ENTRIES'
    else
    printf '%s\n' "$logs" | awk '
      /^MEDIA_IMPORT_WORKER_DIAG operation=[a-zA-Z0-9_.:-]+ backend=[a-zA-Z0-9_.:-]+ exit=-?[0-9]+ reason=[a-z_]+( stage=[a-z_]+ detail=[a-z_]+ diagnostic_exit=-?[0-9]+)?$/ {
        sub(/ backend=[a-zA-Z0-9_.:-]+/, "", $0)
        recent[count % 20]=$0; count++
      }
      /^MEDIA_(REFRESH|NATIVE_SOURCE|MLD_SOURCE)_ACL=[A-Z_]+( errno=[0-9]+)?$/ {
        acl[$0]++
      }
      END {
        printf "WORKER_DIAG_LINES: %d\n", count
        start=(count>20 ? count-20 : 0)
        for(i=start;i<count;i++) print recent[i%20]
        for (line in acl) printf "%s count=%d\n", line, acl[line]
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

printf '\n%s\n' '=== CONFIGURED MEDIA PATHS / AGENT ACCESS (NO PATHS) ==='
if command -v systemctl >/dev/null 2>&1; then
  vdr_pid=$(systemctl show vdr.service -p MainPID --value 2>/dev/null)
  case "$vdr_pid" in
    ''|0|*[!0-9]*) echo 'VDR_IDENTITY: NOT_VERIFIED' ;;
    *) if [ -r "/proc/$vdr_pid/status" ]; then
         awk '/^Uid:/ {uid=$5} /^Gid:/ {gid=$5} END {
           if (uid ~ /^[0-9]+$/ && gid ~ /^[0-9]+$/)
             printf "VDR_IDENTITY: fsuid=%s fsgid=%s\n", uid, gid
           else print "VDR_IDENTITY: NOT_VERIFIED"
         }' "/proc/$vdr_pid/status"
       else echo 'VDR_IDENTITY: NOT_VERIFIED'
       fi ;;
  esac
fi
# The child only reads metadata and tests access; it never creates files,
# takes a lock, touches .update, or invokes the import worker.
if command -v python3 >/dev/null 2>&1; then
  python3 -I -B - "$pid" <<'PYDIAG'
import ctypes, errno, os, signal, stat, sys
from pathlib import Path
signal.alarm(35)

def report_path(label, path):
    try:
        info = os.stat(path)
        vfs = os.statvfs(path)
        access = "".join(c if os.access(path, flag) else "-"
                         for c, flag in (("r", os.R_OK), ("w", os.W_OK), ("x", os.X_OK)))
        print(f"{label}: mode={stat.S_IMODE(info.st_mode):04o} uid={info.st_uid} gid={info.st_gid} "
              f"access={access} free_bytes={vfs.f_bavail*vfs.f_frsize} free_inodes={vfs.f_favail} "
              f"mount_ro={bool(vfs.f_flag & os.ST_RDONLY)}")
        for attr in ("system.posix_acl_access", "system.posix_acl_default"):
            try:
                os.getxattr(path, attr)
                result = "PRESENT"
            except OSError as e:
                result = ("ABSENT" if e.errno == errno.ENODATA else
                          "UNSUPPORTED" if e.errno == errno.EOPNOTSUPP else f"ERRNO_{e.errno}")
            print(f"{label} {attr}: {result}")
    except OSError as e:
        print(f"{label}: ERRNO_{e.errno}")

try:
    rows = Path("/etc/vdr-suite/addon-sources/media-import.tsv").read_text().splitlines()
except (OSError, UnicodeError):
    rows = []
    print("SOURCE_LEDGER: MISSING_OR_UNREADABLE")
pairs = []
for row in rows:
    fields = row.split("\t")
    if len(fields) >= 5 and all(v.startswith("/") for v in fields[2:4]):
        pair = tuple(fields[2:4])
        if pair not in pairs:
            pairs.append(pair)
    else:
        print("SOURCE_LEDGER: INVALID_ROW")
print(f"CONFIGURED_SOURCE_TARGET_PAIRS: {len(pairs)}")

try:
    pid = int(sys.argv[1])
    if pid <= 1:
        raise ValueError()
    proc = Path(f"/proc/{pid}")
    fields = dict(line.split(":", 1) for line in (proc/"status").read_text().splitlines())
    uid, gid = int(fields["Uid"].split()[3]), int(fields["Gid"].split()[3])
    groups = [int(g) for g in fields["Groups"].split()]
    with open(proc/"ns/mnt", "rb") as ns:
        if os.fstat(ns.fileno()).st_ino != os.stat("/proc/self/ns/mnt").st_ino:
            if ctypes.CDLL(None, use_errno=True).setns(ns.fileno(), 0x00020000):
                raise OSError(ctypes.get_errno(), "setns")
    if os.geteuid() == 0:
        os.setgroups(groups)
        os.setgid(gid)
        os.setuid(uid)
    elif os.geteuid() != uid or os.getegid() != gid or set(os.getgroups()) != set(groups):
        raise PermissionError()
    print(f"ACCESS_CONTEXT: AGENT_MOUNT_AND_DAC uid={uid} gid={gid}")
except (OSError, ValueError, KeyError, IndexError):
    print("ACCESS_CONTEXT: NOT_VERIFIED (no effective Agent access test)")
    sys.exit(0)

if len(pairs) > 32:
    print("MEDIA_PATH_CHECK: FIRST_32_PAIRS_ONLY")
for i, (src, dst) in enumerate(pairs[:32], 1):
    report_path(f"SOURCE_{i}", src)
    report_path(f"RECORDING_ROOT_{i}", dst)
    marker = os.path.join(dst, ".update")
    try:
        info = os.lstat(marker)
        print(f"UPDATE_MARKER_{i}: mode={stat.S_IMODE(info.st_mode):04o} uid={info.st_uid} "
              f"gid={info.st_gid} writable={os.access(marker, os.W_OK)} symlink={stat.S_ISLNK(info.st_mode)}")
    except OSError as e:
        print(f"UPDATE_MARKER_{i}: ERRNO_{e.errno}")
    # Distinct from the agent's package-global rectools.import-running.lock.
    # Do not open or acquire it: the actual worker owns that operation.
    lock = os.path.join(dst, ".vdr-suite-media-import.lock")
    try:
        info = os.lstat(lock)
        regular = stat.S_ISREG(info.st_mode)
        access = os.access(lock, os.R_OK | os.W_OK) if regular else False
        print(f"RECORDING_IMPORT_LOCK_{i}: mode={stat.S_IMODE(info.st_mode):04o} "
              f"uid={info.st_uid} gid={info.st_gid} regular={regular} rw_access={access}")
    except OSError as e:
        print(f"RECORDING_IMPORT_LOCK_{i}: ERRNO_{e.errno}")
    try:
        with os.scandir(dst) as entries:
            count = 0
            for n, entry in enumerate(entries):
                if n >= 10000:
                    print(f"ROOT_STAGING_{i}: SCAN_LIMIT")
                    break
                if entry.name.startswith(".vdr-suite-import-"):
                    count += 1
            else:
                print(f"ROOT_STAGING_{i}: {count}")
    except OSError as e:
        print(f"ROOT_STAGING_{i}: ERRNO_{e.errno}")
print("Access checks are advisory; LSM/capabilities and actual writes are not tested.")
print("Root staging count cannot prove absence of partial imports or duplicates.")
PYDIAG
  rc=$?
  [ "$rc" = 0 ] || printf 'MEDIA_PATH_CHECK: INCOMPLETE exit=%s\n' "$rc"
else
  echo 'MEDIA_PATH_CHECK: PYTHON3_UNAVAILABLE'
fi

printf '\n%s\n' '=== FFMPEG CAPABILITIES (DIAGNOSTIC SHELL, NOT AGENT) ==='
for tool in ffmpeg ffprobe; do
  if command -v "$tool" >/dev/null 2>&1; then
    version=$("$tool" -version 2>/dev/null | awk -v t="$tool" '$1==t && $2=="version" && $3 ~ /^[A-Za-z0-9.+:~_-]+$/ {print $3; exit}')
    printf '%s_VERSION: %s\n' "$tool" "${version:-UNKNOWN}"
  fi
done
if command -v ffmpeg >/dev/null 2>&1; then
  mux=$(ffmpeg -hide_banner -muxers 2>/dev/null)
  enc=$(ffmpeg -hide_banner -encoders 2>/dev/null)
  bsf=$(ffmpeg -hide_banner -bsfs 2>/dev/null)
  for capability in MPEGTS AAC LIBX264 H264_MP4TOANNEXB; do
    case "$capability" in
      MPEGTS) data=$mux; pattern='^[[:space:]]*E[[:space:]]+mpegts[[:space:]]' ;;
      AAC) data=$enc; pattern='^[[:space:]]*A[^ ]*[[:space:]]+aac[[:space:]]' ;;
      LIBX264) data=$enc; pattern='^[[:space:]]*V[^ ]*[[:space:]]+libx264[[:space:]]' ;;
      H264_MP4TOANNEXB) data=$bsf; pattern='^[[:space:]]*h264_mp4toannexb[[:space:]]*$' ;;
    esac
    if [ -z "$data" ]; then result=UNKNOWN
    elif printf '%s\n' "$data" | grep -Eq "$pattern"; then result=LISTED
    else result=NOT_LISTED
    fi
    printf 'FFMPEG_%s: %s\n' "$capability" "$result"
  done
fi
echo 'AAC and libx264 are only needed when the corresponding stream requires encoding.'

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

echo 'Binary marker absence is not proof of missing code (compiler optimization may split literals).'
echo 'Journal counts cover only visible bounded entries; no entries does not establish no failures.'
printf '%s\n' '=== END OF READ-ONLY DIAG ==='
