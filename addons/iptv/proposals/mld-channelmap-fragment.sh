#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# PROPOSAL for MLD's epgd-channelmap-update; not installed or called by VDR-Suite.
# The script stays the only channelmap writer. The optional owner adapter
# strips old managed rows before native processing and adds desired rows after it. Usage:
#   suite_channelmap_fragment FRAGMENT < generated-map > final-map
# Missing or unrecognised fragment: the map passes through unchanged.
# Empty fragment: the Suite rows of a complete block are withdrawn.
# Nothing but Suite-shaped rows inside a complete begin/end block is ever
# removed; an unterminated block and hand edits inside a block are kept. A row
# whose channel already has another non-vdr mapping is skipped, so manual and
# generated rows win.
suite_channelmap_fragment() {
    awk -v fragment="$1" '
        function targets(line, out,   value) {
            value = line
            sub(/\/\/.*/, "", value)
            if (value !~ /=/ || value ~ /^[ \t]*vdr:/) return 0
            sub(/^[^=]*=/, "", value)
            gsub(/[ \t\r]/, "", value)
            return split(value, out, ",")
        }
        function suite_row(line,   parts, native) {
            sub(/\r$/, "", line)
            split(line, parts, ":")
            native = "(I-[0-9]+-[0-9]+-[0-9]+|[SCT][A-Za-z0-9.]*-[0-9]+-[0-9]+-[0-9]+(-[0-9]+)?)"
            return length(parts[2]) == 10 && line ~ ("^xmltv:s[a-z2-7]+:[0-3] = " native "(," native ")*$")
        }
        function keep(line,   list, n, i) {
            print line
            n = targets(line, list)
            for (i = 1; i <= n; i++) used[list[i]] = 1
        }
        function unterminated(   i) {
            for (i = 1; i <= held; i++) keep(block[i])
            held = 0
        }
        BEGIN {
            status = (getline header < fragment)
            managed = status == 0 || (status > 0 && header ~ /^\/\/ vdr-suite set\/[0-9a-f]+$/)
        }
        {
            if (!managed) { print; next }
            marker = $0
            sub(/\r$/, "", marker)
            if (marker == "// vdr-suite begin") {
                unterminated()
                block[++held] = $0
            } else if (held && marker == "// vdr-suite end") {
                for (i = 2; i <= held; i++) if (!suite_row(block[i])) keep(block[i])
                held = 0
            } else if (held) {
                block[++held] = $0
            } else keep($0)
        }
        END {
            unterminated()
            if (!managed || status == 0) exit 0
            while ((getline row < fragment) > 0) {
                if (!suite_row(row)) continue
                n = targets(row, list)
                free = n > 0
                for (i = 1; i <= n; i++) if (list[i] in used) free = 0
                if (!free) continue
                if (!opened) { print "// vdr-suite begin"; opened = 1 }
                print row
                for (i = 1; i <= n; i++) used[list[i]] = 1
            }
            if (opened) print "// vdr-suite end"
        }'
}
case ${0##*/} in
    mld-channelmap-fragment.sh) suite_channelmap_fragment "$1" ;;
esac
