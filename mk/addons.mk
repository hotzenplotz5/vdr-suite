.PHONY: check-addon-contract check-addon-deb check-addon-registry stage-addon build-addon-deb

# Optional add-ons are staged individually, never in base make install.
check-addon-contract:
	python3 tools/addons/addon_contract.py check
	python3 -m unittest discover -s tools/addons -p 'test_addon_contract.py'
	python3 -m unittest discover -s tools/addons -p 'test_stage_media_tools_runtime.py'
	python3 -m unittest discover -s tools/addons -p 'test_media_tools_installer_provenance.py'

check-addon-deb:
	python3 -m unittest discover -s tools/addons -p 'test_addon_deb.py'

# Pure metadata inventory with no installation, activation or daemon interaction.
check-addon-registry:
	python3 -m unittest discover -s tools/addons -p 'test_installed_registry.py'
	python3 -m unittest discover -s tools/addons -p 'test_dpkg_evidence.py'
	python3 -m unittest discover -s tools/addons -p 'test_manual_handler_evidence.py'
	python3 -m unittest discover -s tools/addons -p 'test_admin_approval_evidence.py'
	python3 -m unittest discover -s tools/addons -p 'test_diagnose_mld_media_tools_approvals.py'
	python3 -m unittest discover -s tools/addons -p 'test_diagnose_mld_media_import_operation.py'
	sh -n tools/addons/diagnose_mld_media_tools_runtime.sh

stage-addon:
	python3 tools/addons/addon_contract.py stage --module "$(MODULE)" --destdir "$(DESTDIR)" --prefix "$(PREFIX)"

# Optional gallery UI and isolated HEIF decoder. Base install and the
# plugin-only package never build or install this helper.
.PHONY: stage-image-gallery-runtime stage-image-gallery-ui addon-image-heif
stage-image-gallery-ui:
	$(MAKE) stage-addon MODULE=image DESTDIR="$(DESTDIR)" PREFIX="$(PREFIX)"
	$(INSTALL) -D -m 0644 web/frontend/modules/image-gallery.js "$(DESTDIR)$(PREFIX)/share/vdr-suite/web/frontend/modules/image-gallery.js"

addon-image-heif: $(BUILD_DIR)/addons/vdr-suite-heif-preview

$(BUILD_DIR)/addons/vdr-suite-heif-preview: addons/image-gallery/src/HeifPreviewMain.cpp
	mkdir -p "$(BUILD_DIR)/addons"
	flags="$$( $(PKG_CONFIG) --cflags --libs libheif libjpeg )" && \
		$(CXX) $(CPPFLAGS) $(CXXFLAGS) -Werror $< -o "$(BUILD_DIR)/addons/vdr-suite-heif-preview" $$flags $(LDFLAGS)

stage-image-gallery-runtime: addon-image-heif
	$(MAKE) stage-image-gallery-ui DESTDIR="$(DESTDIR)" PREFIX="$(PREFIX)"
	$(INSTALL) -D -m 0755 "$(BUILD_DIR)/addons/vdr-suite-heif-preview" "$(DESTDIR)$(PREFIX)/libexec/vdr-suite/addons/image/vdr-suite-heif-preview"

# Explicit optional Music runtime asset; never a base-install dependency.
.PHONY: stage-music-runtime
stage-music-runtime:
	$(MAKE) stage-addon MODULE=music DESTDIR="$(DESTDIR)" PREFIX="$(PREFIX)"
	$(INSTALL) -D -m 0644 web/frontend/modules/music.js "$(DESTDIR)$(PREFIX)/share/vdr-suite/web/frontend/modules/music.js"

# Explicit optional Weather UI, no provider installation or activation.
.PHONY: stage-weather-runtime
stage-weather-runtime:
	$(MAKE) stage-addon MODULE=weather DESTDIR="$(DESTDIR)" PREFIX="$(PREFIX)"
	$(INSTALL) -D -m 0644 web/frontend/modules/weather.js "$(DESTDIR)$(PREFIX)/share/vdr-suite/web/frontend/modules/weather.js"

# IPTV UI and local guide helper are optional. No provider install or automatic activation.
.PHONY: stage-iptv-runtime
stage-iptv-runtime:
	$(MAKE) stage-addon MODULE=iptv DESTDIR="$(DESTDIR)" PREFIX="$(PREFIX)"
	$(INSTALL) -D -m 0644 web/frontend/modules/iptv.js "$(DESTDIR)$(PREFIX)/share/vdr-suite/web/frontend/modules/iptv.js"
	$(INSTALL) -D -m 0644 addons/iptv/extepg.py "$(DESTDIR)$(PREFIX)/share/vdr-suite/iptv/extepg.py"

# Build a standalone, explicitly nonfunctional Debian metadata scaffold package.
# No install, dependency changes or daemon access; caller owns output directory.
build-addon-deb:
	python3 tools/addons/build_deb.py --module "$(MODULE)" --output-dir "$(OUTPUT_DIR)" --maintainer "$(ADDON_MAINTAINER)"

# Reuse existing documentation and packaging regression CI entrypoints.
test-docs: check-addon-contract check-addon-registry
test-install-staging: check-addon-contract check-addon-deb check-addon-registry

# Standalone C++ source implementation, deliberately not part of default install
# or metadata-only add-on package until backend security/activation is complete.
.PHONY: addon-media-import test-addon-media-import
addon-media-import:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp addons/media-tools/src/main.cpp \
		-o "$(BUILD_DIR)/addons/vdr-suite-media-import"

test-addon-media-import:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp addons/media-tools/tests/test_media_import.cpp \
		-o "$(BUILD_DIR)/addons/test_media_import"
	"$(BUILD_DIR)/addons/test_media_import"

# Read-only MLD initial source settings contract (no live /etc writes).
.PHONY: test-addon-media-import-source-bootstrap
test-addon-media-import-source-bootstrap:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I core/daemon/include -I api/rest/include -I addons/media-tools/include \
		core/daemon/tests/test_local_media_import_source_bootstrap.cpp \
		-o "$(BUILD_DIR)/addons/test_media_import_source_bootstrap"
	"$(BUILD_DIR)/addons/test_media_import_source_bootstrap"

test-ci-fast: test-addon-media-import-source-bootstrap

# Isolated real-media smoke: FFmpeg/FFprobe are real; VDR index is a
# synthetic fixture. No live VDR files or installed service are accessed.
.PHONY: test-addon-media-import-ffmpeg
test-addon-media-import-ffmpeg:
	test -x /usr/bin/ffmpeg
	test -x /usr/bin/ffprobe
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I core/agent/include \
		-I core/addons/include -I core/security/include -I core/vdr/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaCheck.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/tests/test_media_import_ffmpeg.cpp \
		addons/media-tools/src/MediaImportDecisionMarker.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_media_import_ffmpeg"
	"$(BUILD_DIR)/addons/test_media_import_ffmpeg" $(MEDIA_TOOLS_FFMPEG_TEST_ARGS)

# Production source for the non-destructive HEVC review workflow.
# Local admin invocation is explicit; no Agent/API shrink mutation is enabled.
.PHONY: addon-media-shrink test-addon-media-shrink
addon-media-shrink:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/src/media_shrink_main.cpp \
		-o "$(BUILD_DIR)/addons/vdr-suite-media-shrink"

test-addon-media-shrink:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/tests/test_media_shrink.cpp \
		-o "$(BUILD_DIR)/addons/test_media_shrink"
	"$(BUILD_DIR)/addons/test_media_shrink"

# Protected Agent-local opaque review binding and durable one-shot publish
# start fence. Synthetic directories only; never VDR production data.
.PHONY: test-addon-media-shrink-local-review
test-addon-media-shrink-local-review:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/src/LocalMediaShrinkReviewStore.cpp \
		addons/media-tools/tests/test_local_media_shrink_review_store.cpp \
		-o "$(BUILD_DIR)/addons/test_local_media_shrink_review_store"
	"$(BUILD_DIR)/addons/test_local_media_shrink_review_store"

test-ci-fast: test-addon-media-shrink-local-review

# Isolated real stage/publish lifecycle via an explicitly injected
# authority; all input/output is under disposable fixtures, no VDR host.
.PHONY: test-addon-media-shrink-agent-executor
test-addon-media-shrink-agent-executor:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I addons/media-tools/include -I core/agent/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/src/LocalMediaShrinkReviewStore.cpp \
		addons/media-tools/src/LocalMediaShrinkAgentExecutor.cpp \
		addons/media-tools/tests/test_local_media_shrink_agent_executor.cpp \
		-o "$(BUILD_DIR)/addons/test_local_media_shrink_agent_executor"
	"$(BUILD_DIR)/addons/test_local_media_shrink_agent_executor"

test-ci-fast: test-addon-media-shrink-agent-executor

# Source-only regression for the shared ADR-0035 cache-recording native
# path projection, including distribution-neutral provider mount aliases.
.PHONY: test-addon-media-recording-source-resolution
test-addon-media-recording-source-resolution:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I core/daemon/include -I core/vdr/include \
		addons/media-tools/tests/test_media_recording_source_resolution.cpp \
		-o "$(BUILD_DIR)/addons/test_media_recording_source_resolution"
	"$(BUILD_DIR)/addons/test_media_recording_source_resolution"

test-ci-fast: test-addon-media-recording-source-resolution

# Public HEVC mutation contract, no durable reservation and no VDR IO.
.PHONY: test-addon-media-shrink-mutation-api
test-addon-media-shrink-mutation-api:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I api/rest/include \
		addons/media-tools/tests/test_media_shrink_mutation_api.cpp \
		-o "$(BUILD_DIR)/addons/test_media_shrink_mutation_api"
	"$(BUILD_DIR)/addons/test_media_shrink_mutation_api"

test-ci-fast: test-addon-media-shrink-mutation-api

.PHONY: test-addon-media-shrink-plan-api
test-addon-media-shrink-plan-api:
	python3 tools/check_hevc_nonblocking_operation_get.py
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I api/rest/include \
		-I core/daemon/include -I core/addons/include -I core/addons/media-tools/include \
		-I core/sqlite/include -I core/operations/include \
		core/sqlite/src/Database.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/src/MediaShrinkReviewRepository.cpp \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/tests/test_media_shrink_plan_api.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_media_shrink_plan_api"
	"$(BUILD_DIR)/addons/test_media_shrink_plan_api"

test-ci-fast: test-addon-media-shrink-plan-api

test-ci-fast: test-addon-media-shrink

# Staged HEVC review identity is bound to canonical ADR-0042 Operations.
# This never dispatches a worker or touches installed VDR recordings.
.PHONY: test-addon-media-shrink-core-review
test-addon-media-shrink-core-review:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/sqlite/include -I core/operations/include \
		-I core/addons/include -I core/addons/media-tools/include \
		core/sqlite/src/Database.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/src/MediaShrinkReviewRepository.cpp \
		core/addons/media-tools/tests/test_media_shrink_review_repository.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_media_shrink_review_repository"
	"$(BUILD_DIR)/addons/test_media_shrink_review_repository"

test-ci-fast: test-addon-media-shrink-core-review

# Reserve immutable HEVC stage/publish Operations using the canonical
# Core repository. Disposable in-memory SQLite; no recording files touched.
.PHONY: test-addon-media-shrink-core-admission
test-addon-media-shrink-core-admission:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I core/agent/include \
		-I core/sqlite/include -I core/operations/include \
		-I core/addons/include -I core/addons/media-tools/include \
		core/sqlite/src/Database.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationIdentity.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/src/MediaShrinkReviewRepository.cpp \
		core/addons/media-tools/src/MediaShrinkOperationAdmission.cpp \
		core/addons/media-tools/tests/test_media_shrink_operation_admission.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_media_shrink_operation_admission"
	"$(BUILD_DIR)/addons/test_media_shrink_operation_admission"

test-ci-fast: test-addon-media-shrink-core-admission


# Validate the structural HEVC command boundary before any Agent runtime is
# allowed to consider this command type. No filesystem or command execution.
.PHONY: test-addon-media-shrink-command-fence
test-addon-media-shrink-command-fence:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I addons/media-tools/include -I core/addons/include -I core/addons/media-tools/include \
		-I core/agent/include -I core/operations/include \
		core/addons/media-tools/tests/test_media_shrink_command_fence.cpp \
		-o "$(BUILD_DIR)/addons/test_media_shrink_command_fence"
	"$(BUILD_DIR)/addons/test_media_shrink_command_fence"

test-ci-fast: test-addon-media-shrink-command-fence

# M2: read-only TS and FFmpeg engine, exercised via standalone CLI and
# Suite API v1 integration on disposable fixtures; never touch real recordings.
.PHONY: addon-media-check test-addon-media-check
addon-media-check:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/media-tools/include \
		addons/media-tools/src/MediaCheck.cpp \
		addons/media-tools/src/MediaCheckFfmpeg.cpp \
		addons/media-tools/src/media_check_main.cpp \
		-o "$(BUILD_DIR)/addons/vdr-suite-media-check"

test-addon-media-check:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/media-tools/include \
		addons/media-tools/src/MediaCheck.cpp \
		addons/media-tools/src/MediaCheckFfmpeg.cpp \
		addons/media-tools/tests/test_media_check.cpp \
		-o "$(BUILD_DIR)/addons/test_media_check"
	"$(BUILD_DIR)/addons/test_media_check"

# Actual opaque Public API request -> local backend worker -> TS report.
.PHONY: test-addon-media-check-api
test-addon-media-check-api:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I api/rest/include \
		-I core/daemon/include -I core/sqlite/include \
		core/sqlite/src/Database.cpp \
		addons/media-tools/src/MediaCheck.cpp \
		addons/media-tools/src/MediaCheckFfmpeg.cpp \
		addons/media-tools/tests/test_media_check_api.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_media_check_api"
	"$(BUILD_DIR)/addons/test_media_check_api"

test-ci-fast: test-addon-media-check test-addon-media-check-api

# This package contains the C++ prototype under private libexec. It advertises
# zero Suite capabilities and is neither installed nor started by this target.
.PHONY: build-media-tools-cpp-deb test-addon-media-tools-package
build-media-tools-cpp-deb: addon-media-import addon-media-shrink addon-media-check
	python3 tools/addons/build_media_tools_cpp_deb.py \
		--binary "$(BUILD_DIR)/addons/vdr-suite-media-import" \
		--shrink-binary "$(BUILD_DIR)/addons/vdr-suite-media-shrink" \
		--check-binary "$(BUILD_DIR)/addons/vdr-suite-media-check" \
		--output-dir "$(OUTPUT_DIR)" --maintainer "$(ADDON_MAINTAINER)"

test-addon-media-tools-package:
	python3 -B -m unittest discover -s tools/addons -p 'test_debian_media_tools.py' -v
	python3 -B -m unittest discover -s tools/addons -p 'test_debian_media_tools_lifecycle.py' -v
	python3 -m unittest discover -s tools/addons -p 'test_media_tools_cpp_deb.py'
	python3 -m unittest discover -s tools/addons -p 'test_stage_media_tools_runtime.py'
	python3 -B -m unittest discover -s tools/addons -p 'test_install_media_tools_payload.py'
	python3 -m unittest discover -s tools/addons -p 'test_media_tools_observed_live_update.py'
	bash -n tools/addons/install_media_tools_mixed_yavdr.sh
	bash -n tools/addons/resume_media_tools_mixed_yavdr.sh

# MT.I3.3: synthetic distribution/payload matrix only; no C++ build or host changes.
.PHONY: test-media-tools-i33-portability
test-media-tools-i33-portability:
	python3 -B -m unittest discover -s tools/addons -p 'test_media_tools_i33_portability.py' -v

test-install-staging: test-media-tools-i33-portability

# MT.I3.3: execute the existing Core progression query and Agent uniqueness
# indexes against isolated SQLite fixtures (including simulated DB reopen).
.PHONY: test-media-tools-i33-core-recovery
test-media-tools-i33-core-recovery:
	python3 -B -m unittest discover -s tools/addons -p 'test_media_tools_i33_core_recovery.py' -v

test-install-staging: test-media-tools-i33-core-recovery

# MT.I4: build a disabled .deb from the already composed, independently
# reviewed MT.I1 sealed runtime. Never compile, install, migrate or activate.
.PHONY: build-media-tools-stage-deb
build-media-tools-stage-deb:
	@test -n "$(RUNTIME_STAGE)" && test -n "$(APPROVED_HANDLER_SHA256)" || { echo 'RUNTIME_STAGE and APPROVED_HANDLER_SHA256 required' >&2; exit 1; }
	python3 tools/addons/build_media_tools_cpp_deb.py \
		--sealed-stage "$(RUNTIME_STAGE)" \
		--approved-handler-sha256 "$(APPROVED_HANDLER_SHA256)" \
		--output-dir "$(OUTPUT_DIR)" --maintainer "$(ADDON_MAINTAINER)"

# Desktop/HandBrake and Skip deferral: backend-inventory source identity,
# fd-bound marker rename and confirmed source cleanup; no VDR writes. This test
# operates ONLY on explicitly supplied disposable TMPDIR fixtures.
.PHONY: test-addon-media-import-decision-markers
test-addon-media-import-decision-markers:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I addons/media-tools/include -I core/agent/include \
		-I core/addons/include -I core/security/include -I core/vdr/include \
		addons/media-tools/src/MediaImportDecisionMarker.cpp \
		addons/media-tools/tests/test_media_import_decision_marker.cpp \
		-Wl,--wrap=unlinkat,--wrap=fsync,--wrap=openat,--wrap=fstatat -lcrypto -o "$(BUILD_DIR)/addons/test_media_import_decision_marker"
	"$(BUILD_DIR)/addons/test_media_import_decision_marker"

test-ci-fast: test-addon-media-import-decision-markers
test-ci-fast: test-addon-media-import
# MT.META3: existing Core and Public-v1 artwork projections are also tested.
test-ci-fast: test-addon-media-import-catalog test-addon-media-import-source-list-api
test-install-staging: test-addon-media-tools-package

# Core-owned, standalone access-decision library. No daemon/HTTP wiring.
.PHONY: test-addon-access-policy
test-addon-access-policy:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include -I core/vdr/include \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/tests/test_addon_access_policy.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_access_policy"
	"$(BUILD_DIR)/addons/test_addon_access_policy"

test-ci-fast: test-addon-access-policy

# Durable *desired* state only: SQLite CAS, no live daemon, routes or jobs.
.PHONY: test-addon-activation-intent
test-addon-activation-intent:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/tests/test_addon_activation_intent_repository.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_activation_intent"
	"$(BUILD_DIR)/addons/test_addon_activation_intent"

test-ci-fast: test-addon-activation-intent

# Dry-run C++ bridge between persisted intent and existing actor/backend gate.
# No runtime worker, provider discovery, API route or package installation.
.PHONY: test-addon-admission-preview
test-addon-admission-preview:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/src/AddonAdmissionReadService.cpp \
		core/addons/tests/test_addon_admission_read_service.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_admission_preview"
	"$(BUILD_DIR)/addons/test_addon_admission_preview"

test-ci-fast: test-addon-admission-preview

# Immutable reviewed handler identity; no runtime integration/dispatch.
.PHONY: test-addon-handler-registry
test-addon-handler-registry:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/tests/test_addon_handler_registry.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_handler_registry"
	"$(BUILD_DIR)/addons/test_addon_handler_registry"

test-ci-fast: test-addon-handler-registry

# Compile the actual Core trust-call site without requiring a full daemon link.
# The authenticated observation and root-approval reader have separate tests.
.PHONY: test-addon-core-approval-daemon-compile
test-addon-core-approval-daemon-compile:
	$(BUILD_CXX) $(CXXFLAGS) -Icore/timers/include -fsyntax-only \
		core/daemon/src/DaemonRuntimeInitialization.cpp \
		core/addons/media-tools/src/MediaImportOperationFence.cpp \
		core/addons/media-tools/src/MediaShrinkOperationFence.cpp \
		core/http/src/TestHttpServer.cpp

# Secure, strictly bounded administration wire contract.
.PHONY: test-addon-activation-http-payload
test-addon-activation-http-payload:
	$(BUILD_CXX) $(CXXFLAGS) -Werror \
		core/addons/tests/test_addon_activation_http_payload.cpp \
		-o "$(BUILD_DIR)/test_addon_activation_http_payload"
	"$(BUILD_DIR)/test_addon_activation_http_payload"

test-ci-fast: test-addon-activation-http-payload

# Non-executable common source/deb provider admission contract.
.PHONY: test-addon-provider-admission
test-addon-provider-admission:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/tests/test_addon_provider_admission.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_provider_admission"
	"$(BUILD_DIR)/addons/test_addon_provider_admission"

test-ci-fast: test-addon-provider-admission

# Non-authorizing provider snapshot: pinned binary/version + backend generation.
.PHONY: test-addon-provider-binding
test-addon-provider-binding:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/tests/test_addon_provider_binding.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_provider_binding"
	"$(BUILD_DIR)/addons/test_addon_provider_binding"

test-ci-fast: test-addon-provider-binding

# Fail-closed bridge into the established Core RuntimeEvidence contract.
.PHONY: test-addon-provider-read-service
test-addon-provider-read-service:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include -I core/vdr/include \
		core/addons/tests/test_addon_provider_read_service.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_provider_read_service"
	"$(BUILD_DIR)/addons/test_addon_provider_read_service"

test-ci-fast: test-addon-provider-read-service

# Independent approval matching; no runtime authority or execution.
.PHONY: test-addon-provider-approval
test-addon-provider-approval:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/tests/test_addon_provider_approval.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_provider_approval"
	"$(BUILD_DIR)/addons/test_addon_provider_approval"

test-ci-fast: test-addon-provider-approval

# Internal admin coordinator: same-transaction Suite accountability + intent CAS.
.PHONY: test-addon-administration-service
test-addon-administration-service:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/security/src/AccountabilityEventRepository.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/src/AddonAdministrationService.cpp \
		core/addons/tests/test_addon_administration_service.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_administration_service"
	"$(BUILD_DIR)/addons/test_addon_administration_service"

test-ci-fast: test-addon-administration-service

# Read-only Media Tools maintenance diagnostic using the real durable
# activation and MutationOperation repositories. No package action or lock.
.PHONY: test-addon-maintenance-read
test-addon-maintenance-read:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		-I core/operations/include \
		core/sqlite/src/Database.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/media-tools/src/AddonMediaToolsMaintenanceReadService.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/tests/test_addon_media_tools_maintenance_read_service.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_maintenance_read"
	"$(BUILD_DIR)/addons/test_addon_maintenance_read"

test-ci-fast: test-addon-maintenance-read

# Core-owned global Media Import reservation fence. The same SQLite write
# transaction owns the freeze and the creation of every media.import operation.
# No host package maintenance, worker execution or live activation.
.PHONY: test-addon-maintenance-freeze
test-addon-maintenance-freeze:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I addons/media-tools/include \
		-I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		-I core/operations/include \
		core/sqlite/src/Database.cpp \
		core/security/src/AccountabilityEventRepository.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/media-tools/src/AddonMediaImportMaintenanceFence.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/tests/test_addon_media_import_maintenance_fence.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_maintenance_freeze"
	"$(BUILD_DIR)/addons/test_addon_maintenance_freeze"

test-ci-fast: test-addon-maintenance-freeze

# Global cross-backend source-only maintenance DIAGNOSTIC. Synthetic Agent
# command rows, real Core SQLite owners, root-only isolated lock fixture.
# Never grants a package install, updates live state, or opens an API route.
.PHONY: build-addon-global-maintenance-inspection-test
build-addon-global-maintenance-inspection-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I addons/media-tools/include \
		-I core/security/include -I core/vdr/include \
		-I core/sqlite/include -I core/operations/include \
		core/sqlite/src/Database.cpp \
		core/security/src/AccountabilityEventRepository.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/media-tools/src/AddonMediaImportMaintenanceFence.cpp \
		core/addons/media-tools/src/AddonMediaToolsMaintenanceInspection.cpp \
		addons/media-tools/src/MediaImport.cpp \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/tests/test_addon_media_tools_maintenance_inspection.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_global_maintenance_inspection"

# Admin-only desired-state inventory. Effective/active capabilities remain empty.
.PHONY: test-addon-activation-catalog
test-addon-activation-catalog:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-I core/addons/include -I core/addons/media-tools/include -I core/security/include \
		-I core/vdr/include -I core/sqlite/include \
		core/sqlite/src/Database.cpp \
		core/addons/src/AddonAccessPolicy.cpp \
		core/addons/src/AddonActivationIntentRepository.cpp \
		core/addons/src/AddonActivationCatalogReadService.cpp \
		core/addons/tests/test_addon_activation_catalog_read_service.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_addon_activation_catalog"
	"$(BUILD_DIR)/addons/test_addon_activation_catalog"

test-ci-fast: test-addon-activation-catalog

# Read-only binding to existing operation/Agent identities; never dispatches.
.PHONY: test-addon-agent-dispatch-gate
test-addon-agent-dispatch-gate:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I core/addons/include -I core/addons/media-tools/include -I core/agent/include -I core/operations/include \
		core/addons/tests/test_addon_agent_dispatch_gate.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_agent_dispatch_gate"
	"$(BUILD_DIR)/addons/test_addon_agent_dispatch_gate"

test-ci-fast: test-addon-agent-dispatch-gate

# Build only: privileged fixture executes ONLY in disposable CI under /root.
.PHONY: build-addon-pinned-handler-test
build-addon-pinned-handler-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/tests/test_addon_pinned_handler.cpp -lcrypto \
		-o "$(BUILD_DIR)/addons/test_addon_pinned_handler"

# Build only. The real root-owned fixture is run in disposable CI.
.PHONY: build-addon-root-approval-test
build-addon-root-approval-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/src/AddonRootApproval.cpp \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/src/AddonInstallSnapshot.cpp \
		core/addons/tests/test_addon_root_approval.cpp -lcrypto \
		-o "$(BUILD_DIR)/addons/test_addon_root_approval"

# Build only; drops privileges in a root-owned disposable CI fixture.
.PHONY: build-addon-nonroot-snapshot-test
build-addon-nonroot-snapshot-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/src/AddonRootApproval.cpp \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/src/AddonInstallSnapshot.cpp \
		core/addons/tests/test_addon_nonroot_snapshot.cpp -lcrypto \
		-o "$(BUILD_DIR)/addons/test_addon_nonroot_snapshot"

# Reuse the actual canonical Agent poll implementation, not a mock registry.
.PHONY: test-addon-agent-advertisement
test-addon-agent-advertisement:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) $(CXXFLAGS) \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		$(AGENT_COMMAND_JSON_SRC) \
		$(AGENT_COMMAND_CLIENT_SRC) \
		core/agent/tests/test_backend_agent_command_client.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_addon_agent_advertisement"
	"$(BUILD_DIR)/addons/test_addon_agent_advertisement"

# Read-only permission descriptor catalog for settings, no grant mutation.
.PHONY: test-addon-permission-catalog
test-addon-permission-catalog:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I core/addons/include -I core/addons/media-tools/include \
		core/addons/tests/test_addon_permission_catalog.cpp \
		-o "$(BUILD_DIR)/addons/test_addon_permission_catalog"
	"$(BUILD_DIR)/addons/test_addon_permission_catalog"

test-ci-fast: test-addon-permission-catalog

# Inert add-on-owned request envelope; no Core execution or package install.
.PHONY: test-media-tools-agent-request
test-media-tools-agent-request:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I addons/media-tools/include \
		addons/media-tools/tests/test_media_tools_agent_request.cpp \
		-o "$(BUILD_DIR)/addons/test_media_tools_agent_request"
	"$(BUILD_DIR)/addons/test_media_tools_agent_request"

test-ci-fast: test-media-tools-agent-request

# Media Tools consumes canonical Suite operation and Agent contracts; no job creation.
.PHONY: test-media-tools-canonical-agent-bridge
test-media-tools-canonical-agent-bridge:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		-I addons/media-tools/include -I core/agent/include \
		-I core/operations/include \
		addons/media-tools/tests/test_media_tools_canonical_agent_bridge.cpp \
		-o "$(BUILD_DIR)/addons/test_media_tools_canonical_agent_bridge"
	"$(BUILD_DIR)/addons/test_media_tools_canonical_agent_bridge"

test-ci-fast: test-media-tools-canonical-agent-bridge


# A6 integration: genuine durable Agent polling/receipts/recovery, isolated
# injected executor only. No production activation or recording mutation.
.PHONY: test-media-tools-agent-dispatch
test-media-tools-agent-dispatch:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) $(CXXFLAGS) -Werror \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		$(AGENT_COMMAND_JSON_SRC) \
		$(AGENT_COMMAND_CLIENT_SRC) \
		addons/media-tools/tests/test_media_tools_agent_dispatch.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_media_tools_agent_dispatch"
	"$(BUILD_DIR)/addons/test_media_tools_agent_dispatch"

test-ci-fast: test-media-tools-agent-dispatch

# Build-only: root-owned mock installation and /bin/true executable in CI.
.PHONY: build-media-tools-pinned-agent-executor-test
build-media-tools-pinned-agent-executor-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror \
		addons/media-tools/tests/fake_pinned_media_import_receipt.cpp \
		-o "$(BUILD_DIR)/addons/fake_pinned_media_import_receipt"
	$(CXX) $(CXXFLAGS) -Werror -Icore/addons/include -I core/addons/media-tools/include \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		core/addons/src/AddonRootApproval.cpp \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/src/AddonInstallSnapshot.cpp \
		addons/media-tools/src/PinnedMediaImportAgentExecutor.cpp \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/MediaImportDecisionMarker.cpp \
		addons/media-tools/tests/test_pinned_media_import_agent_executor.cpp \
		-Wl,--wrap=unlinkat,--wrap=fsync -lcrypto -o "$(BUILD_DIR)/addons/test_pinned_media_import_agent_executor"

# A6.1: root-owned backend-local opaque source map. Only CI runs this test
# as root in a disposable /run fixture; no productive import is performed.
.PHONY: build-media-tools-local-inventory-test
build-media-tools-local-inventory-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) $(CXXFLAGS) -Werror -Icore/addons/include -I core/addons/media-tools/include \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/LocalMediaImportInventory.cpp \
		addons/media-tools/tests/test_local_media_import_inventory.cpp \
		-o "$(BUILD_DIR)/addons/test_local_media_import_inventory"

# A6.2 Core Grant adapter: actual durable receipt and authenticated server recheck.
.PHONY: test-media-tools-effective-authorization
test-media-tools-effective-authorization:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) $(CXXFLAGS) -Werror \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		$(AGENT_COMMAND_JSON_SRC) \
		$(AGENT_COMMAND_CLIENT_SRC) \
		core/agent/src/BackendAgentMediaImportAuthorization.cpp \
		core/agent/src/BackendAgentMediaShrinkAuthorization.cpp \
		core/agent/tests/test_backend_agent_media_import_authorization.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_backend_agent_media_import_authorization"
	"$(BUILD_DIR)/addons/test_backend_agent_media_import_authorization"

# A6.3: the exact opted-in Agent composition, verified in root-only
# disposable CI with a non-recording synthetic ELF handler.
.PHONY: build-media-tools-agent-composition-test
build-media-tools-agent-composition-test:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) $(CXXFLAGS) -Werror \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		$(AGENT_COMMAND_JSON_SRC) \
		$(AGENT_COMMAND_CLIENT_SRC) \
		core/addons/src/AddonRootApproval.cpp \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/src/AddonInstallSnapshot.cpp \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/LocalMediaImportInventory.cpp \
		addons/media-tools/src/PinnedMediaImportAgentExecutor.cpp \
		addons/media-tools/src/MediaImportDecisionMarker.cpp \
		core/agent/src/BackendAgentMediaImportAuthorization.cpp \
		core/agent/src/BackendAgentMediaImportRuntime.cpp \
		core/agent/tests/test_backend_agent_media_import_runtime.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_backend_agent_media_import_runtime"

# MT.I3.3 real C++ Agent lifecycle regression, on isolated fixture roots.
# This is NOT a live daemon/agent service restart and does NOT mutate media.
# Existing Agent test fixture requires root, TMPDIR=/root, safe /run and uses
# /bin/true as a fake pinned import executable. Keep its /run cleanup local.
# Explicitly excluded from generic staging/CI tests because it needs root.
.PHONY: test-media-tools-i33-agent-recovery
test-media-tools-i33-agent-recovery:
	@test "`id -u`" -eq 0 || { echo "MT_I33_AGENT=ROOT_REQUIRED" >&2; exit 1; }
	@test -d /run && test -x /bin/true && test -d /root || { echo "MT_I33_AGENT=FIXTURE_PREREQUISITES_MISSING" >&2; exit 1; }
	$(MAKE) test-media-tools-canonical-agent-bridge
	$(MAKE) test-media-tools-agent-dispatch
	TMPDIR=/root $(MAKE) test-media-tools-effective-authorization
	$(MAKE) build-media-tools-agent-composition-test
	TMPDIR=/root "$(BUILD_DIR)/addons/test_backend_agent_media_import_runtime"
	@echo "MT_I33_AGENT_RECOVERY=PASS"

# MT.HA portable payload install. No init system, service, Suite deploy,
# frontend, media-root or database operations. The existing operator shell
# (including root on yaVDR) may prepare and seal; no Suite rebuild happens.
# install-media-tools consumes independently reviewed bytes.
MEDIA_TOOLS_WORKDIR ?= $(CURDIR)/.build/media-tools-prepared
MEDIA_TOOLS_STAGE ?= $(MEDIA_TOOLS_WORKDIR)/stage-with-media-tools
MEDIA_TOOLS_BASE_STAGE ?=
MEDIA_TOOLS_WORKER_DIR ?= $(BUILD_DIR)/addons
MEDIA_TOOLS_WORKER_SOURCE_COMMIT ?=

.PHONY: prepare-media-tools stage-media-tools install-media-tools test-install-media-tools-payload
# Reuse the already sealed Suite stage and already compiled add-on workers.
# Deliberately no call to stage-install-runtime, daemon or backend-agent.
prepare-media-tools:
	@test -n "$(MEDIA_TOOLS_BASE_STAGE)" || { echo 'MEDIA_TOOLS_BASE_STAGE required (reuse sealed Suite stage)' >&2; exit 1; }
	@test -n "$(MEDIA_TOOLS_WORKER_SOURCE_COMMIT)" || { echo 'MEDIA_TOOLS_WORKER_SOURCE_COMMIT required (exact commit that built the workers)' >&2; exit 1; }
	python3 -B tools/addons/prepare_media_tools_existing.py \
		--base-stage "$(MEDIA_TOOLS_BASE_STAGE)" \
		--worker-directory "$(MEDIA_TOOLS_WORKER_DIR)" \
		--worker-source-commit "$(MEDIA_TOOLS_WORKER_SOURCE_COMMIT)" \
		--output-workdir "$(MEDIA_TOOLS_WORKDIR)"

stage-media-tools:
	@test -n "$(APPROVED_HANDLER_SHA256)" || { echo 'APPROVED_HANDLER_SHA256 required (independent review)' >&2; exit 1; }
	@test -f "$(MEDIA_TOOLS_WORKDIR)/source-commit.txt" || { echo 'Run make prepare-media-tools first' >&2; exit 1; }
	@test -f "$(MEDIA_TOOLS_WORKDIR)/stage/.vdr-suite-install-runtime-manifest.json" || { echo 'Sealed base stage missing' >&2; exit 1; }
	@test ! -e "$(MEDIA_TOOLS_STAGE)" || { echo 'Candidate sealed stage already exists; refuse overwrite' >&2; exit 1; }
	@printf '%s\n%s\n' "$$(cat "$(MEDIA_TOOLS_WORKDIR)/source-commit.txt")" "$(APPROVED_HANDLER_SHA256)" > "$(MEDIA_TOOLS_WORKDIR)/candidate.txt"
	python3 tools/addons/stage_media_tools_runtime.py \
		--prepared-workdir "$(MEDIA_TOOLS_WORKDIR)" \
		--output-stage "$(MEDIA_TOOLS_STAGE)" \
		--approved-handler-sha256 "$(APPROVED_HANDLER_SHA256)"

install-media-tools:
	@test -n "$(APPROVED_HANDLER_SHA256)" || { echo 'APPROVED_HANDLER_SHA256 required (independent review)' >&2; exit 1; }
	python3 -B tools/addons/install_media_tools_payload.py \
		--sealed-stage "$(MEDIA_TOOLS_STAGE)" \
		--approved-handler-sha256 "$(APPROVED_HANDLER_SHA256)" \
		--previous-approved-handler-sha256 "$(PREVIOUS_APPROVED_HANDLER_SHA256)" \
		--live-root "$(LIVE_ROOT)"

test-install-media-tools-payload:
	python3 -B -m unittest discover -s tools/addons -p 'test_install_media_tools_payload.py'

# MT.ENC3.2: independent frontend GET/POST contract, also in ordinary UI tests.
.PHONY: test-media-tools-encoding-settings
test-media-tools-encoding-settings:
	node --check web/frontend/settings-media-tools-encoding.js
	node web/frontend/tests/test_media_tools_encoding_settings.js

test-ci-frontend: test-media-tools-encoding-settings
test-frontend-contracts: test-media-tools-encoding-settings

# Isolated image-gallery domain regression; no live sources or services.
.PHONY: test-addon-image-catalog
test-addon-image-catalog:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/image-gallery/include \
		addons/image-gallery/src/ImageGalleryCatalog.cpp addons/image-gallery/tests/test_image_gallery_catalog.cpp \
		-o "$(BUILD_DIR)/addons/test_image_gallery_catalog"
	"$(BUILD_DIR)/addons/test_image_gallery_catalog"

test-ci-fast: test-addon-image-catalog

.PHONY: test-addon-image-local-browse
test-addon-image-local-browse:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/image-gallery/include -I core/vdr/include \
		addons/image-gallery/src/ImageGalleryCatalog.cpp addons/image-gallery/src/LocalImageGalleryProvider.cpp \
		core/vdr/src/EpgArtworkPathPolicy.cpp addons/image-gallery/tests/test_local_image_gallery_provider.cpp \
		-o "$(BUILD_DIR)/addons/test_local_image_gallery_provider"
	"$(BUILD_DIR)/addons/test_local_image_gallery_provider"

test-ci-fast: test-addon-image-local-browse

.PHONY: test-addon-image-source-settings
test-addon-image-source-settings:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/image-gallery/include \
		addons/image-gallery/src/ImageGalleryCatalog.cpp addons/image-gallery/src/ImageGallerySourceSettings.cpp \
		addons/image-gallery/tests/test_image_gallery_source_settings.cpp \
		-o "$(BUILD_DIR)/addons/test_image_gallery_source_settings"
	"$(BUILD_DIR)/addons/test_image_gallery_source_settings"

test-ci-fast: test-addon-image-source-settings

.PHONY: test-addon-image-gallery-frontend
test-addon-image-gallery-frontend:
	node web/frontend/tests/test_image_gallery_navigation.js
	node web/frontend/tests/test_image_gallery_mount.js

test-ci-frontend: test-addon-image-gallery-frontend

.PHONY: test-addon-music-frontend
test-addon-music-frontend:
	node web/frontend/tests/test_music_public_v1_client.js
	node web/frontend/tests/test_music_mount.js

test-ci-frontend: test-addon-music-frontend
test-frontend-contracts: test-addon-music-frontend
test-frontend-contracts: test-addon-image-gallery-frontend

.PHONY: test-addon-image-api
test-addon-image-api:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/image-gallery/include -I core/vdr/include -I api/rest/include \
		addons/image-gallery/src/ImageGalleryCatalog.cpp addons/image-gallery/src/ImageGallerySourceSettings.cpp \
		addons/image-gallery/src/LocalImageGalleryProvider.cpp addons/image-gallery/src/ImageGalleryApi.cpp \
		core/vdr/src/EpgArtworkPathPolicy.cpp addons/image-gallery/tests/test_image_gallery_api.cpp \
		-o "$(BUILD_DIR)/addons/test_image_gallery_api"
	"$(BUILD_DIR)/addons/test_image_gallery_api"

test-ci-fast: test-addon-image-api

# Real coded single/grid/rotation HEIF fixtures, generated offline with FFmpeg.
.PHONY: test-addon-image-heif
test-addon-image-heif: addon-image-heif
	$(CXX) -std=c++17 -Wall -Wextra -Werror -Icore/media/include \
		core/media/src/ArtworkPreviewCache.cpp core/media/src/MediaProcessRunner.cpp \
		addons/image-gallery/tests/test_heif_preview.cpp -lcrypto -pthread \
		-o "$(BUILD_DIR)/addons/test_heif_preview"
	python3 addons/image-gallery/tests/test_heif_preview.py "$(BUILD_DIR)/addons/vdr-suite-heif-preview" "$(BUILD_DIR)/addons/test_heif_preview"

test-ci-fast: test-addon-image-heif

.PHONY: test-addon-weather-frontend
test-addon-weather-frontend:
	node --check web/frontend/modules/weather.js
	node web/frontend/tests/test_weather_mount.js
	node web/frontend/tests/test_weather_public_v1_client.js

test-ci-frontend: test-addon-weather-frontend
test-frontend-contracts: test-addon-weather-frontend

# Standalone IPTV parser, local HTTP fixture and SQLite repository tests.
# Optional public channel catalog: synthetic fixtures, no external network.
.PHONY: test-addon-iptv-catalog
test-addon-iptv-catalog:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/agent/include -I core/http/include $$($(PKG_CONFIG) --cflags libcurl) \
		addons/iptv/src/IptvOrgCatalog.cpp core/http/src/CurlExternalArtworkHttpTransport.cpp addons/iptv/tests/test_iptv_org_catalog.cpp \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_org_catalog"
	"$(BUILD_DIR)/addons/test_iptv_org_catalog"

.PHONY: test-addon-iptv-match
test-addon-iptv-match:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include -I core/agent/include -I core/http/include -I core/media/include -I api/rest/include \
		$$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp core/http/src/CurlExternalArtworkHttpTransport.cpp \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/M3uHttpSource.cpp \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/src/M3uPersistentCatalog.cpp addons/iptv/src/M3uSourceRuntime.cpp addons/iptv/src/XtreamProvider.cpp \
		addons/iptv/src/IptvOrgCatalog.cpp addons/iptv/src/IptvCatalogMatch.cpp addons/iptv/src/IptvCatalogSuggestions.cpp addons/iptv/src/IptvCatalogLogos.cpp core/media/src/MediaProcessRunner.cpp \
		addons/iptv/tests/test_iptv_catalog_match.cpp -lsqlite3 \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_catalog_match"
	"$(BUILD_DIR)/addons/test_iptv_catalog_match"
	node web/frontend/tests/test_iptv_catalog_logo.js

.PHONY: test-addon-iptv-vod
test-addon-iptv-vod:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/agent/include $$($(PKG_CONFIG) --cflags libcurl) \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/XtreamProvider.cpp \
		addons/iptv/tests/test_iptv_vod_catalog.cpp \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_vod_catalog"
	python3 addons/iptv/tests/test_iptv_vod_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_catalog"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/media/include -I core/http/include -I core/agent/include -I core/addons/include -I api/rest/include $$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/media/src/MediaSessionRepository.cpp core/media/src/MediaRouteLeaseRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp core/media/src/MediaAccessGrantAuthenticator.cpp core/media/src/MediaHlsArtifactReader.cpp \
		core/media/src/RecordingSourceFingerprint.cpp core/media/src/SegmentedRecordingByteSource.cpp core/media/src/RecordingDirectSourceRegistry.cpp \
		core/http/src/MediaGatewayHttpServer.cpp core/media/src/MediaPlaybackContract.cpp core/media/src/ContinueWatchingRepository.cpp addons/iptv/src/IptvVodHttpSource.cpp addons/iptv/tests/test_iptv_vod_http_source.cpp \
		-lsqlite3 -lcrypt $$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_vod_http_source"
	python3 addons/iptv/tests/test_iptv_vod_http_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_http_source"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/daemon/include -I core/operations/include $$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/operations/src/MutationOperation.cpp core/operations/src/MutationOperationIdentity.cpp core/operations/src/MutationOperationRepository.cpp \
		addons/iptv/src/IptvVodHttpSource.cpp core/daemon/src/IptvVodAcquisitionOperation.cpp core/daemon/src/IptvVodAcquisitionRuntime.cpp addons/iptv/tests/test_iptv_vod_acquisition_operation.cpp \
		-lsqlite3 -lcrypto $$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_vod_acquisition_operation"
	python3 addons/iptv/tests/test_iptv_vod_http_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_acquisition_operation" --operation

# Real local FFmpeg fixture; independent of the catalog/gateway contract tests.
.PHONY: test-addon-iptv-vod-ffmpeg
test-addon-iptv-vod-ffmpeg:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/media/include -I core/http/include $$($(PKG_CONFIG) --cflags libcurl) \
		addons/iptv/src/IptvVodHttpSource.cpp addons/iptv/src/IptvVodCompatibility.cpp addons/iptv/src/IptvLiveHttpInput.cpp core/media/src/MediaProcessRunner.cpp core/media/src/FfprobeRecordingSource.cpp core/media/src/MediaPresentationSelector.cpp core/media/src/MediaTranscodePolicy.cpp addons/iptv/tests/test_iptv_vod_ffmpeg.cpp \
		$$($(PKG_CONFIG) --libs libcurl) -lcrypto -o "$(BUILD_DIR)/addons/test_iptv_vod_ffmpeg"
	python3 addons/iptv/tests/test_iptv_vod_ffmpeg_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_ffmpeg"

# Finite HLS private input + common FFmpeg worker, without a daemon build.
.PHONY: test-addon-iptv-vod-hls
test-addon-iptv-vod-hls:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/media/include -I core/http/include -I core/vdr/include -I core/agent/include -I core/addons/include -I api/rest/include $$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/media/src/MediaSessionRepository.cpp core/media/src/MediaRouteLeaseRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp core/media/src/MediaAccessGrantAuthenticator.cpp core/media/src/MediaHlsArtifactReader.cpp \
		core/media/src/RecordingSourceFingerprint.cpp core/media/src/SegmentedRecordingByteSource.cpp core/media/src/RecordingDirectSourceRegistry.cpp \
		core/http/src/MediaGatewayHttpServer.cpp core/http/src/SimpleHttpListener.cpp core/media/src/MediaPlaybackContract.cpp core/media/src/MediaSessionWorkspace.cpp \
		addons/iptv/src/IptvVodHttpSource.cpp addons/iptv/src/IptvVodCompatibility.cpp addons/iptv/src/IptvVodCompatibilitySession.cpp addons/iptv/src/IptvLiveHttpInput.cpp core/media/src/MediaProcessRunner.cpp core/media/src/FfprobeRecordingSource.cpp core/media/src/MediaPresentationSelector.cpp core/media/src/MediaTranscodePolicy.cpp addons/iptv/tests/test_iptv_vod_hls.cpp \
		-lsqlite3 -lcrypt -lcrypto $$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_vod_hls"
	python3 addons/iptv/tests/test_iptv_vod_hls_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_hls"

.PHONY: test-addon-iptv-vod-seek
test-addon-iptv-vod-seek:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/media/include -I core/http/include -I core/vdr/include -I core/agent/include -I core/addons/include -I api/rest/include $$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/media/src/MediaSessionRepository.cpp core/media/src/MediaRouteLeaseRepository.cpp \
		core/media/src/MediaSessionIssuanceService.cpp core/media/src/MediaAccessGrantAuthenticator.cpp core/media/src/MediaHlsArtifactReader.cpp \
		core/media/src/RecordingSourceFingerprint.cpp core/media/src/SegmentedRecordingByteSource.cpp core/media/src/RecordingDirectSourceRegistry.cpp \
		core/http/src/MediaGatewayHttpServer.cpp core/http/src/SimpleHttpListener.cpp core/media/src/MediaPlaybackContract.cpp core/media/src/MediaSessionWorkspace.cpp \
		addons/iptv/src/IptvVodHttpSource.cpp addons/iptv/src/IptvVodCompatibility.cpp addons/iptv/src/IptvVodCompatibilitySession.cpp addons/iptv/src/IptvLiveHttpInput.cpp core/media/src/MediaProcessRunner.cpp core/media/src/FfprobeRecordingSource.cpp core/media/src/MediaPresentationSelector.cpp core/media/src/MediaTranscodePolicy.cpp addons/iptv/tests/test_iptv_vod_seek.cpp \
		-lsqlite3 -lcrypt -lcrypto $$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_vod_seek"
	python3 addons/iptv/tests/test_iptv_vod_seek_fixture.py "$(BUILD_DIR)/addons/test_iptv_vod_seek"

.PHONY: test-addon-iptv-m3u
test-addon-iptv-m3u: test-addon-iptv-catalog test-addon-iptv-match test-addon-iptv-vod
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp \
		addons/iptv/tests/test_m3u_catalog.cpp \
		-o "$(BUILD_DIR)/addons/test_m3u_catalog"
	"$(BUILD_DIR)/addons/test_m3u_catalog"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include -I core/agent/include \
		addons/iptv/src/StalkerProvider.cpp addons/iptv/tests/test_stalker_parser.cpp \
		-o "$(BUILD_DIR)/addons/test_stalker_parser"
	"$(BUILD_DIR)/addons/test_stalker_parser" addons/iptv/tests/fixtures/stalker
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include -I core/agent/include \
		addons/iptv/src/StalkerAuth.cpp addons/iptv/tests/test_stalker_auth.cpp \
		-lcrypto -o "$(BUILD_DIR)/addons/test_stalker_auth"
	"$(BUILD_DIR)/addons/test_stalker_auth" addons/iptv/tests/fixtures/stalker
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include \
		$$($(PKG_CONFIG) --cflags libcurl) \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp \
		addons/iptv/src/M3uHttpSource.cpp addons/iptv/tests/test_m3u_http_source.cpp \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_m3u_http_source"
	python3 addons/iptv/tests/test_m3u_http_fixture.py "$(BUILD_DIR)/addons/test_m3u_http_source"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include -I core/agent/include $$($(PKG_CONFIG) --cflags libcurl) \
		addons/iptv/src/XtreamProvider.cpp addons/iptv/tests/test_xtream_provider.cpp \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_xtream_provider"
	python3 addons/iptv/tests/test_xtream_fixture.py "$(BUILD_DIR)/addons/test_xtream_provider"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I core/sqlite/include -I core/addons/include \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		core/addons/tests/test_iptv_catalog_repository.cpp \
		-lsqlite3 -o "$(BUILD_DIR)/addons/test_iptv_catalog_repository"
	"$(BUILD_DIR)/addons/test_iptv_catalog_repository"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/tests/test_m3u_private_locators.cpp \
		-o "$(BUILD_DIR)/addons/test_m3u_private_locators"
	"$(BUILD_DIR)/addons/test_m3u_private_locators"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include \
		$$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/M3uHttpSource.cpp \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/src/M3uPersistentCatalog.cpp \
		addons/iptv/tests/test_m3u_persistent_catalog.cpp -lsqlite3 \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_m3u_persistent_catalog"
	python3 addons/iptv/tests/test_m3u_http_fixture.py "$(BUILD_DIR)/addons/test_m3u_persistent_catalog" --persistent
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include \
		$$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/M3uHttpSource.cpp \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/src/M3uPersistentCatalog.cpp addons/iptv/src/M3uSourceRuntime.cpp -I core/agent/include addons/iptv/src/XtreamProvider.cpp \
		addons/iptv/tests/test_m3u_source_runtime.cpp -lsqlite3 \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_m3u_source_runtime"
	python3 addons/iptv/tests/test_m3u_http_fixture.py "$(BUILD_DIR)/addons/test_m3u_source_runtime" --configured
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include -I core/agent/include -I api/rest/include \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		addons/iptv/tests/test_iptv_browse_api.cpp -lsqlite3 \
		-o "$(BUILD_DIR)/addons/test_iptv_browse_api"
	"$(BUILD_DIR)/addons/test_iptv_browse_api"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -I addons/iptv/include -I core/agent/include \
		addons/iptv/tests/test_iptv_source_mutation.cpp -o "$(BUILD_DIR)/addons/test_iptv_source_mutation"
	"$(BUILD_DIR)/addons/test_iptv_source_mutation"
	node web/frontend/tests/test_iptv_public_v1_client.js
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include -I core/operations/include -I core/daemon/include \
		$$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		core/operations/src/MutationOperation.cpp core/operations/src/MutationOperationIdentity.cpp core/operations/src/MutationOperationRepository.cpp \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/M3uHttpSource.cpp \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/src/M3uPersistentCatalog.cpp addons/iptv/src/M3uSourceRuntime.cpp -I core/agent/include addons/iptv/src/XtreamProvider.cpp \
		-I core/media/include core/media/src/MediaProcessRunner.cpp core/daemon/src/IptvRefreshOperationRuntime.cpp addons/iptv/tests/test_iptv_refresh_operations.cpp -lsqlite3 -lcrypto \
		$$($(PKG_CONFIG) --libs libcurl) -o "$(BUILD_DIR)/addons/test_iptv_refresh_operations"
	"$(BUILD_DIR)/addons/test_iptv_refresh_operations"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I addons/iptv/include -I core/sqlite/include -I core/addons/include -I core/agent/include $$($(PKG_CONFIG) --cflags libcurl) \
		core/sqlite/src/Database.cpp core/addons/src/IptvCatalogRepository.cpp \
		addons/iptv/src/M3uCatalog.cpp addons/iptv/src/M3uSourceCatalog.cpp addons/iptv/src/M3uHttpSource.cpp \
		addons/iptv/src/M3uPrivateLocators.cpp addons/iptv/src/M3uPersistentCatalog.cpp addons/iptv/src/M3uSourceRuntime.cpp \
		addons/iptv/src/XtreamProvider.cpp addons/iptv/src/IptvLiveHttpInput.cpp addons/iptv/src/IptvNativeRelay.cpp \
		addons/iptv/src/IptvNativeImport.cpp addons/iptv/tests/test_native_import.cpp \
		-lsqlite3 $$($(PKG_CONFIG) --libs libcurl) -lcrypto -o "$(BUILD_DIR)/addons/test_native_import"
	python3 addons/iptv/tests/test_native_vdr.py "$(BUILD_DIR)/addons/test_native_import"
	python3 -B addons/iptv/tests/test_extepg.py
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -I core/daemon/include -I core/media/include -I core/agent/include -I addons/iptv/include -I core/addons/include -I core/operations/include -I core/sqlite/include \
		core/media/src/MediaProcessRunner.cpp addons/iptv/tests/test_dvb_guide_worker.cpp -lcrypto -o "$(BUILD_DIR)/addons/test_dvb_guide_worker"
	"$(BUILD_DIR)/addons/test_dvb_guide_worker"
	$(CXX) $(CXXFLAGS) -Werror addons/iptv/tests/test_dvb_guide_http_request.cpp -o "$(BUILD_DIR)/addons/test_dvb_guide_http_request"
	"$(BUILD_DIR)/addons/test_dvb_guide_http_request"
	DVB_GUIDE_WORKER_TEST="$(abspath $(BUILD_DIR)/addons/test_dvb_guide_worker)" python3 -B addons/iptv/tests/test_epgd_publication.py
	python3 -B addons/iptv/tests/test_mld_channelmap_owner.py
	python3 -B addons/iptv/tests/test_check_recording.py
	node --check web/frontend/modules/iptv.js
	node web/frontend/tests/test_iptv_mount.js

# Narrow privileged delete/marker helper (systemd socket activated).
MEDIA_FILEOP_SRC = addons/media-tools/src/media_fileop_main.cpp \
	addons/media-tools/src/MediaImportDecisionMarker.cpp
MEDIA_FILEOP_INC = -I addons/media-tools/include -I core/agent/include \
	-I core/addons/include -I core/security/include -I core/vdr/include

.PHONY: addon-media-fileop test-addon-media-fileop
addon-media-fileop:
	mkdir -p "$(BUILD_DIR)/addons"
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread -DVDR_SUITE_FILEOP_SERVER \
		$(MEDIA_FILEOP_INC) $(MEDIA_FILEOP_SRC) -lcrypto \
		-o "$(BUILD_DIR)/addons/vdr-suite-media-fileop"

test-addon-media-fileop: addon-media-fileop
	$(CXX) -std=c++17 -Wall -Wextra -Werror -pthread \
		-DVDR_SUITE_FILEOP_SOCKET='"/run/vdr-suite-fileop-test.sock"' \
		$(MEDIA_FILEOP_INC) addons/media-tools/src/MediaImportDecisionMarker.cpp \
		addons/media-tools/tests/test_media_fileop.cpp -lcrypto \
		-o "$(BUILD_DIR)/addons/test_media_fileop"
	"$(BUILD_DIR)/addons/test_media_fileop" "$(BUILD_DIR)/addons/vdr-suite-media-fileop"

# Shared package staging for Debian and MLD.
.PHONY: install-addon-media-fileop
install-addon-media-fileop:
	install -D -m 0755 "$(BUILD_DIR)/addons/vdr-suite-media-fileop" "$(DESTDIR)/usr/libexec/vdr-suite/vdr-suite-media-fileop"
	install -D -m 0644 packaging/systemd/vdr-suite-media-fileop.socket "$(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-media-fileop.socket"
	install -D -m 0644 packaging/systemd/vdr-suite-media-fileop@.service "$(DESTDIR)$(SYSTEMDUNITDIR)/vdr-suite-media-fileop@.service"
