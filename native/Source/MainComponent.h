#pragma once
#include "BluetoothMidiService.h"
#include <array>

#include <juce_gui_extra/juce_gui_extra.h>
#include "AudioDeviceService.h"
#include "MidiInputService.h"
#include "TestSynthEngine.h"
#include "PluginCatalogService.h"
#include "PluginHostEngine.h"
#include "StagePedal.h"
#include "SoundPresetStore.h"
#include "VideoPlayerPanel.h"
#include "LicenseService.h"
#include "RecordingService.h"
#include "WindowRecordingService.h"
#include "AccompanimentAudioService.h"
#include "MasterOutputService.h"
#include "ToneStyleCatalog.h"
#include "PublishedToneCatalog.h"
#include "KongInstrumentCatalog.h"
#include "ContainerPluginAdapter.h"
#include "TechniqueAdvisor.h"
#include "VideoAudioExtractor.h"
#include "VideoPlaybackCache.h"
#include "VlcVideoSurface.h"
#include "VideoFileChooser.h"
#include "ScoreLibraryDemo.h"
#include "VideoViewportGate.h"
#include "WindowsLowLatencyOptimizer.h"
#include "VoicePromptService.h"

namespace fengyin::score_demo { class Browser; class VoiceInput; }

class MainComponent final : public juce::Component, private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void requestCompactMode(bool compact);
    bool dismissOnlineScoreExpansion();
    std::function<void(bool)> onWindowModeChanged;
    std::function<void(juce::String)> onWindowAction;
    std::function<void(juce::Rectangle<int>)> onWindowDragRegionChanged;
    bool compactMode = false;
    float getWindowBreath() const noexcept { return midi.getSnapshot().breath; }

private:
    bool windowModePromptOpen = false;
    enum class Page { play, sounds, chain, wind, audio, settings };
    enum class Theme { neon = 1, gold, minimal };
    void showPage(Page page);
    void updatePageVisibility();
    void applyTheme(Theme theme);
    void setupWebInterface();
    static std::optional<juce::WebBrowserComponent::Resource> getWebResource(const juce::String& path);
    static juce::File prepareLocalWebInterface();
    void chooseVideoForWebInterface();
    void exportStudioDraft(const juce::String& id);
    void exportStudioDraftFile(const juce::String& id, bool withResource);
    void resolveSf2Resource(const fengyin::SoundPreset&,const juce::File&,std::function<void(bool,const juce::String&)>);
    std::unique_ptr<VideoFileChooser> sf2ResourceChooser;
    bool sf2ResourceResolving = false;
    void importStudioPackage();
    std::unique_ptr<juce::FileChooser> studioImportChooser;
    bool studioUnlocked = false;
    juce::String studioInstrumentName;
    std::unique_ptr<juce::FileChooser> studioExportChooser;
    bool studioExportWriting = false;
    void openScorePreviewVideo(const juce::File& file, int request = 0);
    void loadVideoForWebInterface(const juce::File& file, int scorePlayRequest = 0, bool scorePreview = false,
                                  const juce::File& browserFile = {});
    std::shared_ptr<juce::TemporaryFile> scoreBrowserMedia;
    int scorePreviewRevision = 0;
    void emitVideoAudioState(bool ready, const juce::String& message);
    void updateIdleVideoPreparation();
    void interruptIdleVideoPreparation();
    void pauseAccompaniment();
    void playAccompaniment();
    double accompanimentPosition() const;
    bool accompanimentFinished() const;
    void seekAccompaniment(double);
    void updateVlcPlayback();
    void invalidateVlcViewport();
    juce::Rectangle<int> getContentBounds() const;
    void timerCallback() override;
    void startPluginScan();
    void refreshPluginChoices();
    void loadSelectedPlugin();
    void loadKongInstrument(const juce::String& instrumentKey, const juce::String& instrumentName);
    void loadPublishedTone(const juce::String& catalogueId);
    void beginContainerInstrument(const juce::String& adapter);
    void commitContainerInstrument(const juce::String& name);
    void cancelContainerInstrument();
    void loadSelectedEffect();
    void removeEffect();
    void useTestSynth();
    void refreshPresetChoices();
    void saveCurrentPreset();
    void commitCurrentPreset(const juce::String& name);
    void commitCustomPreset(const juce::String& name, const juce::String& baseStyleId, bool publish = false);
    fengyin::ToneStyleSettings customToneSettingsFromPayload(const juce::var& payload) const;
    void loadSelectedPreset(std::function<void(bool, const juce::String&)> completion = {});
    void loadPreset(fengyin::SoundPreset preset, std::function<void(bool, const juce::String&)> completion);
    void completeLoadedPreset(const fengyin::SoundPreset& preset,
                              std::function<void(bool, const juce::String&)> completion);
    void captureToneBeforePresetEdit();
    void restoreToneBeforePresetEdit();
    void makePresetDefault();
    void deleteSelectedPreset();
    void tryAutoLoadDefaultPreset();
    void showRecordingManager();
    void showSetupGuide(bool automatic = false);
    static juce::File getOnboardingMarkerFile();
    void activatePluginOutput(const juce::String& pluginName, bool applyDefaults = true, bool configureRoutes = true,
                              const fengyin::KongTechniqueProfile& kongProfile = {}, bool swamBreathGrowl = false);
    void applyCurrentSwamToneStyle();
    void applyInstrumentBendRange(bool preservePluginState = false);
    void changeInstrumentBendRange(const juce::var& payload);
    juce::String bendPreferenceKey() const;
    int bendRange = 0;
    bool bendRangeApplied = false;
    bool bendRangeRemembered = false;
    [[nodiscard]] fengyin::SwamFamily currentTechniqueFamily() const;
    void configureTechniqueDefaults();
    void showActivationDialog();
    void refreshLicenseUi();
    void emitLicenseState(const fengyin::LicenseStatus& status);
    void toggleRecording();
    void toggleScreenRecording();
    void resumeScreenRecording();
    void chooseRecordingLocation();
    void startRecordingPrompt();
    void advanceRecordingPrompt(int finishedToken);
    void updateRecordingPerformanceGate();
    bool stageVoiceMuted = false;
    bool recordingAnnouncementsEnabled = true;
    float recordingPromptVolume = .45f;
    int recordingPromptPhase = 0;
    double recordingBeginAfterMs = 0;
    bool recordingPerformancePaused = false;
    juce::String recordingPromptError;
    void showDeviceSettings();
    void emitAudioSettingsState(bool success = true, const juce::String& message = {});
    void logAudioDiagnostic(const fengyin::AudioDeviceStatus& status);
    void applyAudioSettingsFromWeb(const juce::var& payload);
    void emitSuperLowLatencyState(const juce::String& overrideMessage = {});
    void startSuperLowLatencyOptimisation(bool restore);
    void followSystemAudioOutputIfNeeded();
    void showMidiSetup();
    void startBreathDetection(const juce::String& deviceIdentifier, bool webOnly = false);
    void emitGuidedMatch(const char* phase);
    void showExpressionSettings();
    static juce::String midiNoteName(int note);

    void reconcileMidiInputs();
    juce::String midiConnectionNotice;
    void emitMidiConnectionState();
    void handleMidiConnectionAction(const juce::var&);
    fengyin::MidiInputService midi;
    fengyin::BluetoothMidiService bluetoothMidi;
    juce::String activeBluetoothId, desiredBluetoothId;
    juce::int64 activeBluetoothEpoch = 0;
    fengyin::AudioDeviceService audio;
    fengyin::WindowsLowLatencyOptimizer windowsLowLatencyOptimizer;
    fengyin::AccompanimentAudioService accompaniment;
    fengyin::RecordingService recorder;
    fengyin::WindowRecordingService windowRecorder;
    fengyin::MasterOutputService masterOutput;
    fengyin::TestSynthEngine testSynth;
    fengyin::VoicePromptService voicePrompts;
    fengyin::PluginCatalogService pluginCatalog;
    fengyin::StageSession stage;
    fengyin::StagePedal pedal{stage};
    int lastStageGroup=-1;
    std::map<juce::String,std::bitset<128>> stageRangeCache;
    juce::AudioPluginFormatManager stageFormats;
    std::vector<std::shared_ptr<fengyin::StageBank>> retiringStageBanks;
    void releaseNextStageLayer();
    uint64_t stageRequest = 0;
    std::unique_ptr<juce::PropertiesFile> performanceSettings;
    float globalReverb = .2f;
    void applyGlobalReverb();
    void setPerformanceVolume(float);
    void loadStagePlan(const juce::var& payload);
    void buildStageLayer(std::shared_ptr<fengyin::StageBank>,int,int,juce::var,uint64_t);
    void sendStageResult(uint64_t,bool,const juce::String&);
    void applyStageControls(const juce::var&);
    std::optional<fengyin::SoundPreset> stagePreset(const juce::String&);
    void leaveStage();
    fengyin::PluginHostEngine pluginHost;
    fengyin::SoundPresetStore presetStore;
    fengyin::LicenseService license;
    juce::String machineCode;
    int audioOutputSyncTicks = 0;
    int superLowLatencyPollTicks = 0;
    bool superLowLatencyRunning = false;
    double lastPerformanceActivityMs = 0.0;
    int lowLatencyMonitorTicks = 0;
    fengyin::MidiSnapshot snapshot;
    juce::TextButton detectButton;
    juce::TextButton settingsButton;
    juce::TextButton expressionButton;
    juce::TextButton helpButton;
    juce::Label title;
    juce::TextButton playNav;
    juce::TextButton soundsNav;
    juce::TextButton chainNav;
    juce::TextButton windNav;
    juce::TextButton audioNav;
    juce::TextButton softwareNav;
    juce::ComboBox themeSelector;
    juce::ToggleButton lowPerformanceToggle;
    juce::Label deviceStatus;
    juce::Label audioStatus;
    juce::TextButton licenseButton;
    juce::Label noteLabel;
    juce::Label breathLabel;
    juce::TextButton scanPluginsButton;
    juce::ComboBox pluginSelector;
    juce::TextButton loadPluginButton;
    juce::TextButton pluginEditorButton;
    juce::Label pluginStatus;
    juce::ComboBox effectSelector;
    juce::TextButton loadEffectButton;
    juce::TextButton removeEffectButton;
    juce::TextButton effectEditorButton;
    juce::TextButton bypassEffectButton;
    juce::Label effectStatus;
    juce::ComboBox presetSelector;
    juce::TextButton savePresetButton;
    juce::TextButton loadPresetButton;
    juce::TextButton defaultPresetButton;
    juce::TextButton deletePresetButton;
    juce::TextButton recordButton;
    juce::Label recordingStatus;
    juce::Slider masterVolume;
    juce::Label masterVolumeLabel;
    juce::TextButton recordingManagerButton;
    juce::Array<fengyin::SoundPreset> cachedPresets;
    juce::String editingPresetId;
    bool editingReturnValid = false;
    bool editingReturnHadPlugin = false;
    juce::String editingReturnPluginIdentifier;
    juce::String editingReturnPresetId;
    juce::String editingReturnPresetName;
    juce::String editingReturnStyleId;
    juce::String editingReturnPluginBrand;
    juce::String editingReturnInstrumentKey;
    juce::String editingReturnInstrumentName;
    bool editingReturnWasCustom = false;
    int editingReturnModelIndex = -1;
    juce::Array<fengyin::ToneParameterValue> editingReturnToneParameters;
    juce::MemoryBlock editingReturnSamplerState;
    juce::MemoryBlock editingReturnInstrumentState;
    fengyin::EffectChainStates editingReturnEffects;
    juce::MemoryBlock editingReturnContainerProjectState;
    fengyin::KongTechniqueProfile editingReturnKongTechniques;
    bool editingReturnSwamBreathGrowl = false;
    fengyin::DjSourceProfile editingReturnDjSource;
    bool editingReturnPerformanceReverb=false;
    fengyin::ToneStyleSettings editingReturnToneSettings;
    juce::String currentToneStyleId { "natural" };
    juce::String currentPluginBrand { "swam" };
    juce::String currentInstrumentKey;
    juce::String currentInstrumentChineseName;
    juce::String currentPresetDisplayName;
    juce::String currentPresetId;
    bool currentPresetIsCustom = false;
    bool containerInstrumentDraftActive = false;
    juce::String containerInstrumentDraftAdapter;
    juce::MemoryBlock containerInstrumentStateBeforeSelection;
    juce::MemoryBlock containerInstrumentPendingState;
    juce::MemoryBlock containerInstrumentPendingProject;
    fengyin::ToneStyleSettings currentBaseToneSettings;
    int currentSwamToneParameterCount = 0;
    juce::Array<juce::PluginDescription> cachedInstrumentPlugins;
    juce::Array<juce::PluginDescription> cachedEffectPlugins;
    fengyin::VideoPlayerPanel videoPlayer;
    fengyin::VlcVideoSurface vlcVideo;
    juce::Rectangle<int> vlcViewport;
    bool vlcViewportVisible = false;
    fengyin::VideoViewportGate vlcViewportGate;
    double lastVlcStateAtMs = 0;
    juce::String videoWebSession;
    fengyin::VideoAudioExtractor webVideoAudioExtractor;
    fengyin::VideoPlaybackCache webVideoPlaybackCache;
    bool webVideoProxyAttempted = false;
    juce::File webVideoProxyReady;
    double webVideoPrepareAfterMs = 0;
    VideoFileChooser webVideoChooser { *this };
    std::unique_ptr<juce::FileChooser> pluginFolderChooser;
    std::unique_ptr<juce::FileChooser> recordingFolderChooser;
    VideoFileChooser recordingLocationChooser { *this };
    bool checkingRecordingLocation = false;
    juce::File webVideoFile;
    int webVideoGeneration = 0;
    int lastVideoTimingGeneration = -1;
    int webVideoSeekRevision = 0;
    bool webVideoAudioReady = false;
    // Explicit opt-in, bounded real-machine DSP test; never enabled by settings.
    const bool performanceNotesEnabled = juce::SystemStats::getEnvironmentVariable("FENGYIN_AUDIO_TIMING", "0")=="1"
        && juce::SystemStats::getEnvironmentVariable("FENGYIN_PERFORMANCE_NOTES", "0")=="1";
    double performanceNotesStarted=0,performanceNotesNext=0;
    int performanceNote=-1,performanceNoteStep=0;
    double webVideoPosition = 0.0;
    float webVideoVolume = .72f;
    bool pluginChoicesLoaded = false;
    std::map<juce::String, fengyin::SoundPreset> publishedPresetCache;
    bool containerPrewarmStarted = false;
    const double containerPrewarmAfterMs = juce::Time::getMillisecondCounterHiRes() + 5000.0;
    bool pluginLoading = false;
    bool effectLoading = false;
    bool attemptedDefaultPreset = false;
    bool isActivated = false;
    bool isPermanent = false;
    bool featureAudioEnabled = true;
    int licensePollTicks = 0;
    fengyin::LicenseStatus currentLicenseStatus;
    std::unique_ptr<juce::AlertWindow> activationDialog;
    std::unique_ptr<juce::AlertWindow> deviceDialog;
    std::unique_ptr<juce::AlertWindow> midiDialog;
    std::unique_ptr<juce::AlertWindow> expressionDialog;
    std::unique_ptr<juce::AlertWindow> savePresetDialog;
    std::unique_ptr<juce::AlertWindow> recordingManagerDialog;
    std::unique_ptr<juce::AlertWindow> setupGuideDialog;
    juce::Array<juce::File> managedRecordings;
    std::vector<juce::MidiDeviceInfo> midiDialogDevices;
    bool breathDetectionActive = false;
    bool webBreathDetectionActive = false;
    int guidedMatchRequest = 0;
    juce::String guidedMatchWebPhase;
    bool rawAudioFallbackPending = false;
    fengyin::GuidedBreathMatch::Phase guidedMatchPhase = fengyin::GuidedBreathMatch::Phase::waiting;
    double breathDetectionEndsAtMs = 0.0;
    uint64_t lastMidiConnectionGeneration = 0;
    uint64_t breathDetectionConnectionGeneration = 0;
    double autoGuideAtMs = 0.0;
    bool autoGuideShown = false;
    float simulatedPhase = 0.0f;
    float displayedLeftPeak = 0.0f;
    float displayedRightPeak = 0.0f;
    std::array<float, fengyin::MasterOutputService::spectrumBands> spectrumLevels {};
    Page currentPage = Page::play;
    Theme currentTheme = Theme::neon;
    juce::Colour themeBackground { 0xff07101d };
    juce::Colour themePanel { 0xff102238 };
    juce::Colour themePanelBright { 0xff142b46 };
    juce::Colour themeAccent { 0xff43d9ff };
    juce::Colour themeAccent2 { 0xff9b63ff };
    juce::Colour themeMuted { 0xff8fa7bd };
    std::unique_ptr<juce::WebBrowserComponent> webInterface;
    std::unique_ptr<fengyin::score_demo::Browser> onlineScoreBrowser;
    std::unique_ptr<fengyin::score_demo::Browser> onlineScorePlayer;
    juce::String onlineScorePlayerUrl;
    juce::var onlineScoreViewport;
   #if defined(FENGYIN_SCORE_VOICE)
    std::unique_ptr<fengyin::score_demo::VoiceInput> scoreVoiceInput;
   #endif
    int onlineScoreRequest = 0;
    bool onlineScoreExpanded = false;
    void updateOnlineScoreViewport(juce::var payload, bool opening = false);
    void handleOnlineScoreRequest(juce::var payload);
    void openOnlineScorePlayer(const juce::String& url, int request);
    void closeOnlineScorePlayer();
    void handleScoreLibraryRequest(juce::var payload);
    void scanScoreLibrary();
    void sendScoreLibrary(const juce::String& status, const juce::String& message = {});
    fengyin::score_demo::LocalLibrary scoreLibrary;
    std::unique_ptr<juce::FileChooser> scoreDirectoryChooser;
    bool scorePreviewPlayingFile = false;
    bool webInterfaceReady = false;
    int webUpdateCounter = 0;
    bool webPresentationVisible = true;
    double lastWebStateAtMs = 0;
    double lastWebMeterAtMs = 0;
    std::array<int,6> lastWebControlFlags {-1,-1,-1,-1,-1,-1};
    double nextAudioDiagnosticMs = 0;
public:
    // Presentation only: audio/MIDI timers and business callbacks keep running.
    void setWebPresentationVisible(bool visible);
    void showExitConfirmation(std::function<void()> fallback);
private:
    bool videoPlaybackActive = false;
    int midiConnectionPollCounter = 0;
    int activeTechniqueLearn = -1;
    uint64_t techniqueLearnConnectionGeneration = 0;
    bool pendingTechniqueToggle = false;
    double techniqueLearnEndsAtMs = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};
