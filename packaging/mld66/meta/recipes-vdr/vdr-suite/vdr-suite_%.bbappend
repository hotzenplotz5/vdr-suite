# F2.6 MLD 6.6 package integration for the isolated Backend Agent account.
# Maintainer integration candidate: copy into the matching MLD meta-mld layer.
# This file is NOT active while stored in the VDR-Suite source repository.
# No second enrollment implementation or host-side changes.
#
# systemd reports ConditionPathExists=/usr/sbin/vdr-suite-backend-agent-autostart
# not met on the target even though vdr-suite-first-run.service is installed.
# The existing script is the canonical auto-first-run entrypoint.
#
# On MLD the VDR service itself runs as root. This does not require running
# the Backend Agent as root: the shared first-run and identity checks expect
# a dedicated vdr:vdr Agent service account. The package must provision it
# before attempting automatic first-run; never alter vdr.service.
#
# Yocto useradd.bbclass creates the service group/user during package
# installation. If the owning MLD recipe already provisions accounts,
# its useradd metadata must be merged rather than replaced.
inherit useradd
inherit python3native

# Actual roots are supplied by the owning distribution recipe; no default
# path is guessed here. ACLs are optional on hosts with native group access.
MLD_MEDIA_MANAGED_ROOTS ?= ""
MLD_MEDIA_WRITE_ROOTS ?= ""
MLD_MEDIA_ACL_ROOTS ?= ""
MLD_MEDIA_RECORDING_ROOT ?= ""
USERADD_PACKAGES = "${PN}"
GROUPADD_PARAM:${PN} = "--system vdr"
USERADD_PARAM:${PN} = "--system --gid vdr --home-dir /var/lib/vdr-suite/backend-agent --no-create-home --shell /bin/false vdr"

do_install:append() {
    # Install the same immutable public assets even if the distro recipe
    # does not use the complete upstream install-runtime target.
    oe_runmake -C "${S}" install-public-artwork DESTDIR="${D}" DATADIR="${datadir}/vdr-suite"
    if [ ! -f "${S}/tools/vdr_suite_backend_agent_autostart.py" ]; then
        echo "MLD_FIRST_RUN_HELPER=BLOCKED_SOURCE_MISSING (check S and SRCREV)" >&2
        exit 1
    fi
    if [ ! -f "${S}/packaging/systemd/vdr-suite-backend-agent.service" ]; then
        echo "MLD_AGENT_UNIT=BLOCKED_SOURCE_MISSING (check S and SRCREV)" >&2
        exit 1
    fi
    if [ "${sbindir}" != "/usr/sbin" ]; then
        echo "MLD_FIRST_RUN_HELPER=BLOCKED_SBINDIR_MISMATCH" >&2
        exit 1
    fi
    if [ -z "${systemd_system_unitdir}" ]; then
        echo "MLD_AGENT_UNIT=BLOCKED_UNITDIR_MISSING" >&2
        exit 1
    fi
    # The daemon's service account is deliberately unchanged (root on MLD).
    # Replace only the MLD-installed Agent unit with the reviewed upstream
    # unit whose User=vdr and Group=vdr match the First-Run identity contract.
    install -d "${D}${sbindir}"
    install -m 0755 "${S}/tools/vdr_suite_backend_agent_autostart.py" \
        "${D}${sbindir}/vdr-suite-backend-agent-autostart"
    install -d "${D}${systemd_system_unitdir}"
    install -m 0644 "${S}/packaging/systemd/vdr-suite-backend-agent.service" \
        "${D}${systemd_system_unitdir}/vdr-suite-backend-agent.service"
    # The MLD recipe can supply its own daemon unit. Vendor Wants links
    # preserve the shared boot and source-editor lifecycle in that case.
    wants="${D}${systemd_system_unitdir}/vdr-suite-daemon.service.wants"
    if [ -L "$wants" ]; then
        exit 1
    fi
    install -d "$wants"
    for unit in vdr-suite-first-run.path vdr-suite-first-run.service; do
        install -m 0644 "${S}/packaging/systemd/$unit" "${D}${systemd_system_unitdir}/$unit" || exit 1
        if [ -L "$wants/$unit" ]; then
            [ "$(readlink "$wants/$unit")" = "../$unit" ] || exit 1
        else
            ln -s "../$unit" "$wants/$unit" || exit 1
        fi
    done
    # MLD owns this native layout, not specific customer directories.
    # The helper derives its video container from the verified VDR root.
    install -d "${D}/usr/lib/vdr-suite"
    marker="${D}/usr/lib/vdr-suite/native-media-layout.conf"
    if [ -L "$marker" ]; then
        exit 1
    elif [ -e "$marker" ]; then
        [ "$(cat "$marker")" = "mld-tv-video" ] || exit 1
    else
        printf '%s\n' mld-tv-video > "$marker" || exit 1
        chmod 0644 "$marker" || exit 1
    fi
    # First-run enrollment needs this clean private directory before the
    # Agent's StateDirectory lifecycle has ever been entered. The helper
    # changes ownership from root to vdr only after checking its state.
    install -d -m 0700 "${D}${localstatedir}/lib/vdr-suite/backend-agent"
    # Same shared staging owner as stage-mld-first-run-config. Do not edit
    # channels/Control Plane a second time when the recipe already did so.
    media_managed_roots="${MLD_MEDIA_MANAGED_ROOTS}"
    media_write_roots="${MLD_MEDIA_WRITE_ROOTS}"
    media_acl_roots="${MLD_MEDIA_ACL_ROOTS}"
    media_recording_root="${MLD_MEDIA_RECORDING_ROOT}"
    if [ -n "$media_managed_roots$media_write_roots$media_acl_roots$media_recording_root" ]; then
        (
            set -f
            set -- --stage-root "${D}" --media-policy-only
            for media_root in $media_managed_roots; do
                set -- "$@" --media-managed-root "$media_root"
            done
            for media_root in $media_write_roots; do
                set -- "$@" --media-write-root "$media_root"
            done
            for media_root in $media_acl_roots; do
                set -- "$@" --media-acl-root "$media_root"
            done
            if [ -n "$media_recording_root" ]; then
                set -- "$@" --media-recording-root "$media_recording_root"
            fi
            python3 "${S}/tools/distribution_first_run_stage.py" "$@"
        ) || exit 1
    fi
}

# On a live package install, apply the selected native tmpfiles policy and
# reload the unit definitions before the existing package startup hooks.
# On image construction ($D is set), normal systemd boot applies tmpfiles.
# A live Agent is never stopped/restarted by this optional package hook.
pkg_postinst:${PN}:prepend() {
    if [ -z "$D" ]; then
        if [ -f /usr/lib/tmpfiles.d/vdr-suite-media-tools.conf ] &&
           command -v systemd-tmpfiles >/dev/null 2>&1; then
            systemd-tmpfiles --create vdr-suite-media-tools.conf || true
        fi
        # Automatic media rights have no static 20-media-tools.conf.
        if [ -d /run/systemd/system ] && command -v systemctl >/dev/null 2>&1; then
            systemctl daemon-reload || true
        fi
    fi
}

# An already running daemon will not automatically reevaluate its new
# Wants dependencies at upgrade. Queue the existing path and oneshot only
# for a live active daemon; do not start an administratively stopped daemon.
pkg_postinst:${PN}:append() {
    if [ -z "$D" ] && [ -d /run/systemd/system ] &&
       command -v systemctl >/dev/null 2>&1 &&
       systemctl is-active --quiet vdr-suite-daemon.service; then
        systemctl --no-block start vdr-suite-first-run.path vdr-suite-first-run.service || true
    fi
}

# Ensure the installed helper belongs to the main package, even when
# the existing MLD recipe uses explicit FILES ownership for its binaries.
FILES:${PN}:append = " ${datadir}/vdr-suite/channel-logos/vdr-suite-brand ${sbindir}/vdr-suite-backend-agent-autostart ${systemd_system_unitdir}/vdr-suite-backend-agent.service ${localstatedir}/lib/vdr-suite/backend-agent"

# The owning recipe supplies MLD_MEDIA_WRITE_ROOTS / MLD_MEDIA_ACL_ROOTS.
# The optional do_install step above reuses the shared package staging code.
# Optional native policy is packaged alongside the existing Agent, not a
# separate executable, service or first-run path.
FILES:${PN}:append = " /usr/lib/vdr-suite/native-media-layout.conf /usr/lib/vdr-suite/media-paths.conf ${systemd_system_unitdir}/vdr-suite-first-run.service ${systemd_system_unitdir}/vdr-suite-first-run.path ${systemd_system_unitdir}/vdr-suite-daemon.service.wants/vdr-suite-first-run.service ${systemd_system_unitdir}/vdr-suite-daemon.service.wants/vdr-suite-first-run.path ${systemd_system_unitdir}/vdr-suite-backend-agent.service.d/20-media-tools.conf /usr/lib/tmpfiles.d/vdr-suite-media-tools.conf"

# The helper imports stdlib modules (json, subprocess, tempfile, urllib...).
# Explicit Python runtime availability is required on minimal MLD images.
RDEPENDS:${PN}:append = " python3-core python3-modules"

# MPERM fileop helper and socket units (MLD 6.6)
do_install:append:mperm_fileop() {
    install -d ${D}${libexecdir}/vdr-suite ${D}${systemd_system_unitdir}
    if [ -f "${B}/build/addons/vdr-suite-media-fileop" ]; then
        install -m 0755 "${B}/build/addons/vdr-suite-media-fileop" ${D}${libexecdir}/vdr-suite/vdr-suite-media-fileop
    fi
    install -m 0644 "${S}/packaging/systemd/vdr-suite-media-fileop.socket" ${D}${systemd_system_unitdir}/
    install -m 0644 "${S}/packaging/systemd/vdr-suite-media-fileop@.service" ${D}${systemd_system_unitdir}/
}
