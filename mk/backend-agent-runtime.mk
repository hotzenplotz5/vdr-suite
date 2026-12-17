.PHONY: backend-agent backend-agent-enrollment backend-agent-admin backend-agent-command-admin

backend-agent:
	$(BUILD_CXX) $(CXXFLAGS) \
		$(AGENT_CLIENT_SRC) \
		$(AGENT_OSD_OBSERVATION_SRC) \
		$(AGENT_CHANNEL_DOMAIN_SRC) \
		$(AGENT_COMMAND_DOMAIN_SRC) \
		$(AGENT_LOCAL_CONTROL_TRANSPORT_SRC) \
		$(AGENT_SVDRP_TRANSPORT_STANDALONE_SRC) \
		$(AGENT_NATIVE_TIMER_CREATE_TRANSPORT_SRC) \
		$(AGENT_NATIVE_TIMER_DELETE_TRANSPORT_SRC) \
		$(AGENT_NATIVE_TIMER_MODIFY_TRANSPORT_SRC) \
		$(AGENT_RECORDING_MARKS_MODIFY_TRANSPORT_SRC) \
		$(AGENT_RECORDING_CUT_TRANSPORT_SRC) \
		core/addons/src/AddonRootApproval.cpp \
		core/addons/src/AddonPinnedHandler.cpp \
		core/addons/src/AddonInstallSnapshot.cpp \
		addons/media-tools/src/MediaImport.cpp \
		addons/media-tools/src/LocalMediaImportInventory.cpp \
		addons/media-tools/src/PinnedMediaImportAgentExecutor.cpp \
		addons/media-tools/src/MediaImportDecisionMarker.cpp \
		core/agent/src/BackendAgentMediaImportAuthorization.cpp \
		core/agent/src/BackendAgentMediaImportRuntime.cpp \
		addons/media-tools/src/MediaShrink.cpp \
		addons/media-tools/src/LocalMediaShrinkReviewStore.cpp \
		addons/media-tools/src/LocalMediaShrinkAgentExecutor.cpp \
		core/agent/src/BackendAgentMediaShrinkAuthorization.cpp \
		apps/agent/main.cpp \
		$(LDFLAGS) $(shell pkg-config --libs libcurl) -lcrypto \
		-o $(BUILD_DIR)/vdr-suite-backend-agent

backend-agent-enrollment:
	$(BUILD_CXX) $(CXXFLAGS) \
		$(SQLITE_SRC) \
		core/security/src/AccountabilityEventRepository.cpp \
		core/security/src/CredentialVerifierRepository.cpp \
		core/security/src/SecurityIdentityRepository.cpp \
		core/security/src/SecurityIdentityProvisioningRepository.cpp \
		core/vdr/src/VdrConfig.cpp \
		core/vdr/src/BackendRegistry.cpp \
		core/vdr/src/BackendRegistryService.cpp \
		$(sort $(AGENT_CONTROL_PLANE_DOMAIN_SRC) $(filter-out core/agent/src/BackendAgentOsdObservation.cpp,$(AGENT_CLIENT_SRC))) \
		apps/tools/backend_agent_enrollment_create.cpp \
		$(LDFLAGS) \
		-o $(BUILD_DIR)/vdr-suite-backend-agent-enroll

backend-agent-admin:
	$(BUILD_CXX) $(CXXFLAGS) \
		$(SQLITE_SRC) \
		core/security/src/AccountabilityEventRepository.cpp \
		core/security/src/CredentialVerifierRepository.cpp \
		core/security/src/SecurityIdentityRepository.cpp \
		core/security/src/SecurityIdentityProvisioningRepository.cpp \
		core/vdr/src/VdrConfig.cpp \
		core/vdr/src/BackendRegistry.cpp \
		core/vdr/src/BackendRegistryService.cpp \
		$(AGENT_CONTROL_PLANE_DOMAIN_SRC) \
		apps/tools/backend_agent_admin.cpp \
		$(LDFLAGS) \
		-o $(BUILD_DIR)/vdr-suite-backend-agent-admin

backend-agent-command-admin:
	$(BUILD_CXX) $(CXXFLAGS) \
		$(SQLITE_SRC) \
		core/security/src/AccountabilityEventRepository.cpp \
		core/security/src/CredentialVerifierRepository.cpp \
		core/security/src/SecurityIdentityRepository.cpp \
		core/security/src/SecurityIdentityProvisioningRepository.cpp \
		core/vdr/src/VdrConfig.cpp \
		core/vdr/src/BackendRegistry.cpp \
		core/vdr/src/BackendRegistryService.cpp \
		$(AGENT_CONTROL_PLANE_DOMAIN_SRC) \
		core/operations/src/MutationOperation.cpp \
		core/operations/src/MutationOperationRepository.cpp \
		core/addons/media-tools/src/MediaShrinkReviewRepository.cpp \
		apps/tools/backend_agent_command_admin.cpp \
		$(LDFLAGS) \
		-o $(BUILD_DIR)/vdr-suite-backend-agent-command-admin
