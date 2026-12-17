#!/bin/sh
# MLD.F1.4: Live-TV authority and provider diagnostics, read-only and safe to share.
# sh tools/mld66-live-readonly-diagnostics.sh [--caps]
# No service changes, no SQL writes, no HTTP/API requests, no raw logs or secrets.
set -eu

case "$#" in
    0) caps=0 ;;
    1)
        if [ "$1" = "--caps" ]; then caps=1
        else echo "Usage: sh $0 [--caps]" >&2; exit 2
        fi ;;
    *) echo "Usage: sh $0 [--caps]" >&2; exit 2 ;;
esac

echo "MLD_LIVE_DIAG=READ_ONLY"
echo "LIVE_DIAGNOSTIC_SCOPE=AUTHORITY_AND_PROVIDER"
printf 'ARCH='
uname -m
if [ -r /etc/os-release ]; then
    sed -n '/^ID=/p; /^VERSION_ID=/p' /etc/os-release
fi

for cmd in vdr systemctl ps sqlite3 timeout svdrpsend svdrpsend.sh ffmpeg; do
    if command -v "$cmd" >/dev/null 2>&1; then
        printf 'COMMAND_%s=PRESENT\n' "$cmd"
    else
        printf 'COMMAND_%s=ABSENT\n' "$cmd"
    fi
done

if command -v systemctl >/dev/null 2>&1; then
    for unit in vdr.service vdr-suite-daemon.service vdr-suite-backend-agent.service \
        vdr-suite-first-run.service vdr-suite-first-run.path; do
        printf 'UNIT=%s\n' "$unit"
        # Only these non-secret properties are emitted; never ExecStart/Environment.
        status=$(systemctl show "$unit" \
            -p LoadState -p ActiveState -p SubState -p UnitFileState \
            --no-pager 2>/dev/null) || status=""
        if [ -z "$status" ]; then
            echo "UNIT_STATUS=UNAVAILABLE"
        else
            printf '%s\n' "$status" | sed -n \
                '/^LoadState=/p; /^ActiveState=/p; /^SubState=/p; /^UnitFileState=/p'
        fi
    done
else
    echo "SERVICE_MANAGER=SYSTEMCTL_UNAVAILABLE"
fi

if command -v ps >/dev/null 2>&1; then
    names=$(ps -eo comm= 2>/dev/null) || names=""
    if [ -n "$names" ]; then
        # Process names only, never command-line arguments or environments.
        for match in vdr vdr-suite-daemon vdr-suite-backend-agent; do
            if printf '%s\n' "$names" | grep -Fx "$match" >/dev/null 2>&1; then
                printf 'PROCESS_%s=RUNNING\n' "$match"
            else
                printf 'PROCESS_%s=NOT_SEEN_OR_TRUNCATED\n' "$match"
            fi
        done
    else
        echo "PROCESS_NAMES=UNAVAILABLE"
    fi
fi

# Both protected file paths are part of the non-secret Agent configuration.
# Report presence/type only, never paths, identity fields or enrollment tokens.
agent_conf=/etc/vdr-suite/backend-agent.conf
if [ -r "$agent_conf" ]; then
    for key in IDENTITY_PATH ENROLLMENT_PATH; do
        configured=$(sed -n "s/^${key}=//p" "$agent_conf" | sed -n '1p')
        if [ -z "$configured" ]; then
            printf 'AGENT_%s=NOT_CONFIGURED\n' "$key"
        elif [ -L "$configured" ]; then
            printf 'AGENT_%s=SYMLINK_NOT_REGULAR\n' "$key"
        elif [ -f "$configured" ]; then
            printf 'AGENT_%s=REGULAR_FILE_PRESENT\n' "$key"
        elif [ -e "$configured" ]; then
            printf 'AGENT_%s=EXISTS_NOT_REGULAR_FILE\n' "$key"
        else
            printf 'AGENT_%s=MISSING\n' "$key"
        fi
    done
else
    echo "AGENT_CONFIG=NOT_READABLE"
fi

# A SQLite read-only query avoids the admin --status command: that command
# performs normal ensureSchema()/technical-identity initialization.
db=/var/lib/vdr-suite/vdr-suite.db
if [ ! -r "$db" ]; then
    echo "AGENT_DB=NOT_READABLE_OR_NOT_AT_DEFAULT_PATH"
elif ! command -v sqlite3 >/dev/null 2>&1; then
    echo "AGENT_DB=SQLITE3_UNAVAILABLE"
else
    # Output only backend IDs and derived boolean/health classifications:
    # never print agent IDs, enrollment material, credentials, or DB rows.
    query="PRAGMA query_only=ON;
SELECT 'BACKEND=' || backend_id ||
       ' AGENT=' ||
       CASE
         WHEN revoked_at != 0 THEN 'REVOKED'
         WHEN incompatible != 0 THEN 'INCOMPATIBLE'
         WHEN backend_generation = 0 OR agent_instance_id = '' THEN 'NOT_READY'
         WHEN lease_expires_at <= CAST(strftime('%s','now') AS INTEGER)
              THEN 'LEASE_EXPIRED'
         ELSE 'LEASE_CURRENT'
       END ||
       ' CHANNEL_CURSOR=' ||
       CASE WHEN EXISTS (
          SELECT 1 FROM backend_agent_observation_cursors c
          WHERE c.backend_id = a.backend_id
            AND c.observation_domain = 'channels'
            AND c.agent_instance_id = a.agent_instance_id
            AND c.backend_generation = a.backend_generation
            AND c.snapshot_generation > 0
            AND c.producer_sequence > 0
            AND c.resource_revision <> ''
       ) THEN 'PRESENT' ELSE 'MISSING_OR_STALE' END
FROM backend_agents a
WHERE revoked_at = 0
ORDER BY backend_id;"
    agent_status=$(sqlite3 -readonly -batch -noheader "$db" "$query" 2>/dev/null) ||
        agent_status="UNAVAILABLE_SCHEMA_OR_ACCESS"
    if [ -z "$agent_status" ]; then
        echo "AGENT_DB=NO_ACTIVE_AGENT_ROWS"
    else
        printf '%s\n' "$agent_status"
    fi
fi

# Check the standard package/runtime paths without creating anything.
# A non-default process environment is not established by this check.
for directory in /run/vdr/vdr-suite-control /run/vdr/vdr-suite-live; do
    if [ -d "$directory" ] && [ ! -L "$directory" ]; then
        state=PRESENT
    else
        state=MISSING_OR_NOT_DIRECTORY
    fi
    printf 'DEFAULT_RUNTIME_DIR_%s=%s\n' "${directory##*/}" "$state"
done
if [ -S /run/vdr/vdr-suite-control/control.sock ]; then
    echo "DEFAULT_CONTROL_SOCKET=PRESENT"
else
    echo "DEFAULT_CONTROL_SOCKET=MISSING_OR_NOT_SOCKET"
fi
if [ -f /usr/lib/tmpfiles.d/vdr-suite-live.conf ] ||
   [ -f /etc/tmpfiles.d/vdr-suite-live.conf ]; then
    echo "LIVE_TMPFILES_CONFIG=PRESENT"
else
    echo "LIVE_TMPFILES_CONFIG=NOT_FOUND_AT_STANDARD_PATHS"
fi
if command -v journalctl >/dev/null 2>&1 && command -v awk >/dev/null 2>&1; then
    journalctl -b -u vdr.service --no-pager -o cat 2>/dev/null |
        awk '/suitebridge: control-plane event=start result=accepted/ {a++}
             /suitebridge: control-plane event=start result=rejected/ {r++}
             END {printf "CONTROL_START_ACCEPTED=%d\nCONTROL_START_REJECTED=%d\n",a,r}'
fi

# This is optional because it talks to the live VDR SVDRP interface.
# Only the existing read-only SuiteBridge CAPS and NLCAP commands are used with a hard
# timeout. No stream, timer, recording or provider is opened.
if [ "$caps" -eq 1 ]; then
    # Native command first (Ubuntu/yaVDR); MLD may ship the .sh variant.
    svdrp_command=""
    if command -v svdrpsend >/dev/null 2>&1; then
        svdrp_command=svdrpsend
    elif command -v svdrpsend.sh >/dev/null 2>&1; then
        svdrp_command=svdrpsend.sh
    fi
    if [ -n "$svdrp_command" ] && command -v timeout >/dev/null 2>&1; then
        echo "SUITEBRIDGE_CAPS=BEGIN"
        if caps_reply=$(timeout 5 "$svdrp_command" plug suitebridge CAPS 1 2>/dev/null); then
            printf '%s\n' "$caps_reply" | sed -n '1,12p'
            echo "SUITEBRIDGE_CAPS=RESPONSE_ABOVE"
        else
            echo "SUITEBRIDGE_CAPS=FAILED_OR_TIMED_OUT"
        fi
        echo "SUITEBRIDGE_CAPS=END"
        # NLCAP tests the actual Live capability contract on the SVDRP
        # compatibility path, not the general CAPS advertisement.
        if live_reply=$(timeout 5 "$svdrp_command" plug suitebridge NLCAP 1 2>/dev/null); then
            case "$live_reply" in
                *'"capability":"vdr.live.stream"'*'"available":true'*)
                    echo "SUITEBRIDGE_NLCAP=AVAILABLE" ;;
                *'"capability":"vdr.live.stream"'*'"available":false'*)
                    echo "SUITEBRIDGE_NLCAP=UNAVAILABLE" ;;
                *) echo "SUITEBRIDGE_NLCAP=UNEXPECTED_REPLY" ;;
            esac
        else
            echo "SUITEBRIDGE_NLCAP=FAILED_OR_TIMED_OUT"
        fi
    else
        echo "SUITEBRIDGE_CAPS=SKIPPED_MISSING_TIMEOUT_OR_SVDRP_TOOL"
        echo "SUITEBRIDGE_NLCAP=SKIPPED_MISSING_TIMEOUT_OR_SVDRP_TOOL"
    fi
else
    echo "SUITEBRIDGE_CAPS=NOT_REQUESTED"
    echo "SUITEBRIDGE_NLCAP=NOT_REQUESTED"
fi

echo "MLD_LIVE_DIAG=END"
