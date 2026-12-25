enable_testing()
include(FetchContent)
#URL pinned in cmake / DependencyVersions.cmake(included by the top - level CMakeLists) so the
#CI build / _deps cache key tracks the pin and nothing else.
FetchContent_Declare(
  googletest
  URL ${SYNTH_GOOGLETEST_URL} URL_HASH SHA256=${SYNTH_GOOGLETEST_URL_HASH}
)
#For Windows : Prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)
add_executable(Tests
    TestMain.cpp
    WindowsCrashReportTests.cpp
    UI/Layout/LayoutUtilTests.cpp
    UI/Layout/LayoutUtilDisplacementTests.cpp
    UI/Layout/LayoutUtilOutputDockTests.cpp
    UI/Layout/HierarchicalArrangeTests.cpp
    UI/Graph/AutoArrangeTests.cpp
    UI/Graph/AutoArrangeMacroTests.cpp
    UI/Graph/CanvasFrame/CanvasFrameTests.cpp
    UI/Graph/CanvasFrame/CanvasEdgeDragTests.cpp
    UI/Graph/MacroHullGlideTests.cpp
    UI/Graph/CableRetractTests.cpp
    UI/Graph/OutputDockTests.cpp
    Modules/OscillatorTests.cpp
    Modules/CardLayoutTests.cpp
    Modules/FilterTests.cpp
    Modules/LadderCoefficientSetterTests.cpp
    Modules/FilterKeyTrackTests.cpp
    Modules/CardViewStateTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModulePanLawTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleOscillatorTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleFilterTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleSplitBlockTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleVCATests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleDefaultPresetTests.cpp
    Modules/StereoVoiceModule/StereoVoiceModuleDeclarationTests.cpp
    Modules/NoiseModuleTests.cpp
    Modules/MathModuleTests.cpp
    Modules/MacroControlModuleTests.cpp
    Modules/SamplerModuleTests.cpp
    Modules/DrumKit/DrumKitModuleTests.cpp
    Modules/DrumKit/DrumKitRecordedTests.cpp
    Modules/DrumKit/DrumKitPadsTests.cpp
    Modules/DrumKit/DrumKitGroupCableTests.cpp
    Modules/DrumKit/DrumKitMigrationTests.cpp
    Modules/NameCaseSweepTests.cpp
    Modules/Pluck/PluckModuleTests.cpp
    Modules/Mallet/MalletModuleTests.cpp
    SoundPacks/SoundPackIndexTests.cpp
    SoundPacks/CoreSoundsTests.cpp
    SoundPacks/StarterPackTests.cpp
    SoundPacks/CoreSoundLevelTests.cpp
    SoundPacks/SoundPackInstallerTests.cpp
    SoundPacks/SoundPackSourceListTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModulePortsTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleOutputTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleCVTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleImportTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleStateTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleWarpTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleStereoTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleVoiceTests.cpp
    Modules/WavetableOscillatorModule/WavetableOscillatorModuleTableLevelTests.cpp
    UI/ModuleViews/WavetableDisplayTests.cpp
    Modules/ADSR/ADSRStageTests.cpp
    Modules/ADSR/ADSRGateTests.cpp
    Modules/ADSR/ADSRPolyTests.cpp
    Modules/ADSR/ADSRThresholdTests.cpp
    Modules/ADSR/ADSRClickDiagnosticsTests.cpp
    Modules/ADSR/ADSRReadoutFormattingTests.cpp
    Modules/ADSR/ADSRTempoSyncTests.cpp
    Modules/ADSR/ADSRCVTests.cpp
    Modules/ADSR/ADSRVelocityTests.cpp
    Modules/ADSR/ADSRVelocityRenderTests.cpp
    Modules/Envelope/EnvelopeGeneratorTests.cpp
    Modules/Envelope/TempoDivisionTests.cpp
    Modules/EnvelopeFollowerModuleTests.cpp
    Modules/ModTargetListTests.cpp
    Modules/ModuleBaseTests.cpp
    Modules/ModulationTargetBindingTests.cpp
    Engine/VisualBufferTests.cpp
    Engine/ConnectionIndexTests.cpp
    Engine/GraphSnapshotCacheTests.cpp
    App/UndoSnapshotSizeTests.cpp
    Modules/AntiClickTests.cpp
    Timeline/AutomationZipperTests.cpp
    Modules/MidiKeyboardModuleTests.cpp
    Modules/VCAModuleTests.cpp
    Modules/LFOModuleTests.cpp
    Modules/Lfo/LfoCustomWaveTests.cpp
    Modules/Lfo/LFOModuleCustomShapeTests.cpp
    Modules/Lfo/LfoShapeMorphTests.cpp
    Modules/Lfo/LFOModulePhaseFadeInTests.cpp
    Modules/Lfo/LFOSyncPhaseLockTests.cpp
    Modules/SampleHoldModuleTests.cpp
    Modules/SchmittTriggerTests.cpp
    Modules/ComparatorModuleTests.cpp
    Engine/TransportServiceTests.cpp
    Engine/TransportDocTests.cpp
    Engine/ViewDocTests.cpp
    Timeline/TimelineDoc/TimelineDocCoreTests.cpp
    Timeline/TimelineDoc/TimelineDocTracksTests.cpp
    Timeline/TimelineDoc/TimelineDocClipsTests.cpp
    Timeline/TimelineDoc/TimelineDocNotesTests.cpp
    Timeline/TimelineDoc/TimelineDocLinkedClipsTests.cpp
    Timeline/TimelineDoc/TimelineDocAutomationTests.cpp
    Timeline/TimelineDoc/TimelineDocLaneRetargetTests.cpp
    Timeline/TimelineDoc/TimelineDocLaneOrderTests.cpp
    Timeline/TimelineDoc/TimelineDocSerializationTests.cpp
    Timeline/TimelineDoc/TimelineDocMarkersTests.cpp
    Timeline/TimelineDoc/TimelineDocRangesTests.cpp
    Timeline/TimelineDoc/TimelineDocAudioLeftTrimTests.cpp
    Timeline/TimelineDoc/ClipStretchOriginTests.cpp
    Timeline/TimelineDoc/ClipLiveWarpTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingNotesTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingQuantiseTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingSplitJoinTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingSerializationTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingToolsTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingDragTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingContextTests.cpp
    Timeline/TimelineClipEditing/TimelineClipEditingGridHierarchyTests.cpp
    Timeline/TimelineSnapshotTests.cpp
    Timeline/AutomationKernelTests.cpp
    Timeline/TrackOwnershipTests.cpp
    Timeline/TrackRemovalSetTests.cpp
    Timeline/UniqueTrackNameTests.cpp
    Timeline/AutomationApplierTests.cpp
    Timeline/AutomationRecordTests.cpp
    Timeline/AutomationSlicingTests.cpp
    Timeline/TimelineUndoTests.cpp
    Timeline/TimelineReconciliationTests.cpp
    Timeline/TimelineValidatorTests.cpp
    Timeline/TimelineOpsTests.cpp
    Timeline/TimelineOpsFixtureTests.cpp
    Timeline/TimelineOpsInstrumentTrackTests.cpp
    Timeline/TimelineOpsTempoMarkerTests.cpp
    Timeline/ArrangementContextTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceEmissionTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceHeldNoteTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceMuteSoloTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceSamplerVoiceCountTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceBindingTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceEngineTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceAuditionTests.cpp
    Timeline/TimelineMidiSource/TimelineMidiSourceRestartTests.cpp
    Timeline/MidiClipFileTests.cpp
    Timeline/MidiClipFileArrangementTests.cpp
    Timeline/PeaksFileTests.cpp
    Timeline/RecordTapTests.cpp
    Mixer/ChannelStripTests.cpp
    Mixer/MixerPanLawTests.cpp
    Mixer/MixerSoloTests.cpp
    Mixer/SidechainKeyGraphTests.cpp
    Mixer/ProjectLoadStripGainTests.cpp
    Project/ProjectLoadReverbMixTests.cpp
    Mixer/ChannelStripOutputCollapseProjectTests.cpp
    Mixer/ChannelFlow/ChannelFlowTests.cpp
    Mixer/MasterDualIOTests.cpp
    Mixer/MasterSafetyLimiterTests.cpp
    Mixer/ChannelFlow/ChannelFlowInstrumentTests.cpp
    Mixer/ChannelFlow/ChannelFlowNoiseTrackTests.cpp
    Mixer/ChannelFlow/ChannelFlowVcaSignalPathTests.cpp
    Mixer/ChannelFlow/PolyVoiceGraphTests.cpp
    Mixer/ChannelFlow/ChannelFlowTimelineOpsHostTests.cpp
    Mixer/ChannelFlow/ChannelFlowCoreSoundsTests.cpp
    Mixer/ChannelFlow/ChannelFlowProjectEditTests.cpp
    Mixer/ChannelFlow/ChannelFlowProjectEditPlacementTests.cpp
    Mixer/ChannelFlow/ChannelFlowDualIOPreferenceTests.cpp
    Mixer/ChannelFlow/ChannelFlowPluginInstrumentTests.cpp
    Mixer/ChannelFlow/ChannelFlowAutoChannelTests.cpp
    Mixer/ChannelFlow/ChannelFlowCreateChannelsTests.cpp
    Mixer/ChannelFlow/ChannelFlowMakeChannelCoreTests.cpp
    Mixer/ChannelFlow/ChannelFlowMakeChannelAppTests.cpp
    Mixer/ChannelFlow/ChannelFlowMacroOutputPortTests.cpp
    Mixer/ChannelFlow/ChannelFlowTrackChannelLinkCoreTests.cpp
    Mixer/ChannelFlow/ChannelFlowTrackChannelLinkMapTests.cpp
    Mixer/ChannelFlow/ChannelFlowTrackChannelLinkTests.cpp
    Mixer/TrackPreset/TrackPresetTests.cpp
    Mixer/TrackPreset/TrackPresetCaptureTests.cpp
    Mixer/TrackPreset/TrackPresetDefaultsTests.cpp
    Mixer/TrackPreset/TrackPresetMenuTests.cpp
    Mixer/TrackPreset/TrackPresetBusTests.cpp
    Mixer/MixerModel/MixerModelColumnTests.cpp
    Mixer/MixerModel/MixerModelColumnColourTests.cpp
    Mixer/MixerModel/MixerModelInsertTests.cpp
    Mixer/MixerModel/MixerModelSpliceAcrossTests.cpp
    Mixer/MixerModel/MixerModelSplitInsertTests.cpp
    Mixer/MixerModel/MixerModelBusColumnTests.cpp
    Mixer/MixerModel/MixerGraphIndexTests.cpp
    Mixer/Sends/MixerSendLevelTests.cpp
    Mixer/Sends/MixerSendBypassTests.cpp
    Mixer/Sends/MixerSendFlowTests.cpp
    Mixer/Sends/BusInsertsProcessSendsTests.cpp
    Mixer/Sends/MixerBusSoloTests.cpp
    Mixer/Sends/MixerSendLatencyTests.cpp
    Mixer/Sends/MixerSendAutomationLaneTests.cpp
    Mixer/Sends/MixerSendAutomationPlaybackTests.cpp
    Mixer/Sends/MixerSendReorderTests.cpp
    Mixer/Sends/MixerSendReorderLaneTests.cpp
    Mixer/Sends/MixerSendReorderMidiLearnTests.cpp
    Mixer/Sends/MixerKeySendTests.cpp
    Mixer/Sends/MixerKeySendDuckingTests.cpp
    Engine/LatencyAlignmentTests.cpp
    Timeline/AudioClipPlaybackTests.cpp Timeline/AudioClipEdgeDeclickTests.cpp
    Plugin/PluginCardLayoutStoreTests.cpp
    Plugin/ModuleCardLayoutStoreTests.cpp
    Plugin/PluginScan/PluginScanLifecycleTests.cpp
    Plugin/PluginScan/PluginScanCrashTimeoutTests.cpp
    Plugin/PluginScan/PluginScanCrashGuardTests.cpp
    Plugin/PluginScan/PluginScanBackendTests.cpp
    Plugin/PluginScan/PluginScanChildProcessTests.cpp
    Plugin/PluginScan/PluginScanLibraryTests.cpp
    Plugin/PluginScan/PluginScanPersistenceTests.cpp
    Plugin/PluginScan/PluginScanChildEnvironmentTests.cpp
    AI/AIStateMapper/AIStateMapperSnapshotsTests.cpp
    AI/CardLayoutTrustTests.cpp
    AI/LfoCurveTrustTests.cpp
    AI/FilterCustomShapesTrustTests.cpp
    AI/LfoCustomShapesTrustTests.cpp
    UI/Graph/CardBody/ModuleCardLayoutResolverTests.cpp
    AI/AIStateMapper/AIStateMapperSchemaTests.cpp
    AI/AIStateMapper/AIStateMapperCatalogTests.cpp
    AI/AIStateMapper/AIStateMapperValidationTests.cpp
    AI/AIStateMapper/AIStateMapperDestParamTests.cpp
    AI/AIStateMapper/AIStateMapperModulationEntriesTests.cpp
    AI/AIStateMapper/AIStateMapperIdScopeTests.cpp
    AI/AIStateMapper/AIStateMapperAutoConnectTests.cpp
    AI/AIStateMapper/AIStateMapperMidiWiringTests.cpp
    AI/AIStateMapper/AIStateMapperPatchFormatTests.cpp
    AI/AIPatchValidationTests.cpp
    AI/AIPatchRetryTests.cpp
    AI/AIPatchFixtureReplayTests.cpp
    AI/RequestBudgetTests.cpp
    AI/PatchEvalTests.cpp
    AI/SoundShapeChecksTests.cpp
    AI/PatchDiffTests.cpp
    AI/AIProviderRegistryTests.cpp
    AI/OllamaProvider/OllamaProviderRequestTests.cpp
    AI/OllamaProvider/OllamaProviderLifecycleTests.cpp
    AI/OllamaProvider/OllamaProviderErrorMappingTests.cpp
    AI/OllamaProvider/OllamaProviderCancellationTests.cpp
    AI/OllamaProvider/OllamaProviderStreamingTests.cpp
    AI/RemoteProvider/RemoteProviderRequestShapeTests.cpp
    AI/RemoteProvider/RemoteProviderResponseHandlingTests.cpp
    AI/RemoteProvider/RemoteProviderTransportTests.cpp
    AI/RawHeaderParserTests.cpp
    AI/WinHttpTransportTests.cpp
    AI/RemoteProvider/RemoteProviderCapabilityTests.cpp
    AI/RemoteProvider/RemoteProviderSongRouteTests.cpp
    AI/ChatTranscriptTests.cpp
    AI/SongSteps/SongStepsProtocolTests.cpp
    AI/SongSteps/SongDetailsTextTests.cpp
    AI/SongSteps/SongStepsServiceTests.cpp
    AI/SongSteps/SongStepsLiveTests.cpp
    Account/AuthClient/AuthClientDeviceAuthTests.cpp
    Account/AuthClient/AuthClientAccountTests.cpp
    Account/AuthClient/AuthClientConversationsTests.cpp
    Account/AuthClient/AuthClientFeedbackTests.cpp
    Account/AuthClient/AuthClientExitSurveyTests.cpp
    Account/AccountServiceTests.cpp
    Account/AccountServiceRefreshTests.cpp
    Account/DeviceIdStoreTests.cpp
    Telemetry/TelemetryIdStoreTests.cpp
    Telemetry/TelemetryJsonTests.cpp
    Telemetry/TelemetryRecorderTests.cpp
    Telemetry/TelemetrySenderTests.cpp
    Telemetry/TelemetryWiringTests.cpp
    AI/PatchFeedbackStoreTests.cpp
    Account/GeneralFeedbackStoreTests.cpp
    AI/LocalHistoryStoreTests.cpp
    App/ManyTracksProfileTests.cpp
    App/MacroEditProfileTests.cpp
    App/EditRefreshWorkTests.cpp
    App/ScaleHangTests.cpp
    App/ScaleHangMacroDropTests.cpp
    App/ModuleCpuProfileTests.cpp
    App/MainComponent/MainComponentStartupPanelsTests.cpp
    App/MainComponent/MainComponentLayoutTests.cpp
    App/MainComponent/MainComponentToastSurfaceTests.cpp
    App/MainComponent/MainComponentDocumentTests.cpp
    App/MainComponent/MainComponentTransportPersistTests.cpp
    App/MainComponent/MainComponentViewPersistTests.cpp
    App/MainComponent/MainComponentUnsavedGuardTests.cpp
    App/MainComponent/MainComponentFreshUndoTests.cpp
    App/MainComponent/MainComponentDuplicateTrackTests.cpp
    App/MainComponent/MainComponentDuplicateTrackMotionTests.cpp
    App/MainComponent/MainComponentTrackVoiceToggleTests.cpp
    App/MainComponent/MainComponentShowTrackModuleTests.cpp
    App/MainComponent/MainComponentProviderMiscTests.cpp
    App/MainComponent/MainComponentTeardownTests.cpp
    App/MainComponent/MainComponentMidiRemoteStartupTests.cpp
    App/MainComponent/MainComponentCommandTableTests.cpp
    App/MainComponent/MainComponentModuleKeysTests.cpp
    App/MainComponent/MainComponentCollectArchiveTests.cpp
    App/MainComponent/MeterColourStopsSettingsIntegrationTests.cpp
    App/MainComponent/KnobStyleSettingsIntegrationTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintLayoutTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintTextTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintOverlayTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintMainWindowTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintModifierTests.cpp
    UI/Chrome/ShortcutHint/ShortcutHintShiftTests.cpp
    UI/Graph/GraphEditor/GraphEditorTests.cpp
    UI/Graph/GraphEditor/GraphEditorModDropHintTests.cpp
    UI/Graph/GraphEditor/GraphEditorKnobAnchorTests.cpp
    UI/Graph/GraphEditor/GraphEditorModHoverTests.cpp
    UI/Graph/GraphEditor/GraphEditorCablePaintOrderTests.cpp
    UI/Graph/GraphEditor/GraphEditorPaintWorkTests.cpp
    UI/Graph/GraphEditor/GraphEditorCanvasTickTests.cpp
    UI/Graph/CanvasLayer/CableFlowDotsTests.cpp
    UI/Graph/GraphEditor/GraphEditorLayoutTests.cpp
    UI/Graph/GraphEditor/GraphEditorPolyLinkTests.cpp
    UI/Graph/GraphEditor/GraphEditorPolyOutputTests.cpp
    UI/Graph/GraphEditor/GraphEditorPolyChainTests.cpp
    UI/Graph/GraphEditor/GraphEditorCableChipLayoutTests.cpp
    UI/Graph/GraphEditor/GraphEditorPolyBadgeTooltipTests.cpp
    UI/Graph/GraphEditor/GraphEditorDualIOTests.cpp
    UI/Graph/GraphEditor/GraphEditorStripOutputDualIOTests.cpp
    UI/Graph/GraphEditor/GraphEditorStripInputDualIOTests.cpp
    UI/Graph/GraphEditor/GraphEditorDualIOFxRightLegTests.cpp
    UI/Graph/ModuleComponent/DualIOJackGlideTests.cpp UI/Graph/ModuleComponent/DualIOFollowsLeftTests.cpp Macros/MacroCardPortGlideTests.cpp
    UI/Graph/GraphEditor/GraphEditorIntegrationTests.cpp
    UI/Graph/GraphEditor/GraphEditorViewportTests.cpp
    UI/Graph/GraphEditor/GraphEditorMinimapSlideTests.cpp
    UI/Graph/GraphEditor/GraphEditorSmartConnectionTests.cpp
    UI/Graph/GraphEditor/GraphEditorSmartConnectionInsertTests.cpp
    UI/Graph/GraphEditor/GraphEditorSmartConnectionPreviewTests.cpp
    UI/Graph/GraphEditor/GraphEditorSmartConnectionMatrixTests.cpp
    UI/Graph/GraphEditor/GraphEditorSmartConnectionSideBySideTests.cpp
    UI/Graph/GraphEditor/GraphEditorNodeActionsTests.cpp
    UI/Graph/GraphEditor/GraphEditorModuleKeysTests.cpp
    UI/Graph/GraphEditor/GraphEditorDeleteHealTests.cpp
    UI/Graph/SmartConnectionEngine/SmartConnectionEngineTests.cpp
    UI/Graph/GraphDragDropController/GraphDragDropControllerTests.cpp
    UI/Layout/ZoomFrozenCachedImageTests.cpp
    UI/Layout/NonModalLabelTests.cpp
    UI/Layout/PianoKeyShapeTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentLayoutTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentPortsTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentCardViewTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentInteractionTests.cpp
    UI/Graph/ModuleComponent/ReplaceWithPickerTests.cpp
    UI/Graph/ModuleComponent/SamplerInstrumentCardTests.cpp
    UI/Graph/ModuleComponent/CardPopOutRoutesTests.cpp
    UI/Graph/ModuleComponent/SamplerMapAuditionTests.cpp
    UI/Graph/ModuleComponent/DrumKitCardTests.cpp
    UI/Graph/ModuleComponent/DrumKitPadsCardTests.cpp
    UI/Graph/ModuleComponent/SamplerPackOfferTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentAudioDropTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentMacroBankTests.cpp
    UI/Graph/CardMakeRoomTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentWavetableTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentPaintTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentEnvelopeCardTests.cpp
    UI/Graph/ModuleComponent/EnvelopeCardTempoSyncTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentLfoCardTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentFilterCurveViewTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentMorphShapesCardTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentLfoMorphCardTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentMidiLearnTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentAutomationMarkerTests.cpp
    UI/Layout/AutomatedMarkerTests.cpp
    UI/Mixer/MixerAutomationMarkerTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentKeyboardTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentReadoutTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentModTargetTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentKnobCoverageTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentLifecycleTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentModBandTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentModChipTests.cpp
    UI/Graph/ModuleComponent/ModuleComponentModAmountGestureTests.cpp
    UI/Graph/AutomationUiReflectionTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentHistoryTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentLargeHistoryTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentEditPlanTests.cpp
    UI/Assistant/AIChatComponent/AIChatAccessibilityTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentExportTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentFoldTests.cpp
    UI/Assistant/UsageWidgetTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentUpgradeTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentWaitingTests.cpp
    UI/Assistant/AIChatComponent/SongCardsTests.cpp
    UI/Assistant/AIChatComponent/SongPlanCardSoundsTests.cpp
    UI/Assistant/AIChatComponent/AIChatComponentSongTests.cpp
    UI/Assistant/EntitlementWatcherTests.cpp
    Modules/PolyMidiModuleTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceProviderConfigTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceHistoryTests.cpp
    AI/AIIntegrationService/AIIntegrationServicePatchApplyTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceSystemPromptTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceTimelineToolsTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceProjectEditTests.cpp
    AI/AIIntegrationService/AIIntegrationServiceProjectEditSkipTests.cpp
    AI/AIUndoTests.cpp
    UI/Graph/ModMatrixTests.cpp
    UI/Graph/ModMatrixMacroRoutingTests.cpp
    UI/Graph/ModMatrixTitleTests.cpp
    UI/Graph/ModMatrixKeyboardTests.cpp
    UI/Graph/ModMatrixPickerTests.cpp
    UI/Graph/ModMatrixSourcesTests.cpp
    FX/FXModule/FXModuleAttenuverterTests.cpp
    FX/FXModule/FXModuleBitcrusherTests.cpp
    FX/FXModule/FXModuleChorusTests.cpp
    FX/FXModule/FXModuleCompressorTests.cpp
    FX/FXModule/FXModuleCompressorKneeTests.cpp
    FX/FXModule/FXModuleSidechainKeyTests.cpp
    FX/FXModule/FXModuleDelayTests.cpp
    FX/FXModule/FXModuleDistortionTests.cpp
    FX/FXModule/FXModuleFlangerTests.cpp
    FX/FXModule/FXModuleLimiterTests.cpp
    FX/FXModule/FXModuleLimiterCeilingTests.cpp
    FX/FXModule/FXModulePhaserTests.cpp
    FX/FXModule/FXModulePortLabelsTests.cpp
    FX/FXModule/FXModuleCVJackTests.cpp
    FX/FXModule/FXModuleReverbTests.cpp
    FX/GateModuleTests.cpp
    FX/MultibandCompressor/MultibandCompressorModuleTests.cpp
    FX/PitchShifterModuleTests.cpp
    Modules/VoiceMixerModuleTests.cpp
    FX/BitcrusherModuleTests.cpp
    FX/RingModulatorModuleTests.cpp
    FX/RingModulatorGainTests.cpp
    Modules/EdgeCaseTests.cpp
    Engine/IntegrationTests.cpp
    Project/UndoRedo/UndoRedoIdentityPreservingTests.cpp
    Project/UndoRedo/UndoRedoBasicOpsTests.cpp
    Project/UndoRedo/UndoRedoScenarioTests.cpp
    Project/UndoRedo/UndoRedoEditSerialTests.cpp
    Project/UndoRedo/UndoRedoMidiRemoteTests.cpp
    Project/UndoRedo/UndoRedoCardTeardownTests.cpp
    App/E2EWorkflowTests.cpp
    App/E2EPluginCardWorkflowTests.cpp
    Modules/ExternalMidiModuleTests.cpp
    Project/PresetManagerTests.cpp
    Project/SettingsMigrationTests.cpp
    Modules/ModuleBypassTests.cpp
    Modules/VisualBufferOnMuteTests.cpp
    Modules/ModuleParamAudibleTests.cpp
    Modules/BypassTests.cpp
    Engine/VisualSignalFlowTests.cpp
    FX/DistortionSweepTests.cpp
    Modules/OscillatorCVModulationTests.cpp
    Modules/OscillatorUnisonDetuneCVAliasingTests.cpp
    UI/Settings/AIHostedServerTests.cpp
    UI/Settings/SettingsWindowTests.cpp
    UI/Settings/SettingsWindowEscapeFadeTests.cpp
    UI/Settings/SettingsWindowTabKeysTests.cpp
    UI/Settings/SettingsWindowReopenTests.cpp
    UI/Settings/SettingsWindowTabStripTests.cpp
    UI/Settings/SettingsWindowShortcutHintsTests.cpp
    UI/Settings/SoundPacksSettingsTabTests.cpp
    UI/Settings/ShortcutsSettingsTabTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabGraphBehaviourTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabTimelineBehaviourTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAutosaveTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabPatchSaveLocationTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabSectionTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabLifecycleTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabMixerPlacementTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabPanelDetachModeTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabInfoTooltipsTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabToolbarLabelsTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabSwitchTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabAnimationModeTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabMidiRemoteTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabUsageStatsTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabCategoryTests.cpp
    UI/Settings/FeedbackSettingsTabTests.cpp
    UI/Settings/AccountSettingsTabTests.cpp
    UI/Settings/AccountFlowPanelTests.cpp
    UI/Settings/LeavingSurveyPanelTests.cpp
    Engine/AudioRendering/AudioRenderingBasicTests.cpp
    Engine/AudioRendering/SilentSourceTransparentTests.cpp
    Engine/AudioRendering/AudioRenderingFXModuleTests.cpp
    Engine/AudioRendering/AudioRenderingModulationTests.cpp
    Engine/AudioRendering/AudioRenderingPresetTests.cpp
    Engine/AudioRendering/AudioRenderingSnapshotTests.cpp
    Engine/AudioRendering/AudioRenderingEnvelopeTests.cpp
    Engine/GainStaging/ModuleGainAuditTests.cpp
    Engine/GainStaging/MixAudibilityTests.cpp
    Engine/LogicalPortTests.cpp
    Engine/OutputLevelTests.cpp
    Modules/ModuleAdoptionTests.cpp
    Project/StateRoundTripTests.cpp
    UI/Graph/CableColourTests.cpp
    UI/Graph/CablePathDirectionTests.cpp
    Engine/AudioEngineModRoutingTests.cpp
    Engine/PerformanceTests.cpp
    UI/Theme/ThemeTests.cpp
    UI/Theme/ToggleFocusRingTests.cpp
    UI/Theme/ModuleCardTitleTests.cpp
    UI/Theme/ThemeMeterZoneTests.cpp
    UI/Theme/FaderRenderTests.cpp
    UI/Theme/UiTextWidthTests.cpp
    UI/Theme/MenuCornerTests.cpp
    UI/Theme/GlyphInkCentreTests.cpp
    UI/Theme/AlertIconBoundsTests.cpp
    UI/Theme/IconLibraryTests.cpp
    UI/Chrome/StatusBarTests.cpp
    UI/ModuleViews/FrequencyResponseTests.cpp
    UI/ModuleViews/EQCurveTests.cpp
    UI/ModuleViews/EQCurvePointEditingTests.cpp
    UI/ModuleViews/EqUndoGlideTests.cpp
    UI/ModuleViews/ModuleViewsKeyboardTests.cpp
    UI/ModuleViews/ScopeTests.cpp
    UI/ModuleViews/CurveEditor/CurveModelTests.cpp
    UI/ModuleViews/CurveEditor/CurveEditorInteractionTests.cpp
    UI/ModuleViews/CurveEditor/CurveEditorPaintTests.cpp
    UI/ModuleViews/CurveEditor/CurveEditorGridSnapTests.cpp
    UI/ModuleViews/ShapeEditor/ShapeEditorTests.cpp
    UI/ModuleViews/ShapeEditor/MorphMapTests.cpp
    UI/ModuleViews/ShapeEditor/MorphMapAnchorAreaTests.cpp
    UI/ModuleViews/ShapeEditor/PerNoteBarTests.cpp
    UI/ModuleViews/ShapeEditor/LfoShapesWindowTests.cpp
    UI/Layout/UIAnimationTests.cpp
    UI/Layout/FadeVisibilityTests.cpp
    UI/Layout/ReducedMotionTests.cpp
    UI/Layout/SplitButtonTests.cpp
    UI/Layout/ScrollTweenTests.cpp
    UI/Layout/PopupMotionTests.cpp
    UI/Layout/AppTooltipWindowTests.cpp
    UI/Layout/ExitEnterTimelineTests.cpp
    UI/Layout/ExitEnterList/ExitEnterListMotionTests.cpp
    UI/Layout/ExitEnterList/ExitEnterListFromSourceTests.cpp
    UI/Graph/GraphEditorOnboardingTests.cpp
    UI/Library/ModuleLibraryComponentTests.cpp
    UI/Library/ModuleLibraryCollapseTests.cpp
    UI/Library/ModuleLibraryCollapseAnimationTests.cpp
    UI/Library/ModuleLibraryScrollTests.cpp
    UI/Library/ModuleLibrarySearchTests.cpp
    UI/Library/ModuleLibraryHelpPopupTests.cpp
    UI/Library/ModuleLibraryKeyboardNavTests.cpp
    UI/Library/LibrarySidebarKeysTests.cpp
    UI/Library/ModuleLibraryAccessibilityTests.cpp
    UI/Graph/SelectionModelTests.cpp
    Project/SnippetManager/SnippetManagerExtractTests.cpp
    Project/SnippetManager/SnippetManagerPrepareInsertTests.cpp
    Project/SnippetManager/SnippetManagerMacroTests.cpp
    Project/SnippetManager/SnippetManagerPersistenceTests.cpp
    Project/SnippetManager/SnippetManagerCardLayoutTests.cpp
    UI/Graph/MultiSelectTests.cpp
    UI/Graph/ModuleStepOrderTests.cpp
    UI/Graph/CardNavigationTests.cpp
    Macros/MacroGroupController/MacroGroupControllerTests.cpp
    Macros/MacroOwnerIndexTests.cpp
    Macros/MacroPortRepairTests.cpp
    Macros/MacroContainer/MacroContainerTests.cpp
    Macros/MacroContainer/MacroContainerGeometryTests.cpp
    Macros/MacroContainer/MacroContainerInteractionTests.cpp
    Macros/MacroContainer/MacroHullDragTests.cpp
    Macros/MacroContainer/MacroDragMembershipTests.cpp
    Macros/MacroContainer/MacroDragTransferTests.cpp
    Macros/MacroContainer/MacroDragLiveRerouteTests.cpp
    Macros/MacroContainer/MacroCrossingAnimationTests.cpp
    Macros/MacroContainer/MacroNestedGeometryTests.cpp
    Macros/MacroContainer/MacroNestedCableTests.cpp
    Macros/MacroContainer/MacroNestedMembershipTests.cpp
    Macros/MacroContainer/MacroNestedGroupingTests.cpp
    Macros/MacroContainer/MacroNestedGroupingCommandTests.cpp
    Macros/MacroSetTests.cpp
    Macros/MacroSetHierarchyTests.cpp
    Macros/MacroPortModuleTests.cpp
    Macros/MacroPortConfigDialogTests.cpp
    Macros/MacroPortFlow/MacroPortFlowAddTests.cpp
    Macros/MacroPortFlow/MacroPortFlowEditTests.cpp
    Macros/MacroPortFlow/MacroPortFlowShapeChangeTests.cpp
    Macros/MacroPortFlow/MacroPortFlowCableDropTests.cpp
    Macros/MacroPortFlow/MacroPortFlowAutoCreateOnDragTests.cpp
    Macros/MacroPortFlow/MacroPortFlowModulationRemovalTests.cpp
    Macros/MacroPortFlow/MacroPortFlowShapeInferenceTests.cpp
    Macros/MacroPortRealMouseDragTests.cpp
    UI/Graph/DragStateResetTests.cpp
    UI/Graph/DragStateAsyncRebuildTests.cpp
    Macros/MacroAutoPort/MacroAutoPortCreationTests.cpp
    Macros/MacroAutoPort/MacroAutoPortUngroupTests.cpp
    Macros/MacroAutoPort/MacroAutoPortDeleteTests.cpp
    Macros/MacroAutoPort/MacroAutoPortNameTests.cpp
    Macros/MacroAutoPort/MacroAutoPortNestedTests.cpp
    Macros/MacroDropPlacementTests.cpp
    Macros/MacroLibraryDropTests.cpp
    Macros/MacroHullDisplacementTests.cpp
    Macros/MacroReplaceMemberTests.cpp
    Macros/MacroProjectLoadTests.cpp
    Macros/MacroPortCanvasEdgeTests.cpp
    Macros/MacroProjectReopenTests.cpp
    Macros/MacroCardPortButtonsTests.cpp
    Macros/MacroPortWidgetTests.cpp
    Macros/MacroPortZoomMergeTests.cpp
    Macros/MacroPortWidgetColourTests.cpp
    Macros/MacroPortSidebarTests.cpp
    Macros/MacroPortStripFadeTests.cpp
    Macros/MacroBypassMuteTests.cpp
    UI/Graph/ClipboardTests.cpp
    UI/Layout/PanelAnimationAndLoadingTests.cpp
    UI/PianoRoll/NoteSelectionModelTests.cpp
    UI/PianoRoll/NoteHitTestMarqueeTests.cpp
    UI/PianoRoll/PianoRollComponentTests.cpp
    UI/PianoRoll/PianoRollEditToolsTests.cpp
    UI/PianoRoll/PianoRollClipboardTests.cpp
    UI/PianoRoll/PianoRollArrowKeyTests.cpp
    UI/PianoRoll/PianoRollShortcutsTests.cpp
    UI/PianoRoll/PianoRollZoomTests.cpp
    UI/PianoRoll/PianoRollPaintingTests.cpp
    UI/PianoRoll/PianoRollScaleAssistTests.cpp
    UI/PianoRoll/PianoRollHeaderChipsTests.cpp
    UI/PianoRoll/PianoRollAuditionTests.cpp
    UI/PianoRoll/PianoRollMouseTests.cpp
    UI/PianoRoll/PianoRollCopyDragTests.cpp
    UI/PianoRoll/PianoRollVelocityLaneTests.cpp
    UI/PianoRoll/PianoRollVelocityToolbarTests.cpp
    UI/PianoRoll/PianoRollVelocityStripPolishTests.cpp
    UI/PianoRoll/VelocityLaneMathTests.cpp
    UI/PianoRoll/PianoRollVelocitySlideTests.cpp
    Music/MusicalScaleTests.cpp
    Music/MusicalScaleChordTests.cpp
    Music/NoteNamesTests.cpp
    UI/PianoRoll/NoteColourTests.cpp
    Modules/ModuleMidiFlagsTests.cpp
    App/FocusArbitration/FocusArbitrationClipboardTests.cpp
    App/FocusArbitration/FocusArbitrationAutomationLaneTests.cpp
    App/FocusArbitration/FocusArbitrationSelectionTests.cpp
    App/FocusArbitration/FocusArbitrationSelectionStepTests.cpp
    App/FocusArbitration/FocusArbitrationPlaybackDeleteTests.cpp
    App/FocusArbitration/FocusArbitrationZoomGridTests.cpp
    App/FocusArbitration/FocusArbitrationShiftedKeysTests.cpp
    App/FocusArbitration/FocusArbitrationMixerSurfaceTests.cpp
    UI/Layout/FocusRegionTests.cpp
    UI/Layout/ArrowKeyNavigationTests.cpp
    UI/Layout/NoteLengthMenu/NoteLengthMenuTests.cpp
    UI/Timeline/TimelinePanel/TimelineSnapNoteValueTests.cpp
    UI/Graph/CardBody/NoteLengthChoiceTests.cpp
    UI/Layout/DisclosureChevronTests.cpp
    UI/Layout/FoldAllButtonTests.cpp
    UI/Layout/IconButtonTests.cpp
    UI/Layout/SnapToggleButtonTests.cpp
    UI/Layout/ButtonStateEaseTests.cpp
    UI/Layout/TabSwitchKeysTests.cpp
    UI/Layout/TabStripKeysTests.cpp
    UI/Layout/TextFieldKeysTests.cpp
    UI/Layout/TooltipBoundsTests.cpp
    UI/Layout/ListBoxFocusRingTests.cpp
    UI/Mixer/MixerPanelComponentTests.cpp
    UI/Mixer/MixerPanelColumnDragTests.cpp
    UI/Mixer/MixerSourcesBadgeTests.cpp
    UI/Mixer/MixerColourDotTests.cpp
    UI/Mixer/MixerRowBypassTests.cpp
    UI/Mixer/MixerZonesKeyboardTests.cpp
    UI/Mixer/MixerZonesTests.cpp
    UI/Mixer/MixerZonesVisibilityTests.cpp
    UI/Layout/SidePane/SidePaneTests.cpp
    UI/Layout/SidePane/SidePaneShortcutTests.cpp
    Mixer/MixerViewDocTests.cpp
    UI/Mixer/MixerPanelUndoUnbindTests.cpp
    UI/Mixer/MixerPanelIncrementalRebuildTests.cpp
    UI/Mixer/MixerPanelColumnMotionTests.cpp
    UI/Mixer/MixerTrackDeleteStripTests.cpp
    UI/Timeline/TimelineTrackDeleteMacroTests.cpp
    UI/Timeline/TimelineTrackDeleteKeepMacroTests.cpp
    UI/Mixer/MixerFaderTests.cpp
    UI/Mixer/MixerFaderTaperTests.cpp
    UI/Mixer/MixerFaderDragTests.cpp
    UI/Mixer/MixerSendListTests.cpp
    UI/Mixer/MixerRowsMotionTests.cpp
    UI/Mixer/MixerSendListDragTests.cpp
    UI/Mixer/MixerSendListKeyTargetTests.cpp
    UI/Mixer/MixerSendListMacroPortTests.cpp
    UI/Layout/BottomDockComponentTests.cpp
    UI/Layout/BottomDockTabModelTests.cpp
    UI/Layout/BottomDockCanvasTabTests.cpp
    UI/Layout/BottomDockMainAreaTests.cpp
    UI/Layout/BottomDockMixerMainTests.cpp
    UI/Layout/BottomDockSwapIconTests.cpp
    UI/Layout/BottomDockDetachIconTests.cpp
    UI/Layout/BottomDockDetachedFocusTests.cpp
    UI/Layout/BottomDockTabMotionTests.cpp
    UI/Layout/BottomDockSwapKeysTests.cpp
    UI/Layout/BottomDockPositionalKeysTests.cpp
    UI/Layout/RenameKeyTests.cpp
    UI/Layout/BottomDockMainSuspendTests.cpp
    UI/Layout/BottomDockSwapMotionTests.cpp
    UI/Layout/BottomDockMainViewTests.cpp
    UI/Layout/BottomDockMixerMirrorTests.cpp
    UI/Layout/BottomDockResizeTests.cpp
    UI/Mixer/MixerOwnPanelResizeTests.cpp
    UI/Mixer/MixerOwnPanelSlideTests.cpp
    UI/Layout/PanelResizeHandleTests.cpp
    UI/MidiRemote/MidiRemotePanelTests.cpp
    UI/MidiRemote/MidiRemotePanelLiveActivityTests.cpp
    UI/MidiRemote/MidiRemotePreferencesTests.cpp
    UI/MidiRemote/MidiRemotePanelHostedTests.cpp
    UI/MidiRemote/ControllerSurfaceDetectTests.cpp
    UI/MidiRemote/MidiRemotePanelControllersTests.cpp
    UI/MidiRemote/MidiRemotePanelGroupDeleteTests.cpp
    UI/MidiRemote/AddControllerPopoverTests.cpp
    UI/MidiRemote/ControllersListTests.cpp
    UI/MidiRemote/MidiRemoteAccessibilityTests.cpp
    UI/MidiRemote/ControllerSurfaceTests.cpp
    UI/MidiRemote/ControllerSurfacePageStripTests.cpp
    UI/MidiRemote/MidiRemotePanelPagesTests.cpp
    UI/MidiRemote/MidiRemotePanelFocusBankTests.cpp
    UI/MidiRemote/ControllerSurfaceSelectionTests.cpp
    UI/MidiRemote/ControllerSurfaceGroupDragTests.cpp
    UI/MidiRemote/ControllerSurfaceMoveGlideTests.cpp
    UI/MidiRemote/ControllerSurfaceViewTests.cpp
    UI/MidiRemote/MidiRemotePanelMoveTests.cpp
    UI/MidiRemote/ControlInspectorTests.cpp
    UI/MidiRemote/PickTargetOverlayTests.cpp
    UI/MidiRemote/ActionPickerTests.cpp
    UI/MidiRemote/OrphanControllerTests.cpp
    UI/MidiRemote/MidiRemotePanelAssignTests.cpp
    UI/MidiRemote/MidiRemoteUndoRoutingTests.cpp
    UI/MidiRemote/MidiRemoteFadeTests.cpp
    UI/Mixer/MixerDockMeterGatingTests.cpp
    UI/Mixer/MixerEqThumbnailTests.cpp
    UI/Mixer/MixerColumnComponentTests.cpp
    UI/Mixer/MixerSectionLayoutTests.cpp
    UI/Mixer/MixerSectionPanelTests.cpp
    UI/Mixer/MixerColumnComponentMeterTests.cpp
    UI/Mixer/MixerColumnMidiLearnTests.cpp
    UI/Mixer/MixerMasterColumnMidiLearnTests.cpp
    UI/Mixer/MixerMasterColumnPanLawTests.cpp
    UI/Mixer/MixerMeterScaleTests.cpp
    UI/Mixer/MeterColourStopsTests.cpp
    UI/Mixer/MeterColourStopsPersistenceTests.cpp
    UI/Mixer/MeterColourStopsLiveApplyTests.cpp
    UI/Settings/MeterColourStopsEditorTests.cpp
    UI/Settings/KnobStylePickerTests.cpp
    UI/Mixer/MixerMeterPaintTests.cpp
    UI/Mixer/MixerMeterBallisticsTests.cpp
    UI/Mixer/MixerMeterReadoutTests.cpp
    UI/Mixer/MixerInsertListTests.cpp
    UI/Mixer/MixerInsertListSplitTests.cpp
    UI/Mixer/MixerInsertListAddTests.cpp
    UI/Mixer/MixerInsertListAcrossTests.cpp
    UI/Mixer/MixerPlacementControllerTests.cpp
    UI/Mixer/MixerPlacementControllerRenderTests.cpp
    UI/Layout/DetachablePanelHost/DetachablePanelHostTests.cpp
    UI/Layout/DetachablePanelHost/DetachedPanelWindowTests.cpp
    UI/Layout/DetachablePanelHost/DetachedPanelWindowCloseKeysTests.cpp
    UI/Layout/DetachablePanelHost/DetachedPanelWindowLayoutTests.cpp
    UI/Layout/DetachablePanelHost/DockBackToolbarTests.cpp
    UI/Layout/DetachablePanelHost/DetachRedockStateTests.cpp
    UI/Mixer/MixerPanelKeyboardFocusTests.cpp
    UI/Mixer/MixerAccessibilityTests.cpp
    UI/Accessibility/AccessibilityCoverageTests.cpp
    UI/Accessibility/DialogKeyboardTests.cpp
    UI/Accessibility/TooltipRulesTests.cpp
    UI/Mixer/MixerFocusRegionTests.cpp
    UI/Graph/MinimapComponentTests.cpp
    Plugin/PluginProcessorTests.cpp
    Engine/AudioEngineTransportTests.cpp
    Engine/AudioInputTests.cpp
    Engine/AggregateDeviceNoClockTests.cpp
    Engine/DeviceStateInputsTests.cpp
    Modules/AudioInputModuleTests.cpp
    Engine/FeedbackGuardTests.cpp
    Engine/NonFiniteOutputGuardTests.cpp
    Engine/NormallingTests.cpp
    Engine/SamplerMidiWiringTests.cpp
    Engine/StereoDownMixTests.cpp
    Engine/OfflineTransportDriverTests.cpp
    Engine/BounceExporter/BounceExporterCancellationTests.cpp
    Engine/BounceExporter/BounceExporterCorrectnessTests.cpp
    Engine/BounceExporter/BounceExporterFailureTests.cpp
    Engine/BounceExporter/BounceExporterFormatTests.cpp
    Engine/BounceExporter/BounceExporterLoopRangeTests.cpp
    Engine/BounceExporter/BounceExporterProgressTests.cpp
    Engine/BounceExporter/BounceExporterStreamedClipTests.cpp
    Engine/BounceExporter/BounceExporterTransportTests.cpp
    Engine/BounceRunnerTests.cpp
    Engine/LameLocatorTests.cpp
    Engine/StemExportTests.cpp
    Engine/StemExportNamingTests.cpp
    Engine/StemRunnerTests.cpp
    UI/Chrome/ExportAudioDialogTests.cpp
    Engine/MetronomeTests.cpp
    Engine/DeviceChangeTests.cpp
    Engine/LiveReconfigureTests.cpp
    Engine/StopSilencesVoicesTests.cpp
    Engine/LiveDeviceRenderGuardTests.cpp
    Engine/MidiInputReconcileTests.cpp
    Engine/MidiInputDeliveryTests.cpp
    Timeline/TimelineE2ETests.cpp
    Project/PatchDocumentTests.cpp
    Project/ProjectBundleTests.cpp
    Project/ProjectBundleTransportTests.cpp
    Project/ProjectBundleViewTests.cpp
    Project/ProjectCommandLineTests.cpp
    Project/PatchSaveLocationTests.cpp
    Project/ProjectBundleCardLayoutTests.cpp
    Project/AutosaveTests.cpp
    Project/RecentProjectsTests.cpp
    Project/AssetManagerTests.cpp
    Project/ModuleFileRefsTests.cpp
    Project/ProjectCollectorTests.cpp
    App/BrandingTests.cpp
    App/TestSettingsIsolationTests.cpp
    App/AutomationLaunchTests.cpp
    UI/Mixer/MixerRowKeyboardTests.cpp
#Source / MidiRemote / RemoteEngine/*.cpp is NOT listed here on purpose: those six units are
    # registered in the root CMakeLists.txt (Core), same as RemoteModel.h/RemoteModelJson.cpp right
    # above them there, because Core's own AudioEngineMidi.cpp/AudioEngineHostMode.cpp call into
    # synth::midi::RemoteMessageSink/hostSourceKey(). Tests links Core directly (see the
    # MeterColourStops.cpp comment above), so re-listing them here would double-compile/duplicate-
    # symbol them exactly like that comment warns against.
    # MeterColourStops.cpp is compiled into Core (FRO147), so it must NOT also be listed here.
    # The same holds for every AppUI source (cmake/AppUISources.cmake): Tests links AppUI (see the
    # target_link_libraries below), so only the plugin wrapper's two units, which live in no
    # library, are compiled here.
    ../Source/Plugin/PluginProcessor.cpp
    ../Source/Plugin/PluginEditor.cpp
    ../Source/UI/Graph/MacroGroupController/MacroGroupController.h
    ../Source/UI/Graph/GraphDragDropController/GraphDragDropController.h
    # FRO148: Master inserts
    Mixer/MixerModel/MixerModelMasterInsertTests.cpp
    Mixer/MixerModel/MixerModelMasterRecTapTests.cpp
    UI/Mixer/MixerMasterColumnInsertTests.cpp
    UI/Layout/KeyboardContextMenuTests.cpp
    UI/Layout/MenuPlacementTests.cpp
    # Piano roll focused note, spoken value, names and keyboard reach
    UI/PianoRoll/NoteAccessibilityTextTests.cpp
    UI/PianoRoll/PianoRollFocusedNoteTests.cpp
    UI/PianoRoll/PianoRollKeyboardReachTests.cpp
    UI/Chrome/CanvasToolbarTests.cpp
    UI/AddList/AddListTests.cpp
    UI/AddList/AddListMainComponentTests.cpp
    UI/Chrome/ToolbarKeyboardTests.cpp
    UI/Chrome/ToolbarTitlesTests.cpp
    UI/Chrome/ToolbarButton/ToolbarButtonPaintTests.cpp
    UI/Chrome/ToolbarButton/ToolbarButtonMotionTests.cpp
    UI/Chrome/ToolbarButton/ToolbarAiSparkTests.cpp
    UI/Chrome/StatusBarAccessibilityTests.cpp
    UI/Chrome/Toast/ToastComponentTests.cpp
    UI/Layout/BottomDockTabStripTests.cpp
    UI/Layout/SearchMatchTests.cpp
    UI/Layout/SearchPillFieldTests.cpp
    UI/Layout/SearchBoxGuardTests.cpp
    UI/Graph/CardBody/CardBodyGoldenTests.cpp
    UI/Graph/CardBody/CardBodyLayoutTests.cpp
    UI/Graph/CardBody/CardCanvas.cpp
    UI/Graph/CardBody/CardBodyFreeformTests.cpp
    UI/Graph/CardBody/CardBodyAdsrLooksTests.cpp
    UI/Graph/CardBody/CardBodyConditionsTests.cpp
    UI/Graph/CardBody/CardBodyFooterTests.cpp
    UI/Graph/CardBody/CardBodyBindingTests.cpp
    UI/Graph/CardBody/CardBodyLoadTests.cpp
    UI/Graph/CardBody/CardBodyWidgetKindTests.cpp
    UI/Graph/CardBody/CardLayoutQuickEditTests.cpp
    UI/Graph/CardBody/DefaultLayouts/AdsrTimeTempoTests.cpp
    UI/Graph/CardBody/DefaultLayouts/EnvelopesDefaultLayoutTests.cpp
    UI/Graph/CardBody/DefaultLayouts/SourcesDefaultLayoutTests.cpp
    UI/Graph/CardBody/DefaultLayouts/WavetableDefaultLayoutTests.cpp
    UI/Graph/CardBody/DefaultLayouts/FilterDynamicsDefaultLayoutTests.cpp
    UI/Graph/CardBody/DefaultLayouts/CaptionFitDefaultLayoutTests.cpp
    UI/Graph/CardBody/DefaultLayouts/ModuleDesignLanguageGuardTests.cpp
    UI/Graph/CardWidgets/CardFaderTests.cpp
    UI/Graph/CardWidgets/CardSegmentedSwitchTests.cpp
    UI/Graph/CardWidgets/CardStepperTests.cpp
    UI/Graph/CardLayoutEditor/CardLayoutEditorModelTests.cpp
    UI/Graph/CardLayoutEditor/CardLayoutEditorBuiltInTests.cpp
    UI/Graph/CardLayoutEditor/CardLayoutEditorKeyboardTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardLayoutMathTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardControlPanelTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorDragTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorHideDragTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorGroupTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorKeyboardTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorSessionTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardEditorUndoTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardAddControlTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardFullWidthBlocksTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardControlMotionTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardScopeTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardPanelOnlyTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardTimeTempoTests.cpp
    UI/Theme/KnobStyleLookTests.cpp
    UI/Layout/BottomDockTabFadeTests.cpp
    UI/Graph/CardBody/CardBodyFadeTests.cpp
    UI/Graph/CardBody/MacroCountGlideTests.cpp
    UI/Settings/PreferencesSettingsTab/PreferencesSettingsTabGroupFadeTests.cpp
    UI/Mixer/MixerFadeTests.cpp
    UI/Graph/CardLayoutEditor/OnCard/OnCardFadeTests.cpp
)
# MainComponent.h (AppUI) pulls in synth::update::UpdateManager (Source/Update/UpdateManager.h)
# on macOS, whose implementation lives in the AgentSynth target rather than AppUI, so Tests needs
# the same Sparkle sources/linking AgentSynth gets in the top-level CMakeLists.txt.
if(APPLE)
    target_sources(Tests PRIVATE ../Source/Update/SparkleUpdateManager.mm)
    set_source_files_properties(../Source/Update/SparkleUpdateManager.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
    target_compile_options(Tests PRIVATE "-F${sparkle_SOURCE_DIR}")
    target_link_libraries(Tests PRIVATE "-F${sparkle_SOURCE_DIR}" "-framework Sparkle")
    # Tests is a plain executable (not a .app bundle), always run from the build tree, so — unlike
    # AgentSynth — there's no Contents/Frameworks to embed into; just point rpath straight at
    # Sparkle.framework's fetched location.
    set_target_properties(Tests PROPERTIES
        BUILD_WITH_INSTALL_RPATH TRUE
        INSTALL_RPATH "${sparkle_SOURCE_DIR}"
    )
endif()
# Same reasoning as the APPLE block above, for WinSparkle on Windows. A plain hard link is fine
# here (unlike the plugin target in the top-level CMakeLists.txt) — Tests is a normal executable
# with no juce_vst3_helper early-load step, so there's no ordering hazard to work around.
if(WIN32)
    target_compile_definitions(Tests PRIVATE
        SYNTH_UPDATE_FEED_URL_STR=""
        SYNTH_WINSPARKLE_PUBLIC_KEY_STR=""
    )
    target_sources(Tests PRIVATE ../Source/Update/WinSparkleUpdateManager.cpp)
    target_include_directories(Tests PRIVATE "${SYNTH_WINSPARKLE_DIR}/include")
    target_link_libraries(Tests PRIVATE "${SYNTH_WINSPARKLE_DIR}/x64/Release/WinSparkle.lib")
    add_custom_command(TARGET Tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${SYNTH_WINSPARKLE_DIR}/x64/Release/WinSparkle.dll"
            "$<TARGET_FILE_DIR:Tests>"
        COMMENT "Copying WinSparkle.dll next to Tests"
    )
endif()
# Writes Tests.pdb (MSVC) so the in-process crash reporter (WindowsCrashReport.h) can print function names.
# Off by default; the Windows CI job turns it on. /DEBUG turns off the linker's default /OPT, so restore it.
option(AGENTSYNTH_TEST_PDB "Link Tests with /DEBUG so crash stacks are symbolized (MSVC)" OFF)
if(MSVC AND AGENTSYNTH_TEST_PDB)
    target_link_options(Tests PRIVATE /DEBUG /OPT:REF /OPT:ICF)
endif()
target_link_libraries(Tests PRIVATE
    GTest::gtest
    # AppUI links Core PUBLIC. Linking the library instead of recompiling its sources here halves
    # what a change to a UI header (MainComponent.h, GraphEditor.h, ...) rebuilds (FRO307).
    AppUI
)
synth_enable_pch(Tests gtest/gtest.h)
synth_enable_unity(Tests)

target_include_directories(Tests PRIVATE
    ${CMAKE_SOURCE_DIR}/Source
    # WhatsNewData.h (generated at configure time by the root "What's New" block), for UI/Chrome/WelcomeScreenTests.cpp.
    ${SYNTH_WHATSNEW_GENERATED_DIR}
)

target_compile_definitions(Tests PRIVATE
    # For MessageManager::runDispatchLoopUntil in the fixtures. Only the test sources (and Tests'
    # own copy of the JUCE modules) see it; Core and AppUI are linked in built without it.
    JUCE_MODAL_LOOPS_PERMITTED=1
)
# TestPaths.h.in says why these are not compile definitions.
set(UI_VERIFY_FIXTURES_DIR "${CMAKE_SOURCE_DIR}/Tools/ui-verify/fixtures")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/TestPaths.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/TestPaths.h @ONLY)
target_include_directories(Tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# JUCE comes through Core's PUBLIC link to JuceModules (cmake/JuceModules.cmake): headers/definitions only; linking juce::juce_* here would compile a second copy.
include(${CMAKE_CURRENT_SOURCE_DIR}/TestModeTests.cmake) # the in-app test mode
include(${CMAKE_CURRENT_SOURCE_DIR}/ProjectLoadTests.cmake) # the project-load reveal tests
include(${CMAKE_CURRENT_SOURCE_DIR}/ClickAuditTests.cmake) # the headless click audit of module edges
include(${CMAKE_CURRENT_SOURCE_DIR}/TimelineTests.cmake) # the timeline UI tests
include(${CMAKE_CURRENT_SOURCE_DIR}/SongLayoutTests.cmake) # the song-layout expansion and sequencer repair tests
include(${CMAKE_CURRENT_SOURCE_DIR}/RecordingTests.cmake) # MIDI and audio recording, each track's input
include(${CMAKE_CURRENT_SOURCE_DIR}/KnowledgeTests.cmake) # the AI Knowledge notes: store, request, project file, card
include(${CMAKE_CURRENT_SOURCE_DIR}/McpServerTests.cmake) # the opt-in local agent server (MCP)
include(${CMAKE_CURRENT_SOURCE_DIR}/ShortcutFoldTests.cmake) # the Keyboard Shortcuts fold motion tests
include(${CMAKE_CURRENT_SOURCE_DIR}/WelcomeScreenTests.cmake) # the Welcome screen and its Help build strip tests
include(${CMAKE_CURRENT_SOURCE_DIR}/SoundPackRowGlideTests.cmake) # the Sound packs row glide tests
include(${CMAKE_CURRENT_SOURCE_DIR}/TextLinkRoleTests.cmake) # the shared chip controls and the text button role guard
include(${CMAKE_CURRENT_SOURCE_DIR}/ShortcutManagerTests.cmake) # the shortcut table: defaults, conflicts, migrations
include(${CMAKE_CURRENT_SOURCE_DIR}/GraphPanelTests.cmake)  # the mod dot and port connections panels' tests
include(${CMAKE_CURRENT_SOURCE_DIR}/OscillatorVoiceTests.cmake) # the Oscillator voice feel tests
include(${CMAKE_CURRENT_SOURCE_DIR}/LiveDisplayTests.cmake) # displays that follow the modulated value
include(${CMAKE_CURRENT_SOURCE_DIR}/CardGlideTests.cmake) # the card glide, delete-gap and undo motion tests
include(${CMAKE_CURRENT_SOURCE_DIR}/ReorderDragTests.cmake) # the Edit Layout reorder-drag tests
include(${CMAKE_CURRENT_SOURCE_DIR}/AIChatInputRowTests.cmake) # the AI chat request field's growing row tests
include(${CMAKE_CURRENT_SOURCE_DIR}/MacroFoldTests.cmake) # the macro fold motion tests
include(${CMAKE_CURRENT_SOURCE_DIR}/MacroCardCableDropTests.cmake) # a cable dragged onto a folded macro card
include(${CMAKE_CURRENT_SOURCE_DIR}/InsertBetweenTests.cmake) # a module dropped between cards
include(${CMAKE_CURRENT_SOURCE_DIR}/SharedOutputCvTests.cmake) # cables on Level, Pan and the shared Mix
include(${CMAKE_CURRENT_SOURCE_DIR}/OutputMeterTests.cmake) # the master output's peak and loudness
include(${CMAKE_CURRENT_SOURCE_DIR}/MixerRowTests.cmake) # mixer insert/send rows and focusable controls
include(${CMAKE_CURRENT_SOURCE_DIR}/ParametricEQTests.cmake) # the Parametric EQ engine, saved model and hidden bands
include(${CMAKE_CURRENT_SOURCE_DIR}/MotionPolishTests.cmake) # the last instant changes that now animate
include(${CMAKE_CURRENT_SOURCE_DIR}/CurveEditorTests.cmake) # curve editor multi-select, per-note Pitch cable
include(${CMAKE_CURRENT_SOURCE_DIR}/SequencerTests.cmake) # the sequencers' pattern, playback and legacy adoption
include(${CMAKE_CURRENT_SOURCE_DIR}/TokenStoreTests.cmake) # the refresh-token stores' tests
include(${CMAKE_CURRENT_SOURCE_DIR}/HostedPluginTests.cmake) # the hosted plugin node, its card and mod slots
include(${CMAKE_CURRENT_SOURCE_DIR}/SoundBrowserTests.cmake) # the sound index and the Sounds view
include(${CMAKE_CURRENT_SOURCE_DIR}/StartupGuardTests.cmake) # window placement, unhandled-exception log
include(${CMAKE_CURRENT_SOURCE_DIR}/LoopWrapTests.cmake) # Track In across a loop wrap, every block size
include(${CMAKE_CURRENT_SOURCE_DIR}/MidiControllerTests.cmake) # controller curves and the MIDI CC module
include(${CMAKE_CURRENT_SOURCE_DIR}/ControlStyleTests.cmake) # knob and fader styles, per module and per type
include(${CMAKE_CURRENT_SOURCE_DIR}/CustomFilterTests.cmake) # the Filter's Custom type and its per-note modes
include(${CMAKE_CURRENT_SOURCE_DIR}/ThemeSweepTests.cmake) # the theme sweep: every dialog, window, card and the shell in all themes
include(${CMAKE_CURRENT_SOURCE_DIR}/DrumKitPadSoundTests.cmake) # Drum Kit pads playing other modules, sounds and drops
include(${CMAKE_CURRENT_SOURCE_DIR}/CableFoldTests.cmake) # the More row a cable drag opened folds away again
include(${CMAKE_CURRENT_SOURCE_DIR}/MidiRemoteTests.cmake) # the MIDI Remote model, engine and MIDI Learn pages
include(${CMAKE_CURRENT_SOURCE_DIR}/SamplerTests.cmake) # the Sampler engine: instruments, regions, granular
include(${CMAKE_CURRENT_SOURCE_DIR}/DrumMachineGridTests.cmake) # the drum machine grid and its Tab walk
include(GoogleTest)
# The post-build discovery step runs the binary with --gtest_list_tests. CMake's default budget for
# that is 5 s, which the suite outgrew somewhere past ~1250 tests: discovery times out, the build
# fails, and make deletes the just-linked binary. Raise the budget rather than chase the threshold.
gtest_discover_tests(Tests DISCOVERY_TIMEOUT 120)