PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
SBINDIR ?= $(PREFIX)/sbin
SYSCONFDIR ?= /etc
DATADIR ?= $(PREFIX)/share/vdr-suite
DOCDIR ?= $(PREFIX)/share/doc/vdr-suite
MANDIR ?= $(PREFIX)/share/man
LOCALSTATEDIR ?= /var
CACHEDIR ?= $(LOCALSTATEDIR)/cache/vdr-suite
STATEDIR ?= $(LOCALSTATEDIR)/lib/vdr-suite
SYSTEMDUNITDIR ?= /lib/systemd/system
INSTALL ?= install
RUNTIME_STAGE ?= /tmp/vdr-suite-runtime-stage
LIVE_ROOT ?= /

.PHONY: install build-installable build-runtime-binaries build-cli-binaries install-runtime install-cli install-docs install-manpages install-systemd stage-install-runtime deploy-install-runtime check-install-runtime-deployment test-install-runtime-deployment test-install-staging test-systemd-unit-contract install-runtime-managed

install: install-runtime install-cli install-docs install-manpages install-systemd

# Distribution-specific package adapters use the same staged config tool.
# All variants operate only on a separate DESTDIR, never on live /etc.
# Actual first-boot invocation is a separate lifecycle integration.
DISTRIBUTION_FIRST_RUN_CONTROL_PLANE_URL ?=
DISTRIBUTION_FIRST_RUN_CHANNELS_CONF_PATH ?= /var/lib/vdr/channels.conf
DISTRIBUTION_FIRST_RUN_CA_CERTIFICATE_PATH ?=
DISTRIBUTION_MEDIA_WRITE_ROOTS ?=
DISTRIBUTION_MEDIA_ACL_ROOTS ?=
DISTRIBUTION_MEDIA_MANAGED_ROOTS ?=
DISTRIBUTION_MEDIA_RECORDING_ROOT ?=

.PHONY: stage-distribution-first-run-config
stage-distribution-first-run-config:
	python3 tools/distribution_first_run_stage.py \
		--stage-root "$(DESTDIR)" \
		--control-plane-url "$(DISTRIBUTION_FIRST_RUN_CONTROL_PLANE_URL)" \
		--channels-source "$(DISTRIBUTION_FIRST_RUN_CHANNELS_CONF_PATH)" \
		--ca-certificate-path "$(DISTRIBUTION_FIRST_RUN_CA_CERTIFICATE_PATH)" \
		$(foreach path,$(DISTRIBUTION_MEDIA_WRITE_ROOTS),--media-write-root "$(path)") \
		$(foreach path,$(DISTRIBUTION_MEDIA_ACL_ROOTS),--media-acl-root "$(path)") \
		$(foreach path,$(DISTRIBUTION_MEDIA_MANAGED_ROOTS),--media-managed-root "$(path)") \
		$(if $(DISTRIBUTION_MEDIA_RECORDING_ROOT),--media-recording-root "$(DISTRIBUTION_MEDIA_RECORDING_ROOT)")

# Backwards-compatible MLD adapter: the implementation is shared.
MLD_FIRST_RUN_CONTROL_PLANE_URL ?=
MLD_FIRST_RUN_CHANNELS_CONF_PATH ?= /etc/vdr/channels.conf
MLD_FIRST_RUN_CA_CERTIFICATE_PATH ?=
MLD_MEDIA_WRITE_ROOTS ?=
MLD_MEDIA_ACL_ROOTS ?=
MLD_MEDIA_MANAGED_ROOTS ?=
MLD_MEDIA_RECORDING_ROOT ?=

.PHONY: stage-mld-first-run-config
stage-mld-first-run-config:
	python3 tools/mld66_stage_first_run.py \
		--stage-root "$(DESTDIR)" \
		--control-plane-url "$(MLD_FIRST_RUN_CONTROL_PLANE_URL)" \
		--channels-source "$(MLD_FIRST_RUN_CHANNELS_CONF_PATH)" \
		--ca-certificate-path "$(MLD_FIRST_RUN_CA_CERTIFICATE_PATH)" \
		$(foreach path,$(MLD_MEDIA_WRITE_ROOTS),--media-write-root "$(path)") \
		$(foreach path,$(MLD_MEDIA_ACL_ROOTS),--media-acl-root "$(path)") \
		$(foreach path,$(MLD_MEDIA_MANAGED_ROOTS),--media-managed-root "$(path)") \
		$(if $(MLD_MEDIA_RECORDING_ROOT),--media-recording-root "$(MLD_MEDIA_RECORDING_ROOT)")



build-runtime-binaries: daemon backend-agent backend-agent-enrollment backend-agent-admin backend-agent-command-admin first-admin-bootstrap-issuer human-account-recovery

build-cli-binaries: dashboard-cli

build-installable: build-runtime-binaries build-cli-binaries

stage-install-runtime: build-runtime-binaries
	rm -rf "$(RUNTIME_STAGE)"
	$(MAKE) install-runtime BUILD_DIR="$(BUILD_DIR)" CXX=/bin/false DESTDIR="$(RUNTIME_STAGE)" PREFIX=/usr
	python3 tools/install_runtime_stage.py seal --stage-root "$(RUNTIME_STAGE)"

deploy-install-runtime:
	python3 tools/install_runtime_stage.py deploy --stage-root "$(RUNTIME_STAGE)" --live-root "$(LIVE_ROOT)"

check-install-runtime-deployment:
	python3 tools/install_runtime_stage.py check --stage-root "$(RUNTIME_STAGE)" --live-root "$(LIVE_ROOT)"

# One-shot canonical runtime installation. The scratch stage is private to
# this invocation; the real BUILD_DIR (and its incremental object cache)
# remains untouched. Preserve the stage on failure for diagnosis/rollback.
install-runtime-managed:
	@stage=$$(mktemp -d "$${TMPDIR:-/tmp}/vdr-suite-runtime-stage.XXXXXXXX") || exit 1; \
	  echo "RUNTIME_TEMP_STAGE=$$stage"; \
	  if $(MAKE) stage-install-runtime RUNTIME_STAGE="$$stage" BUILD_DIR="$(BUILD_DIR)" && \
	     $(MAKE) deploy-install-runtime RUNTIME_STAGE="$$stage" LIVE_ROOT="$(LIVE_ROOT)" && \
	     $(MAKE) check-install-runtime-deployment RUNTIME_STAGE="$$stage" LIVE_ROOT="$(LIVE_ROOT)"; then \
	    rm -rf -- "$$stage" && echo "RUNTIME_TEMP_STAGE_CLEANED=YES"; \
	  else \
	    echo "RUNTIME_TEMP_STAGE_RETAINED=$$stage" >&2; \
	    exit 1; \
	  fi

test-install-runtime-deployment: test-install-public-artwork
	python3 tools/test_install_runtime_stage.py
	python3 tools/test_install_runtime_managed.py

test-systemd-unit-contract:
	python3 tools/check_systemd_unit_contract.py

# Public, immutable SVGs in the existing package data tree. This explicit
# target also repairs the three Suite-owned public directory modes.
.PHONY: install-public-artwork test-install-public-artwork
install-public-artwork:
	$(INSTALL) -d -m 0755 "$(DESTDIR)$(DATADIR)" "$(DESTDIR)$(DATADIR)/channel-logos" "$(DESTDIR)$(DATADIR)/channel-logos/vdr-suite-brand"
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-*.svg web/frontend/assets/music-genre-*.svg "$(DESTDIR)$(DATADIR)/channel-logos/vdr-suite-brand/"

test-install-public-artwork:
	python3 tools/test_install_public_artwork.py

install-runtime: install-public-artwork
	@test -n "$(strip $(BUILD_DIR))" || { echo 'BUILD_DIR is empty; use the directory used for the build.' >&2; exit 1; }
	test -x $(BUILD_DIR)/vdr-suite-daemon
	test -x $(BUILD_DIR)/vdr-suite-backend-agent
	test -x $(BUILD_DIR)/vdr-suite-backend-agent-enroll
	test -x $(BUILD_DIR)/vdr-suite-backend-agent-admin
	test -x $(BUILD_DIR)/vdr-suite-backend-agent-command-admin
	test -x $(BUILD_DIR)/vdr-suite-first-admin-bootstrap
	test -x $(BUILD_DIR)/vdr-suite-human-account-recover
	$(INSTALL) -d $(DESTDIR)$(SBINDIR)
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-daemon $(DESTDIR)$(SBINDIR)/vdr-suite-daemon
	if test -x "$(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode"; then \
		$(INSTALL) -m 0755 "$(BUILD_DIR)/vdr-suite-bitmap-subtitle-decode" "$(DESTDIR)$(SBINDIR)/vdr-suite-bitmap-subtitle-decode"; \
	else printf '%s\n' 'Bitmap subtitle helper not staged (not built in BUILD_DIR). Full packages must build bitmap-subtitle-worker first.'; fi
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-backend-agent $(DESTDIR)$(SBINDIR)/vdr-suite-backend-agent
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-backend-agent-enroll $(DESTDIR)$(SBINDIR)/vdr-suite-backend-agent-enroll
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-backend-agent-admin $(DESTDIR)$(SBINDIR)/vdr-suite-backend-agent-admin
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-backend-agent-command-admin $(DESTDIR)$(SBINDIR)/vdr-suite-backend-agent-command-admin
	$(INSTALL) -m 0755 tools/vdr_suite_backend_agent_autostart.py $(DESTDIR)$(SBINDIR)/vdr-suite-backend-agent-autostart
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-first-admin-bootstrap $(DESTDIR)$(SBINDIR)/vdr-suite-first-admin-bootstrap
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-human-account-recover $(DESTDIR)$(SBINDIR)/vdr-suite-human-account-recover
	$(INSTALL) -d $(DESTDIR)$(SYSCONFDIR)/vdr-suite
	test -e $(DESTDIR)$(SYSCONFDIR)/vdr-suite/backend-agent.conf || \
		$(INSTALL) -m 0644 packaging/systemd/backend-agent.conf $(DESTDIR)$(SYSCONFDIR)/vdr-suite/backend-agent.conf
	$(INSTALL) -d $(DESTDIR)$(CACHEDIR)/channel-logos
	$(INSTALL) -d $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand
	$(INSTALL) -d $(DESTDIR)$(STATEDIR)
	$(INSTALL) -d -m 0700 $(DESTDIR)$(STATEDIR)/backend-agent
	$(INSTALL) -d -m 0700 $(DESTDIR)$(STATEDIR)/secrets
	$(INSTALL) -d -m 0700 $(DESTDIR)$(STATEDIR)/secrets/series-artwork
	# Public metadata is not private state. Materialize its standard
	# traversable mode under DESTDIR, independent of the build user's umask.
	# No service account or host init system is assumed by staging, and
	# existing system ancestors and private directories retain their modes.
	$(INSTALL) -d -m 0755 $(DESTDIR)$(DATADIR)
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend/modules
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend/platform
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend/locales
	rm -f \
		$(DESTDIR)$(DATADIR)/web/frontend/recording-browser.js \
		$(DESTDIR)$(DATADIR)/web/frontend/recording-artwork.js \
		$(DESTDIR)$(DATADIR)/web/frontend/recording-trash-ux.js \
		$(DESTDIR)$(DATADIR)/web/frontend/modules/recordings.js
	$(INSTALL) -m 0644 web/frontend/index.html $(DESTDIR)$(DATADIR)/web/frontend/index.html
	$(INSTALL) -m 0644 web/frontend/manifest.webmanifest $(DESTDIR)$(DATADIR)/web/frontend/manifest.webmanifest
	$(INSTALL) -m 0644 web/frontend/pwa-icon-192.png $(DESTDIR)$(DATADIR)/web/frontend/pwa-icon-192.png
	$(INSTALL) -m 0644 web/frontend/pwa-icon-512.png $(DESTDIR)$(DATADIR)/web/frontend/pwa-icon-512.png
	$(INSTALL) -m 0644 web/frontend/pwa-register.js $(DESTDIR)$(DATADIR)/web/frontend/pwa-register.js
	$(INSTALL) -m 0644 web/frontend/app.js $(DESTDIR)$(DATADIR)/web/frontend/app.js
	$(INSTALL) -d $(DESTDIR)$(DATADIR)/web/frontend/api
	$(INSTALL) -m 0644 web/frontend/api/client-api.js $(DESTDIR)$(DATADIR)/web/frontend/api/client-api.js
	# The Playback owner is composed by install-live-remote-frontend and the
	# phase65d append targets (install-runtime prerequisites). Never overwrite
	# that composed artifact with the bare source module here.
	$(INSTALL) -m 0644 web/frontend/api/public-v1-client.js $(DESTDIR)$(DATADIR)/web/frontend/api/public-v1-client.js
	$(INSTALL) -m 0644 web/frontend/api/account-admin-client-api.js $(DESTDIR)$(DATADIR)/web/frontend/api/account-admin-client-api.js
	$(INSTALL) -m 0644 web/frontend/api/device-admin-client-api.js $(DESTDIR)$(DATADIR)/web/frontend/api/device-admin-client-api.js
	$(INSTALL) -m 0644 web/frontend/api/genre-client-api.js $(DESTDIR)$(DATADIR)/web/frontend/api/genre-client-api.js
	$(INSTALL) -m 0644 web/frontend/platform/bootstrap.js $(DESTDIR)$(DATADIR)/web/frontend/platform/bootstrap.js
	$(INSTALL) -m 0644 web/frontend/platform/home-persistence.js $(DESTDIR)$(DATADIR)/web/frontend/platform/home-persistence.js
	$(INSTALL) -m 0644 web/frontend/platform/home-cache-runtime.js $(DESTDIR)$(DATADIR)/web/frontend/platform/home-cache-runtime.js
	$(INSTALL) -m 0644 web/frontend/platform/public-url.js $(DESTDIR)$(DATADIR)/web/frontend/platform/public-url.js
	$(INSTALL) -m 0644 web/frontend/platform/i18n.js $(DESTDIR)$(DATADIR)/web/frontend/platform/i18n.js
	$(INSTALL) -m 0644 web/frontend/platform/helpers.js $(DESTDIR)$(DATADIR)/web/frontend/platform/helpers.js
	$(INSTALL) -m 0644 web/frontend/platform/deferred-runtime-loader.js $(DESTDIR)$(DATADIR)/web/frontend/platform/deferred-runtime-loader.js
	$(INSTALL) -m 0644 web/frontend/settings-series-artwork.js $(DESTDIR)$(DATADIR)/web/frontend/settings-series-artwork.js
	$(INSTALL) -m 0644 web/frontend/settings-media-tools-encoding.js $(DESTDIR)$(DATADIR)/web/frontend/settings-media-tools-encoding.js
	$(INSTALL) -m 0644 web/frontend/settings-account-admin.js $(DESTDIR)$(DATADIR)/web/frontend/settings-account-admin.js
	$(INSTALL) -m 0644 web/frontend/settings-device-admin.js $(DESTDIR)$(DATADIR)/web/frontend/settings-device-admin.js
	$(INSTALL) -m 0644 web/frontend/settings-addons.js $(DESTDIR)$(DATADIR)/web/frontend/settings-addons.js
	$(INSTALL) -m 0644 web/frontend/locales/de.js $(DESTDIR)$(DATADIR)/web/frontend/locales/de.js
	$(INSTALL) -m 0644 web/frontend/locales/en.js $(DESTDIR)$(DATADIR)/web/frontend/locales/en.js
	$(INSTALL) -m 0644 web/frontend/channel-logos.js $(DESTDIR)$(DATADIR)/web/frontend/channel-logos.js
	$(INSTALL) -m 0644 web/frontend/home-recording-discovery.js $(DESTDIR)$(DATADIR)/web/frontend/home-recording-discovery.js
	$(INSTALL) -m 0644 web/frontend/home-now-next.js $(DESTDIR)$(DATADIR)/web/frontend/home-now-next.js
	$(INSTALL) -m 0644 web/frontend/home-live-hero.js $(DESTDIR)$(DATADIR)/web/frontend/home-live-hero.js
	$(INSTALL) -m 0644 web/frontend/home-live-preview.js $(DESTDIR)$(DATADIR)/web/frontend/home-live-preview.js
	$(INSTALL) -m 0644 web/frontend/channel-day-program.js $(DESTDIR)$(DATADIR)/web/frontend/channel-day-program.js
	$(INSTALL) -m 0644 web/frontend/teletext-view.js $(DESTDIR)$(DATADIR)/web/frontend/teletext-view.js
	$(INSTALL) -m 0644 web/frontend/hbbtv-qoi.js $(DESTDIR)$(DATADIR)/web/frontend/hbbtv-qoi.js
	$(INSTALL) -m 0644 web/frontend/hbbtv-qoi-worker.js $(DESTDIR)$(DATADIR)/web/frontend/hbbtv-qoi-worker.js
	$(INSTALL) -m 0644 web/frontend/live-tv-view.js $(DESTDIR)$(DATADIR)/web/frontend/live-tv-view.js
	$(INSTALL) -m 0644 web/frontend/channel-day-program-compat.js $(DESTDIR)$(DATADIR)/web/frontend/channel-day-program-compat.js
	cat \
		web/frontend/epg-metadata-detail.js \
		web/frontend/epg-searchtimer-actions.js \
		web/frontend/epg-metadata-detail-hook.js \
		web/frontend/epg-detail-desktop-focus.js \
		> $(DESTDIR)$(DATADIR)/web/frontend/.epg-searchtimer-actions.js.tmp
	chmod 0644 $(DESTDIR)$(DATADIR)/web/frontend/.epg-searchtimer-actions.js.tmp
	mv -f \
		$(DESTDIR)$(DATADIR)/web/frontend/.epg-searchtimer-actions.js.tmp \
		$(DESTDIR)$(DATADIR)/web/frontend/epg-searchtimer-actions.js
	$(INSTALL) -m 0644 web/frontend/epg-detail-owner.js $(DESTDIR)$(DATADIR)/web/frontend/epg-detail-owner.js
	$(INSTALL) -m 0644 web/frontend/modules/channels.js $(DESTDIR)$(DATADIR)/web/frontend/modules/channels.js
	$(INSTALL) -m 0644 web/frontend/modules/channels.js $(DESTDIR)$(DATADIR)/web/frontend/channel-browser.js
	$(INSTALL) -m 0644 web/frontend/modules/timers.js $(DESTDIR)$(DATADIR)/web/frontend/modules/timers.js
	$(INSTALL) -m 0644 web/frontend/modules/searchtimers.js $(DESTDIR)$(DATADIR)/web/frontend/modules/searchtimers.js
	$(INSTALL) -m 0644 web/frontend/modules/media-import.js $(DESTDIR)$(DATADIR)/web/frontend/modules/media-import.js
	$(INSTALL) -m 0644 web/frontend/modules/genres.js $(DESTDIR)$(DATADIR)/web/frontend/modules/genres.js
	$(INSTALL) -m 0644 web/frontend/modules/global-search.js $(DESTDIR)$(DATADIR)/web/frontend/modules/global-search.js
	$(INSTALL) -m 0644 web/frontend/epg-cache.js $(DESTDIR)$(DATADIR)/web/frontend/epg-cache.js
	$(INSTALL) -m 0644 web/frontend/style.css $(DESTDIR)$(DATADIR)/web/frontend/style.css
	$(INSTALL) -m 0644 web/frontend/logo-vdr-suite.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/logo-vdr-suite.svg
	$(INSTALL) -m 0644 web/frontend/logo-vdr-suite-dark.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/logo-vdr-suite-dark.svg
	$(INSTALL) -m 0644 web/frontend/icon-vdr-suite.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/icon-vdr-suite.svg
	$(INSTALL) -m 0644 web/frontend/favicon.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/favicon.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-sprite.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-sprite.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-thriller.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-thriller.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-musik.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-musik.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-drama.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-drama.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-mystery.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-mystery.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-scifi.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-scifi.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-serien.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-serien.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-western.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-western.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-doku.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-doku.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-action.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-action.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-musical.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-musical.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-adventure.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-adventure.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-animation.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-animation.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-comedy.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-comedy.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-crime.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-crime.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-family.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-family.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-fantasy.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-fantasy.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-history.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-history.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-horror.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-horror.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-news.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-news.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-romance.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-romance.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-sports.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-sports.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-talk-show.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-talk-show.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-reality.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-reality.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-war.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-war.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-disaster.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-disaster.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-children.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-children.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-movie.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-movie.svg
	$(INSTALL) -m 0644 web/frontend/assets/recording-genre-unclassified.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/recording-genre-unclassified.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-ska.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-ska.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-dancehall.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-dancehall.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-reggae.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-reggae.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-dub.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-dub.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-rock.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-rock.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-alternative.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-alternative.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-punk.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-punk.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-pop.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-pop.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-jazz.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-jazz.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-blues.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-blues.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-classical.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-classical.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-country.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-country.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-hip-hop.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-hip-hop.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-electronic.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-electronic.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-dance.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-dance.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-soul.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-soul.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-funk.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-funk.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-metal.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-metal.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-folk.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-folk.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-arbeiterlieder.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-arbeiterlieder.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-disco.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-disco.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-ambient.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-ambient.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-rnb.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-rnb.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-soundtrack.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-soundtrack.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-audiobook.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-audiobook.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-podcast.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-podcast.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-indie.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-indie.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-singer.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-singer.svg
	$(INSTALL) -m 0644 web/frontend/assets/music-genre-generic.svg $(DESTDIR)$(CACHEDIR)/channel-logos/vdr-suite-brand/music-genre-generic.svg
	# Version the actual staged public assets after all composition hooks.
	node tools/build_pwa_shell.js "$(DESTDIR)$(DATADIR)/web/frontend"

install-cli:
	@test -n "$(strip $(BUILD_DIR))" || { echo 'BUILD_DIR is empty; use the directory used for the build.' >&2; exit 1; }
	test -x $(BUILD_DIR)/vdr-suite-dashboard
	$(INSTALL) -d $(DESTDIR)$(BINDIR)
	$(INSTALL) -m 0755 $(BUILD_DIR)/vdr-suite-dashboard $(DESTDIR)$(BINDIR)/vdr-suite-dashboard
	$(INSTALL) -m 0755 tools/vdr_suite_logo_sync.py $(DESTDIR)$(BINDIR)/vdr-suite-logo-sync

install-docs:
	$(INSTALL) -d $(DESTDIR)$(DOCDIR)
	$(INSTALL) -m 0644 README.md $(DESTDIR)$(DOCDIR)/README.md
	$(INSTALL) -d $(DESTDIR)$(DATADIR)

install-manpages:
	$(INSTALL) -d $(DESTDIR)$(MANDIR)/man8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-daemon.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-daemon.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-backend-agent.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-backend-agent.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-backend-agent-enroll.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-backend-agent-enroll.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-backend-agent-admin.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-backend-agent-admin.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-backend-agent-command-admin.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-backend-agent-command-admin.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-backend-agent-autostart.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-backend-agent-autostart.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-first-admin-bootstrap.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-first-admin-bootstrap.8
	$(INSTALL) -m 0644 docs/man/man8/vdr-suite-human-account-recover.8 $(DESTDIR)$(MANDIR)/man8/vdr-suite-human-account-recover.8
	$(INSTALL) -d $(DESTDIR)$(MANDIR)/man5
	$(INSTALL) -m 0644 docs/man/man5/vdr-suite.conf.5 $(DESTDIR)$(MANDIR)/man5/vdr-suite.conf.5
	$(INSTALL) -d $(DESTDIR)$(MANDIR)/man1
	$(INSTALL) -m 0644 docs/man/man1/vdr-suite-dashboard.1 $(DESTDIR)$(MANDIR)/man1/vdr-suite-dashboard.1
	$(INSTALL) -m 0644 docs/man/man1/vdr-suite-logo-sync.1 $(DESTDIR)$(MANDIR)/man1/vdr-suite-logo-sync.1
	$(INSTALL) -m 0644 docs/man/man1/vdr-suite-media-calibrate.1 $(DESTDIR)$(MANDIR)/man1/vdr-suite-media-calibrate.1

install-systemd:
	$(INSTALL) -d $(DESTDIR)$(SYSTEMDUNITDIR)
	$(INSTALL) -m 0644 packaging/systemd/vdr-suite-daemon.service $(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-daemon.service
	$(INSTALL) -m 0644 packaging/systemd/vdr-suite-backend-agent.service $(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-backend-agent.service
	$(INSTALL) -m 0644 packaging/systemd/vdr-suite-first-run.service $(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-first-run.service
	$(INSTALL) -m 0644 packaging/systemd/vdr-suite-first-run.path $(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-first-run.path
	$(INSTALL) -d $(DESTDIR)$(SYSCONFDIR)/default
	test -e $(DESTDIR)$(SYSCONFDIR)/default/vdr-suite-daemon || \
		$(INSTALL) -m 0644 packaging/systemd/vdr-suite-daemon.default $(DESTDIR)$(SYSCONFDIR)/default/vdr-suite-daemon

test-install-staging:
	rm -rf /tmp/vdr-suite-pkgroot /tmp/vdr-suite-install-build
	$(MAKE) build-installable BUILD_DIR=/tmp/vdr-suite-install-build
	$(MAKE) install BUILD_DIR=/tmp/vdr-suite-install-build CXX=/bin/false DESTDIR=/tmp/vdr-suite-pkgroot PREFIX=/usr
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-daemon
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-backend-agent
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-backend-agent-enroll
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-backend-agent-admin
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-backend-agent-command-admin
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-backend-agent-autostart
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-first-admin-bootstrap
	test -x /tmp/vdr-suite-pkgroot/usr/sbin/vdr-suite-human-account-recover
	test -x /tmp/vdr-suite-pkgroot/usr/bin/vdr-suite-dashboard
	test -x /tmp/vdr-suite-pkgroot/usr/bin/vdr-suite-logo-sync
	test -d /tmp/vdr-suite-pkgroot/etc/vdr-suite
	test -f /tmp/vdr-suite-pkgroot/etc/vdr-suite/backend-agent.conf
	grep -F 'CONTROL_PLANE_URL=https://' /tmp/vdr-suite-pkgroot/etc/vdr-suite/backend-agent.conf >/dev/null
	! grep -E -i '(token|password|credential_secret|authorization|cookie|csrf)=' /tmp/vdr-suite-pkgroot/etc/vdr-suite/backend-agent.conf >/dev/null
	test -f /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon
	! grep -F 'VDR_SUITE_SECURITY_MODE=' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	! grep -F 'VDR_SUITE_BASIC_AUTH=' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	! grep -F 'VDR_SUITE_LEGACY_BASIC_' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	grep -F 'VDR_SUITE_SUITE_BRIDGE_ENABLED=true' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	test -d /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos
	test -d /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand
	test -d /tmp/vdr-suite-pkgroot/var/lib/vdr-suite
	test -d /tmp/vdr-suite-pkgroot/var/lib/vdr-suite/backend-agent
	test "$$(stat -c '%a' /tmp/vdr-suite-pkgroot/var/lib/vdr-suite/backend-agent)" = 700
	test -d /tmp/vdr-suite-pkgroot/var/lib/vdr-suite/secrets/series-artwork
	test "$$(stat -c '%a' /tmp/vdr-suite-pkgroot/var/lib/vdr-suite/secrets/series-artwork)" = 700
	test -f /tmp/vdr-suite-pkgroot/usr/share/doc/vdr-suite/README.md
	test -d /tmp/vdr-suite-pkgroot/usr/share/vdr-suite
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/index.html
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/app.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/device-admin-client-api.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/settings-device-admin.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/public-v1-client.js
	cmp -s clients/reference-js/public-v1-client.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/public-v1-client.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/public-v1-client.js
	grep -F 'data-module="media-import" hidden disabled' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/index.html >/dev/null
	grep -F 'src="../frontend/api/public-v1-client.js"' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/index.html >/dev/null
	grep -F 'src="../frontend/modules/media-import.js"' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/index.html >/dev/null
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/api/genre-client-api.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/channel-logos.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/home-now-next.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/home-live-hero.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/home-live-preview.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/settings-series-artwork.js
	! grep -F '/frontend/channel-day-program.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/live-tv-view.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/channel-day-program-compat.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	grep -F '/frontend/epg-searchtimer-actions.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	grep -F '/frontend/epg-detail-owner.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	grep -F '/frontend/modules/genres.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	grep -F '/frontend/settings-series-artwork.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/epg-metadata-detail.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/epg-metadata-detail-hook.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/epg-detail-desktop-focus.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	! grep -F '/frontend/recording-trash-ux.js' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js >/dev/null
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/channel-day-program.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/teletext-view.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/hbbtv-qoi.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/hbbtv-qoi-worker.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/live-tv-view.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/channel-day-program-compat.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-detail-owner.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/genres.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/global-search.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/home-live-hero.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/home-live-preview.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/teletext-view.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/hbbtv-qoi.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/hbbtv-qoi-worker.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/live-tv-view.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-detail-owner.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/genres.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/global-search.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/settings-series-artwork.js
	grep -F 'global.VdrSuiteEpgMetadataDetail = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js >/dev/null
	grep -F 'global.VdrSuiteEpgSearchTimerActions = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js >/dev/null
	grep -F 'global.VdrSuiteEpgMetadataDetailHook = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js >/dev/null
	grep -F 'global.VdrSuiteEpgDetailDesktopFocus = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-searchtimer-actions.js >/dev/null
	grep -F 'global.VdrSuiteSeriesArtworkSettings = Object.freeze' /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/settings-series-artwork.js >/dev/null
	! test -e /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recording-trash-ux.js
	test -d /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules
	test -d /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform
	test -d /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/locales
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/bootstrap.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/i18n.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/helpers.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/deferred-runtime-loader.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/locales/de.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/locales/en.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/channels.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/channel-browser.js
	cmp -s /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/channels.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/channel-browser.js
	! test -e /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/recordings.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/timers.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/searchtimers.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/media-import.js
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/modules/media-import.js
	! test -e /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recording-browser.js
	! test -e /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/recording-artwork.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/epg-cache.js
	test -f /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/style.css
	cmp web/frontend/manifest.webmanifest /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/manifest.webmanifest
	cmp web/frontend/pwa-icon-192.png /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/pwa-icon-192.png
	cmp web/frontend/pwa-icon-512.png /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/pwa-icon-512.png
	node tools/build_pwa_shell.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend --check
	node --check /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/service-worker.js
	cmp web/frontend/pwa-register.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/pwa-register.js
	cmp web/frontend/platform/home-persistence.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/home-persistence.js
	cmp web/frontend/platform/home-cache-runtime.js /tmp/vdr-suite-pkgroot/usr/share/vdr-suite/web/frontend/platform/home-cache-runtime.js
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/logo-vdr-suite.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/logo-vdr-suite-dark.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/icon-vdr-suite.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/favicon.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-sprite.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-thriller.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-musik.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-drama.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-mystery.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-scifi.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-serien.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-western.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-doku.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-action.svg
	test -f /tmp/vdr-suite-pkgroot/var/cache/vdr-suite/channel-logos/vdr-suite-brand/recording-genre-musical.svg
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-daemon.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-backend-agent.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-backend-agent-enroll.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-backend-agent-admin.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-backend-agent-command-admin.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-first-admin-bootstrap.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man8/vdr-suite-human-account-recover.8
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man5/vdr-suite.conf.5
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man1/vdr-suite-dashboard.1
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man1/vdr-suite-logo-sync.1
	test -f /tmp/vdr-suite-pkgroot/usr/share/man/man1/vdr-suite-media-calibrate.1
	test -f /tmp/vdr-suite-pkgroot/lib/systemd/system/vdr-suite-daemon.service
	test -f /tmp/vdr-suite-pkgroot/lib/systemd/system/vdr-suite-backend-agent.service
	test -f /tmp/vdr-suite-pkgroot/lib/systemd/system/vdr-suite-first-run.service
	test -f /tmp/vdr-suite-pkgroot/lib/systemd/system/vdr-suite-first-run.path
	printf '%s\n' 'VDR_SUITE_SECURITY_MODE=legacy-basic' 'VDR_SUITE_UPGRADE_SENTINEL=preserve' > /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon
	$(MAKE) install-systemd DESTDIR=/tmp/vdr-suite-pkgroot PREFIX=/usr
	grep -Fx 'VDR_SUITE_SECURITY_MODE=legacy-basic' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	grep -Fx 'VDR_SUITE_UPGRADE_SENTINEL=preserve' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
	! grep -Fx 'VDR_SUITE_SECURITY_MODE=enforced' /tmp/vdr-suite-pkgroot/etc/default/vdr-suite-daemon >/dev/null
