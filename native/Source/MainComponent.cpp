#include "OnlineScoreDemo.h"
#include "../Sf2/Sf2State.h"
#include "MainComponent.h"
#include "PerformanceReverb.h"
#include "StagePitchRange.h"
#include "RecordingPaths.h"
#include "SimpleTechniquePolicy.h"
#include "TonePackage.h"
#include "BinaryData.h"
#include "KongProjectFile.h"
#include "KongReleaseStates.h"
#include "InstrumentDisplayName.h"
#include "PresetEffectResolution.h"
#include <algorithm>
#include <cstring>
#if defined(FENGYIN_SCORE_VOICE)
#include "ScoreVoiceInput.h"
#endif
#if JUCE_MAC
#include <unistd.h>
#endif
#if JUCE_WINDOWS
#include <windows.h>
#include <shellapi.h>
#include <psapi.h>
#endif

namespace
{
const juce::Colour background { 0xff07101d };
const juce::Colour panel { 0xff102238 };
const juce::Colour cyan { 0xff43d9ff };
const juce::Colour violet { 0xff9b63ff };
juce::String utf8(const char* text) { return juce::String::fromUTF8(text); }
const auto licensePublicKey = juce::String("5,d47f8d2272ed935eb504695cc78aa24a67e8b7a006c2e62e31c047727e7963e836cc0e36bf528b328e4eb0e73cacdc7a52160c961027a7fc7c77195d8a8e3568ca07e82303a9cb256b5627ea1ad8815a224801576ac89b548030474b1743f7e067cbd2ade4cc983a1973ca0a775b4c7c84e863ddf5cabb49ab5d684b8672fdad");
juce::File favoriteFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("FengYin").getChildFile("tone-favorites.json");
}

juce::File scoreWebRuntimeRoot()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("FengYin").getChildFile("web-runtime");
}

float unitControl(double value, float fallback)
{
    return std::isfinite(value) ? static_cast<float>(juce::jlimit(0.0, 1.0, value)) : fallback;
}

bool validFavorites(const juce::var& saved)
{
    const auto values = saved.getProperty("ids", {});
    const auto* ids = values.getArray();
    const auto names = saved.getProperty("names", {});
    if (!ids || ids->size() > 20 || !names.isObject()) return false;
    juce::StringArray seen;
    for (const auto& value : *ids)
    {
        const auto id = value.toString();
        if (!value.isString() || !(id.startsWith("builtin:") || id.startsWith("custom:"))
            || id.length() > 208 || seen.contains(id)) return false;
        seen.add(id);
    }
    return true;
}
bool writeFavorites(const juce::var& saved)
{
    if (!validFavorites(saved)) return false;
    const auto data = juce::JSON::toString(saved);
    const auto file = favoriteFile();
    if (data.getNumBytesAsUTF8() > 65536 || file.getParentDirectory().createDirectory().failed()) return false;
    juce::TemporaryFile temp(file);
    return temp.getFile().replaceWithText(data) && temp.overwriteTargetFileWithTemporary();
}
struct EmbeddedToneAsset { const void* data = nullptr; int size = 0; };
EmbeddedToneAsset embeddedToneAsset(std::string_view name)
{
    for (int i=0;i<BinaryData::namedResourceListSize;++i)
        if (name==BinaryData::originalFilenames[i])
        {
            int size=0;
            const auto* data=BinaryData::getNamedResource(BinaryData::namedResourceList[i],size);
            return {data,size};
        }
    if (name == "soprano-kenny.fytonepack") return { BinaryData::sopranokenny_fytonepack, BinaryData::sopranokenny_fytonepackSize };
    if (name == "soprano-pop.fytonepack") return { BinaryData::sopranopop_fytonepack, BinaryData::sopranopop_fytonepackSize };
    if (name == "tenor-air-pocket.fytonepack") return { BinaryData::tenorairpocket_fytonepack, BinaryData::tenorairpocket_fytonepackSize };
    if (name == "erhu.kam") return { BinaryData::erhu_kam, BinaryData::erhu_kamSize };
    if (name == "guzheng.kam") return { BinaryData::guzheng_kam, BinaryData::guzheng_kamSize };
    if (name == "hulusi.kam") return { BinaryData::hulusi_kam, BinaryData::hulusi_kamSize };
    if (name == "liuqin.kam") return { BinaryData::liuqin_kam, BinaryData::liuqin_kamSize };
    if (name == "matouqin.kam") return { BinaryData::matouqin_kam, BinaryData::matouqin_kamSize };
    if (name == "qudi.kam") return { BinaryData::qudi_kam, BinaryData::qudi_kamSize };
    if (name == "xun.kam") return { BinaryData::xun_kam, BinaryData::xun_kamSize };
    if (name == "suona.kam") return { BinaryData::suona_kam, BinaryData::suona_kamSize };
    if (name == "sanxian.kam") return { BinaryData::sanxian_kam, BinaryData::sanxian_kamSize };
    if (name == "pipa.kam") return { BinaryData::pipa_kam, BinaryData::pipa_kamSize };
    if (name == "sheng.kam") return { BinaryData::sheng_kam, BinaryData::sheng_kamSize };
    if (name == "nanxiao.kam") return { BinaryData::nanxiao_kam, BinaryData::nanxiao_kamSize };
    return {};
}

fengyin::ToneStyleSettings kongReleaseSettings(std::string_view key)
{
    using S = fengyin::ToneStyleSettings;
    if (key == "kong-erhu")     return S {-0.02f, 0.26f, 0.22f, 0.60f, 1.50f, 0.02f, 0.10f, 0.52f, 0.60f, 0.94f, 1.00f, 0.02f, 0.03f};
    if (key == "kong-guzheng")  return S { 0.04f, 0.14f, 0.24f, 0.62f, 1.40f, 0.02f, 0.08f, 0.56f, 0.62f, 0.98f, 1.00f, 0.00f, 0.05f};
    if (key == "kong-hulusi")   return S {-0.03f, 0.22f, 0.20f, 0.62f, 1.40f, 0.02f, 0.08f, 0.50f, 0.60f, 0.94f, 1.00f, 0.02f, 0.03f};
    if (key == "kong-liuqin")   return S { 0.10f, 0.12f, 0.16f, 0.60f, 1.50f, 0.02f, 0.14f, 0.46f, 0.56f, 0.92f, 1.00f, 0.00f, 0.05f};
    if (key == "kong-matouqin") return S {-0.10f, 0.32f, 0.22f, 0.58f, 1.60f, 0.03f, 0.08f, 0.54f, 0.60f, 0.94f, 1.00f, 0.08f, 0.02f};
    if (key == "kong-dizi")     return S { 0.08f, 0.10f, 0.20f, 0.62f, 1.40f, 0.02f, 0.12f, 0.50f, 0.58f, 0.94f, 1.00f, 0.00f, 0.08f};
    if (key == "kong-xun")      return S {-0.12f, 0.32f, 0.26f, 0.62f, 1.35f, 0.02f, 0.06f, 0.58f, 0.64f, 0.96f, 1.00f, 0.06f, 0.01f};
    if (key == "kong-suona")    return S { 0.08f, 0.12f, 0.16f, 0.56f, 1.60f, 0.03f, 0.20f, 0.44f, 0.54f, 0.90f, 1.00f, 0.00f, 0.04f};
    if (key == "kong-sanxian")  return S {-0.02f, 0.22f, 0.18f, 0.58f, 1.60f, 0.03f, 0.10f, 0.46f, 0.56f, 0.92f, 1.00f, 0.04f, 0.02f};
    if (key == "kong-pipa")     return S { 0.06f, 0.12f, 0.18f, 0.58f, 1.60f, 0.03f, 0.14f, 0.48f, 0.58f, 0.94f, 1.00f, 0.00f, 0.05f};
    if (key == "kong-sheng")    return S { 0.02f, 0.18f, 0.22f, 0.60f, 1.50f, 0.02f, 0.10f, 0.54f, 0.60f, 0.96f, 1.00f, 0.02f, 0.04f};
    if (key == "kong-nanxiao")  return S {-0.08f, 0.28f, 0.24f, 0.62f, 1.35f, 0.02f, 0.06f, 0.58f, 0.62f, 0.96f, 1.00f, 0.03f, 0.04f};
    return {};
}
}

MainComponent::MainComponent() : license(licensePublicKey), machineCode(license.getMachineCode())
{
    setOpaque(true);
    setSize(1440, 900);

    const auto setupNav = [this](juce::TextButton& button, const char* text, Page page)
    {
        button.setButtonText(utf8(text));
        button.setClickingTogglesState(false);
        button.onClick = [this, page] { showPage(page); };
        addAndMakeVisible(button);
    };
    setupNav(playNav, "◉  开始演奏", Page::play);
    setupNav(soundsNav, "♫  音色方案", Page::sounds);
    setupNav(chainNav, "◇  定制音色", Page::chain);
    setupNav(windNav, "✦  智能适配", Page::wind);
    setupNav(audioNav, "▣  声音设置", Page::audio);
    setupNav(softwareNav, "⚙  软件设置", Page::settings);

    themeSelector.addItem(utf8("霓虹舞台"), static_cast<int>(Theme::neon));
    themeSelector.addItem(utf8("金色大厅"), static_cast<int>(Theme::gold));
    themeSelector.addItem(utf8("极简专业"), static_cast<int>(Theme::minimal));
    themeSelector.setSelectedId(static_cast<int>(Theme::neon), juce::dontSendNotification);
    themeSelector.onChange = [this] { applyTheme(static_cast<Theme>(themeSelector.getSelectedId())); };
    addAndMakeVisible(themeSelector);

    lowPerformanceToggle.setButtonText(utf8("低性能电脑模式"));
    lowPerformanceToggle.onClick = [this] { repaint(); };
    addAndMakeVisible(lowPerformanceToggle);

    title.setText(utf8("风吟 · 开始演奏"), juce::dontSendNotification);
    title.setFont(juce::FontOptions(28.0f, juce::Font::bold));
    title.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(title);

    deviceStatus.setColour(juce::Label::textColourId, juce::Colour(0xff8fa7bd));
    addAndMakeVisible(deviceStatus);

    audioStatus.setJustificationType(juce::Justification::centredRight);
    audioStatus.setColour(juce::Label::textColourId, juce::Colour(0xff8fa7bd));
    addAndMakeVisible(audioStatus);

    licenseButton.onClick = [this] { showActivationDialog(); };
    addAndMakeVisible(licenseButton);

    noteLabel.setJustificationType(juce::Justification::centred);
    noteLabel.setFont(juce::FontOptions(76.0f, juce::Font::bold));
    noteLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(noteLabel);

    breathLabel.setJustificationType(juce::Justification::centred);
    breathLabel.setFont(juce::FontOptions(18.0f));
    breathLabel.setColour(juce::Label::textColourId, cyan);
    addAndMakeVisible(breathLabel);

    detectButton.setButtonText(utf8("连接向导"));
    settingsButton.setButtonText(utf8("声音设置"));
    settingsButton.onClick = [this] { showDeviceSettings(); };
    expressionButton.setButtonText(utf8("吹奏调节"));
    expressionButton.onClick = [this] { showExpressionSettings(); };
    helpButton.setButtonText(utf8("使用向导"));
    helpButton.onClick = [this] { showSetupGuide(false); };

    scanPluginsButton.setButtonText(utf8("扫描音源"));
    scanPluginsButton.onClick = [this] { startPluginScan(); };
    addAndMakeVisible(scanPluginsButton);

    pluginSelector.setTextWhenNothingSelected(utf8("请选择 VST3 / SWAM 音源"));
    pluginSelector.setTextWhenNoChoicesAvailable(utf8("尚未扫描到音源"));
    addAndMakeVisible(pluginSelector);

    loadPluginButton.setButtonText(utf8("加载音源"));
    loadPluginButton.onClick = [this] { loadSelectedPlugin(); };
    addAndMakeVisible(loadPluginButton);
    pluginEditorButton.setButtonText(utf8("打开音源"));
    pluginEditorButton.onClick = [this] { pluginHost.showPluginEditor(false); };
    addAndMakeVisible(pluginEditorButton);

    pluginStatus.setText(utf8("当前使用：安全测试音源"), juce::dontSendNotification);
    pluginStatus.setColour(juce::Label::textColourId, juce::Colour(0xff8fa7bd));
    addAndMakeVisible(pluginStatus);

    effectSelector.setTextWhenNothingSelected(utf8("请选择效果器（可不选）"));
    effectSelector.setTextWhenNoChoicesAvailable(utf8("没有扫描到效果器"));
    addAndMakeVisible(effectSelector);
    loadEffectButton.setButtonText(utf8("加载效果"));
    loadEffectButton.onClick = [this] { loadSelectedEffect(); };
    addAndMakeVisible(loadEffectButton);
    removeEffectButton.setButtonText(utf8("移除效果"));
    removeEffectButton.onClick = [this] { removeEffect(); };
    addAndMakeVisible(removeEffectButton);
    effectEditorButton.setButtonText(utf8("打开界面"));
    effectEditorButton.onClick = [this] { pluginHost.showPluginEditor(true); };
    addAndMakeVisible(effectEditorButton);
    bypassEffectButton.setButtonText(utf8("旁通"));
    bypassEffectButton.setClickingTogglesState(true);
    bypassEffectButton.onClick = [this]
    {
        pluginHost.setEffectBypassed(bypassEffectButton.getToggleState());
        bypassEffectButton.setButtonText(bypassEffectButton.getToggleState() ? utf8("已旁通") : utf8("旁通"));
    };
    addAndMakeVisible(bypassEffectButton);
    effectStatus.setText(utf8("效果器：未使用"), juce::dontSendNotification);
    effectStatus.setColour(juce::Label::textColourId, juce::Colour(0xff8fa7bd));
    addAndMakeVisible(effectStatus);
    addAndMakeVisible(videoPlayer);

    presetSelector.setTextWhenNothingSelected(utf8("请选择已保存的音色方案"));
    presetSelector.setTextWhenNoChoicesAvailable(utf8("尚未保存音色方案"));
    addAndMakeVisible(presetSelector);

    savePresetButton.setButtonText(utf8("保存当前音色"));
    savePresetButton.onClick = [this] { saveCurrentPreset(); };
    addAndMakeVisible(savePresetButton);

    loadPresetButton.setButtonText(utf8("载入方案"));
    loadPresetButton.onClick = [this] { loadSelectedPreset(); };
    addAndMakeVisible(loadPresetButton);
    defaultPresetButton.setButtonText(utf8("设为默认"));
    defaultPresetButton.onClick = [this] { makePresetDefault(); };
    addAndMakeVisible(defaultPresetButton);
    deletePresetButton.setButtonText(utf8("删除"));
    deletePresetButton.onClick = [this] { deleteSelectedPreset(); };
    addAndMakeVisible(deletePresetButton);

    recordButton.setButtonText(utf8("● 开始录音"));
    recordButton.onClick = [this] { toggleRecording(); };
    addAndMakeVisible(recordButton);
    recordingStatus.setColour(juce::Label::textColourId, juce::Colour(0xff8fa7bd));
    addAndMakeVisible(recordingStatus);
    masterVolume.setSliderStyle(juce::Slider::LinearHorizontal);
    masterVolume.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 26);
    masterVolume.setRange(0.0, 1.2, 0.01);
    juce::PropertiesFile::Options performanceOptions;
    performanceSettings = std::make_unique<juce::PropertiesFile>(
        favoriteFile().getSiblingFile("performance-controls.xml"), performanceOptions);
    const auto savedRecordingLocation = performanceSettings->getValue("recordingLocation");
    fengyin::RecordingPaths::setRoot(juce::File::isAbsolutePath(savedRecordingLocation)
        ? juce::File(savedRecordingLocation) : juce::File());
    globalReverb = unitControl(performanceSettings->getDoubleValue("reverb", .2), .2f);
    webVideoVolume = unitControl(performanceSettings->getDoubleValue("accompanimentVolume", .72), .72f);
    masterOutput.setGain(unitControl(performanceSettings->getDoubleValue("performanceVolume", .9), .9f));
    masterVolume.setValue(masterOutput.getGain(), juce::dontSendNotification);
    applyGlobalReverb();
    accompaniment.setVolume(webVideoVolume);
    masterVolume.setTextValueSuffix(utf8(" 倍"));
    masterVolume.onValueChange = [this] { setPerformanceVolume(static_cast<float>(masterVolume.getValue())); };
    addAndMakeVisible(masterVolume);
    masterVolumeLabel.setText(utf8("吹奏音量"), juce::dontSendNotification);
    masterVolumeLabel.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(masterVolumeLabel);
    recordingManagerButton.setButtonText(utf8("录音文件"));
    recordingManagerButton.onClick = [this] { showRecordingManager(); };
    addAndMakeVisible(recordingManagerButton);

    detectButton.onClick = [this] { showMidiSetup(); };
    addAndMakeVisible(detectButton);
    addAndMakeVisible(settingsButton);
    addAndMakeVisible(expressionButton);
    addAndMakeVisible(helpButton);

    bluetoothMidi.onChange = [this]
    {
        reconcileMidiInputs();
        const auto state = bluetoothMidi.snapshot();
        const auto rawId = state["connectedId"].toString();
        const auto id = rawId == desiredBluetoothId ? rawId : juce::String();
        // USB stays plug-and-play even while BLE discovery or connection is pending.
        midi.suspendAutomaticConnection(false);
        const auto epoch = static_cast<juce::int64>(state["portEpoch"]);
        if (id != activeBluetoothId || (id.isNotEmpty() && epoch != activeBluetoothEpoch))
        {
            bluetoothMidi.setReceiver({});
            if (id.isNotEmpty())
            {
                juce::String name;
                if (const auto* rows = state["devices"].getArray())
                    for (const auto& row : *rows) if (row["id"].toString() == id) name = row["name"].toString();
                midi.attachExternal("ble:" + id, name);
                bluetoothMidi.setReceiver([this](const juce::MidiMessage& message) { midi.acceptExternalMessage(message); });
            }
            else if (midi.isExternalConnected()) midi.disconnect();
            activeBluetoothId = id; activeBluetoothEpoch = epoch;
            lastWebStateAtMs = 0;
        }
        emitMidiConnectionState();
    };
    midi.refreshAndConnectFirstAvailable();
    audio.initialise();
    audio.applyBestInitialSetup();
    testSynth.setRecordingService(&recorder);
    if (!fengyin::VlcVideoSurface::supported()) testSynth.setAccompanimentService(&accompaniment);
    pluginHost.setRecordingService(&recorder);
    if (!fengyin::VlcVideoSurface::supported()) pluginHost.setAccompanimentService(&accompaniment);
    testSynth.setMasterOutputService(&masterOutput);
    pluginHost.setMasterOutputService(&masterOutput);
    videoPlayer.setAccompanimentService(&accompaniment);
    midi.setPerformanceSink(&testSynth);
    audio.getDeviceManager().addAudioCallback(&testSynth);
    audio.getDeviceManager().addAudioCallback(&voicePrompts);
    // 设备能力选择已完成；真实稳定性验证必须等软音源载入后再运行，
    // 否则空载 CPU/xrun 会对用户报出虚假的“优化完成”。
    refreshPresetChoices();
    refreshLicenseUi();
    if (! pluginCatalog.getPlugins().isEmpty()) refreshPluginChoices();
    applyTheme(Theme::neon);
    showPage(Page::play);
    setupWebInterface();
    // The transparent placeholder stays in JUCE's visible hierarchy. Native
    // video visibility is controlled solely by its explicit Win32 viewport.
    addAndMakeVisible(vlcVideo);
    // Discover dependencies on a fresh installation, without creating tones.
    // Discover later-installed plugins too; existing unchanged plugins use cache.
    pluginChoicesLoaded = false;
    pluginCatalog.startScan(pluginCatalog.getRecommendedVst3Paths(), pluginCatalog.needsDependencyRefresh());
    startTimerHz(30);
    // 网页主界面本身包含完整引导，不再启动会遮挡演奏页面的原生模态窗口。
    autoGuideShown = true;
    autoGuideAtMs = 0.0;
}

MainComponent::~MainComponent()
{
   #if defined(FENGYIN_SCORE_VOICE)
    scoreVoiceInput.reset();
   #endif
    ++stageRequest;
    pedal.close();
    stopTimer();
    bluetoothMidi.onChange = {};
    bluetoothMidi.shutdown();
    windowRecorder.stop();
    audio.getDeviceManager().removeAudioCallback(&voicePrompts);
    webVideoAudioExtractor.cancel();
    webVideoPlaybackCache.interrupt();
    pauseAccompaniment();
    vlcVideo.shutdown();
    onlineScorePlayer.reset();
    onlineScoreBrowser.reset();
    webInterface.reset();
    recorder.stop();
    midi.setPerformanceSink(nullptr);
    pluginHost.detach();
    stage.clear(audio.getDeviceManager());
    while(!retiringStageBanks.empty()) releaseNextStageLayer();
    audio.getDeviceManager().removeAudioCallback(&testSynth);
}

void MainComponent::showExitConfirmation(std::function<void()> fallback)
{
    if (!webInterfaceReady || !webInterface || !webInterface->isShowing())
    {
        fallback();
        return;
    }

    webInterface->evaluateJavascript("window.fengyinShowExitConfirmation?.() === true",
        [fallback = std::move(fallback)] (juce::WebBrowserComponent::EvaluationResult result)
        {
            const auto* value = result.getResult();
            if (value == nullptr || !static_cast<bool>(*value)) fallback();
        });
}

void MainComponent::setWebPresentationVisible(bool visible)
{
    // Both recording modes capture system output; video pins a whole display.
    // Hiding/minimising FengYin no longer invalidates the recording source.
    if (webPresentationVisible == visible) return;
    webPresentationVisible = visible;
    if (!visible)
    {
        if (onlineScoreBrowser) onlineScoreBrowser->setVisible(false);
        if (onlineScorePlayer) onlineScorePlayer->setVisible(false);
    }
    invalidateVlcViewport();
    lastWebStateAtMs = 0; // Restore gets a complete current snapshot, not stale deltas.
    if (webInterface && webInterfaceReady)
        webInterface->evaluateJavascript(visible ? "window.fengyinSetPresentationVisible?.(true);"
                                               : "window.fengyinSetPresentationVisible?.(false);");
}

void MainComponent::setupWebInterface()
{
    juce::addDefaultFormatsToManager(stageFormats);
    pluginHost.setStageSource(&stage);
    const auto matchesTechniqueInput = [this](const juce::var& payload)
    {
        const auto identifier = midi.getConnectedDeviceIdentifier();
        return identifier.isNotEmpty() && midi.getSnapshot().deviceConnected
            && payload.getProperty("deviceIdentifier", "").toString() == identifier
            && static_cast<juce::int64>(payload.getProperty("connectionGeneration", -1))
                == static_cast<juce::int64>(midi.getConnectionGeneration());
    };
    auto options = juce::WebBrowserComponent::Options{}
        .withBackend(juce::WebBrowserComponent::Options::Backend::webview2)
        .withWinWebView2Options(juce::WebBrowserComponent::Options::WinWebView2{}
            .withUserDataFolder(juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                .getChildFile("FengYin").getChildFile("WebView2"))
            .withStatusBarDisabled()
            .withBackgroundColour(juce::Colour(0xff07101d)))
        .withAppleWkWebViewOptions(juce::WebBrowserComponent::Options::AppleWkWebView{}
            .withAllowAccessToEnclosingDirectory(true))
        .withNativeIntegrationEnabled()
        .withInitialisationData("hasFavoriteStore", true)
        .withInitialisationData("onlineScoreDemo", true)
       #if defined(FENGYIN_SCORE_VOICE)
        .withInitialisationData("scoreVoiceInput", true)
        .withEventListener("scoreVoiceInput", [this](juce::var payload)
        {
            const auto id = payload.getProperty("id", {}).toString();
            const auto action = payload.getProperty("action", {}).toString();
            if (action == "start" || action == "prepare")
            {
                if (action == "start" && (id.isEmpty() || id.length() > 40))
                    return;
                if (!scoreVoiceInput)
                    scoreVoiceInput = std::make_unique<fengyin::score_demo::VoiceInput>(
                        [this](juce::String id, juce::String phase, juce::String text, juce::String notice)
                        {
                            if (webInterface)
                                webInterface->emitEventIfBrowserIsVisible("scoreVoiceState",
                                    fengyin::score_demo::object({{"id", id}, {"phase", phase},
                                                                 {"text", text}, {"notice", notice}}));
                        });
                if (action == "start") scoreVoiceInput->start(id);
               #if JUCE_WINDOWS
                else scoreVoiceInput->prepare();
               #endif
            }
            else if (scoreVoiceInput)
            {
                if (action == "release")
                    scoreVoiceInput->release(id);
                else if (action == "cancel")
                    scoreVoiceInput->cancel(id);
            }
        })
       #endif
        .withEventListener("saveToneFavorites", [this](juce::var value) {
            const auto ok = writeFavorites(value);
            if (!ok && webInterface)
                webInterface->emitEventIfBrowserIsVisible("editorResult", utf8("收藏写入失败，请检查磁盘空间或文件夹权限"));
        })
        .withEventListener("windowDragRegion", [this](juce::var payload) {
            if(onWindowDragRegionChanged)onWindowDragRegionChanged({
                juce::jlimit(0,getWidth(),static_cast<int>(payload.getProperty("x",0))),
                juce::jlimit(0,getHeight(),static_cast<int>(payload.getProperty("y",0))),
                juce::jlimit(0,getWidth(),static_cast<int>(payload.getProperty("width",0))),
                juce::jlimit(0,80,static_cast<int>(payload.getProperty("height",0)))});
        })
        .withEventListener("windowAction", [this](juce::var payload)
        {
            if (onWindowAction)
                onWindowAction(payload.getProperty("action", "").toString());
        })
        .withEventListener("setCompactMode", [this](juce::var payload)
        {
            requestCompactMode(static_cast<bool>(payload.getProperty("compact", false)));
        })
        .withEventListener("webReady", [this](juce::var payload)
        {
            webInterfaceReady = true;
            const auto file = favoriteFile();
            auto saved = juce::JSON::parse(file.loadFileAsString());
            if (file.existsAsFile() && !validFavorites(saved))
                webInterface->emitEventIfBrowserIsVisible("editorResult", utf8("原收藏记录无法读取，已保留原文件"));
            if (webInterface)
            {
                juce::DynamicObject::Ptr reply = new juce::DynamicObject();
                reply->setProperty("stored", file.existsAsFile());
                if (validFavorites(saved)) reply->setProperty("favorites", saved);
                webInterface->emitEventIfBrowserIsVisible("toneFavoritesLoaded", juce::var(reply.get()));
            }
            lastWebStateAtMs=0;
            videoWebSession=payload.getProperty("videoSession","").toString();
            invalidateVlcViewport();
            lastVlcStateAtMs=0;
            updateVlcPlayback();
            emitAudioSettingsState();
            emitSuperLowLatencyState();
        })
        .withEventListener("stageLoad",[this](juce::var v){if(isActivated)loadStagePlan(v);else sendStageResult(0,false,utf8("请先激活或开始试用"));})
        .withEventListener("stageVoiceMode",[this](juce::var v){
            stageVoiceMuted=bool(v["muted"]);
            if(stageVoiceMuted && recordingPromptPhase<=1){
                voicePrompts.stop();
                if(recordingPromptPhase==1)recordingPromptPhase=2;
            }
        })
        .withEventListener("stageControlMode",[this](juce::var v){stage.followChannel.store(v["mode"].toString()=="channel");})
        .withEventListener("stageStep",[this](juce::var v){if(stage.active())stage.step(int(v["direction"])<0?-1:1);})
        .withEventListener("stageLeave",[this](juce::var){leaveStage();})
        .withEventListener("stageGroup",[this](juce::var v){if(stage.active()){stage.select(int(v["group"]));lastWebStateAtMs=0;}})
        .withEventListener("stagePedalDevices",[this](juce::var){
            webInterface->emitEventIfBrowserIsVisible("stagePedals",fengyin::StagePedal::devices());
        })
        .withEventListener("stagePedalSetup",[this](juce::var v){
            auto device=v["device"].toString();
            midi.reservePedal(device);
            const bool ok=pedal.open(device,int(v.getProperty("prev",-1)),int(v.getProperty("next",-1)));
            if(!ok){juce::DynamicObject::Ptr msg=new juce::DynamicObject();msg->setProperty("ok",false);
                msg->setProperty("message",utf8("脚踏尚未连接，接好后请重新选择"));
                webInterface->emitEventIfBrowserIsVisible("stagePedalResult",juce::var(msg.get()));}
        })
        .withEventListener("stagePedalLearn",[this](juce::var v){pedal.learn.store(int(v["direction"])<0?-1:1);})
        .withEventListener("stageStoreRead",[this](juce::var){
            auto file=favoriteFile().getSiblingFile("performance-plans.json");
            webInterface->emitEventIfBrowserIsVisible("stageStored",juce::JSON::parse(file.loadFileAsString()));
        })
        .withEventListener("stageStoreWrite",[this](juce::var v){
            if(!v.isObject() || !v["plans"].isArray() || v["plans"].size()>512)return;
            auto file=favoriteFile().getSiblingFile("performance-plans.json");
            juce::TemporaryFile temp(file);
            auto data=juce::JSON::toString(v,true);
            if(data.length()>4000000 || file.getParentDirectory().createDirectory().failed()
                || !temp.getFile().replaceWithText(data) || !temp.overwriteTargetFileWithTemporary())
                webInterface->emitEventIfBrowserIsVisible("editorResult",utf8("演出方案保存失败，请检查磁盘空间"));
        })
        .withEventListener("midiConnection", [this](juce::var payload) { handleMidiConnectionAction(payload); })
        .withEventListener("requestBackendState",[this](juce::var){lastWebStateAtMs=0;})
        .withEventListener("scanPlugins", [this](juce::var) { if (isActivated) startPluginScan(); })
        .withEventListener("choosePluginFolder", [this](juce::var)
        {
            if (! isActivated || pluginCatalog.getProgress().scanning) return;
            pluginFolderChooser = std::make_unique<juce::FileChooser>(utf8("选择 VST3 音源所在文件夹"));
            const juce::Component::SafePointer<MainComponent> safeThis(this);
            pluginFolderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safeThis](const juce::FileChooser& chooser)
                {
                    if (safeThis == nullptr || ! chooser.getResult().isDirectory()) return;
                    safeThis->pluginCatalog.addScanPath(chooser.getResult());
                    safeThis->startPluginScan();
                });
        })
        .withEventListener("chooseKongLibrary", [this](juce::var)
        {
            if (! isActivated || pluginCatalog.getProgress().scanning) return;
            pluginFolderChooser = std::make_unique<juce::FileChooser>(utf8("选择空音设置中显示的音色库目录（包含 KAI 文件）"));
            const juce::Component::SafePointer<MainComponent> safeThis(this);
            pluginFolderChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safeThis](const juce::FileChooser& chooser)
                {
                    if (safeThis == nullptr || chooser.getResult() == juce::File()) return;
                    const auto success = safeThis->pluginCatalog.setKongLibraryPath(chooser.getResult());
                    if (safeThis->webInterface != nullptr)
                    {
                        auto message = std::make_unique<juce::DynamicObject>();
                        message->setProperty("success", success);
                        message->setProperty("message", success ? utf8("已记住空音音色库位置")
                            : utf8("未找到 KAI 文件或无法保存，请选择空音设置中显示的音色库文件夹"));
                        safeThis->webInterface->emitEventIfBrowserIsVisible("kongLibraryResult", juce::var(message.release()));
                    }
                });
        })
        .withEventListener("loadPlugin", [this](juce::var payload)
        {
            const auto index = static_cast<int>(payload.getProperty("index", -1));
            if (isActivated && juce::isPositiveAndBelow(index, cachedInstrumentPlugins.size()))
            {
                pluginSelector.setSelectedId(index + 1, juce::dontSendNotification);
                loadSelectedPlugin();
            }
        })
        .withEventListener("loadKongInstrument", [this](juce::var payload)
        {
            if (isActivated)
                loadKongInstrument(payload.getProperty("instrumentKey", {}).toString(),
                                   payload.getProperty("instrumentName", {}).toString());
        })
        .withEventListener("loadPublishedTone", [this](juce::var payload)
        {
            if (isActivated) loadPublishedTone(payload.getProperty("id", {}).toString());
        })
        .withEventListener("beginContainerInstrument", [this](juce::var payload)
        {
            if (isActivated && studioUnlocked)
                beginContainerInstrument(payload.getProperty("adapter", "kong-v3").toString());
        })
        .withEventListener("commitContainerInstrument", [this](juce::var payload)
        {
            if (isActivated && studioUnlocked)
                commitContainerInstrument(payload.getProperty("name", {}).toString().trim());
        })
        .withEventListener("cancelContainerInstrument", [this](juce::var)
        {
            cancelContainerInstrument();
        })
        .withEventListener("studioLogin", [this](juce::var payload)
        {
            studioUnlocked = isActivated && payload.getProperty("password", {}).toString() == "admin";
            if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioAuthResult", studioUnlocked);
        })
        .withEventListener("studioLogout", [this](juce::var)
        {
            if (pluginLoading || effectLoading) return;
            pluginHost.closePluginEditor(false);
            pluginHost.closePluginEditor(true);
            restoreToneBeforePresetEdit();
            studioUnlocked = false;
        })
        .withEventListener("studioExport", [this](juce::var payload)
        {
            if (studioUnlocked) exportStudioDraft(payload.getProperty("id", {}).toString());
        })
        .withEventListener("studioImport", [this](juce::var) { importStudioPackage(); })
        .withEventListener("studioEffectAction", [this](juce::var payload)
        {
            if (! studioUnlocked || pluginLoading || effectLoading) return;
            const int index = static_cast<int>(payload.getProperty("index", -1));
            const auto action = payload.getProperty("action", {}).toString();
            if (action == "open") pluginHost.showEffectEditor(index);
            else if (action == "remove") pluginHost.removeEffectAt(index);
            else if (action == "bypass") pluginHost.setEffectBypassedAt(index, static_cast<bool>(payload.getProperty("bypassed", false)));
            else if (action == "up") pluginHost.moveEffect(index, index - 1);
            else if (action == "down") pluginHost.moveEffect(index, index + 1);
        })
        .withEventListener("setMusicTempo", [this](juce::var payload)
        {
            const int mode=fengyin::MusicTempoPolicy::valid(static_cast<int>(payload.getProperty("mode",1)));
            midi.setMusicTempoMode(mode);pluginHost.setMusicTempoMode(mode);stage.setTempo(mode);
            masterOutput.setReverbPreDelay(fengyin::MusicTempoPolicy::forMode(mode).predelayMs);
        })
        .withEventListener("openPlugin", [this](juce::var)
        {
            const auto opened = isActivated && studioUnlocked && pluginHost.showPluginEditor(false);
            if (webInterface != nullptr)
                webInterface->emitEventIfBrowserIsVisible("editorResult", opened ? utf8("音源界面已打开") : utf8("请先加载一个音源"));
        })
        .withEventListener("loadEffect", [this](juce::var payload)
        {
            if (! studioUnlocked || pluginLoading) return;
            const auto index = static_cast<int>(payload.getProperty("index", -1));
            if (isActivated && juce::isPositiveAndBelow(index, cachedEffectPlugins.size()))
            {
                effectSelector.setSelectedId(index + 1, juce::dontSendNotification);
                loadSelectedEffect();
            }
        })
        .withEventListener("removeEffect", [this](juce::var) { if (isActivated && studioUnlocked) removeEffect(); })
        .withEventListener("openEffect", [this](juce::var)
        {
            const auto opened = isActivated && studioUnlocked && pluginHost.showPluginEditor(true);
            if (webInterface != nullptr)
                webInterface->emitEventIfBrowserIsVisible("editorResult", opened ? utf8("效果器界面已打开") : utf8("请先加载一个外部效果器"));
        })
        .withEventListener("savePreset", [this](juce::var) { if (isActivated && studioUnlocked && pluginHost.hasPlugin()) saveCurrentPreset(); })
        .withEventListener("loadPreset", [this](juce::var payload)
        {
            const auto index = static_cast<int>(payload.getProperty("index", -1));
            if (isActivated && juce::isPositiveAndBelow(index, cachedPresets.size()))
            {
                editingPresetId.clear();
                presetSelector.setSelectedId(index + 1, juce::dontSendNotification);
                loadSelectedPreset([this](bool success, const juce::String& message)
                {
                    if (webInterface == nullptr) return;
                    auto result = std::make_unique<juce::DynamicObject>();
                    result->setProperty("success", success);
                    result->setProperty("message", message);
                    webInterface->emitEventIfBrowserIsVisible("presetLoadResult", juce::var(result.release()));
                });
            }
        })
        .withEventListener("editPreset", [this](juce::var payload)
        {
            if (! studioUnlocked || pluginLoading) return;
            const auto index = static_cast<int>(payload.getProperty("index", -1));
            if (isActivated && juce::isPositiveAndBelow(index, cachedPresets.size()))
            {
                captureToneBeforePresetEdit();
                editingPresetId = cachedPresets.getReference(index).id;
                presetSelector.setSelectedId(index + 1, juce::dontSendNotification);
                loadSelectedPreset([this](bool success, const juce::String& message)
                {
                    if (! success) editingPresetId.clear();
                    if (webInterface == nullptr) return;
                    auto result = std::make_unique<juce::DynamicObject>();
                    result->setProperty("success", success);
                    result->setProperty("message", message);
                    webInterface->emitEventIfBrowserIsVisible("presetLoadResult", juce::var(result.release()));
                });
            }
        })
        .withEventListener("beginCustomTone", [this](juce::var)
        {
            if (! isActivated || ! studioUnlocked || pluginLoading) return;
            editingPresetId.clear();
            captureToneBeforePresetEdit();
        })
        .withEventListener("cancelPresetEdit", [this](juce::var)
        {
            editingPresetId.clear();
            restoreToneBeforePresetEdit();
        })
        .withEventListener("deletePreset", [this](juce::var payload)
        {
            const auto id = payload.getProperty("id", {}).toString();
            auto index = static_cast<int>(payload.getProperty("index", -1));
            if (id.isNotEmpty())
            {
                index = -1;
                for (int i = 0; i < cachedPresets.size(); ++i)
                    if (cachedPresets.getReference(i).id == id) { index = i; break; }
            }
            if (! juce::isPositiveAndBelow(index, cachedPresets.size())) return;
            const auto& preset = cachedPresets.getReference(index);
            if (! studioUnlocked && (preset.studioDraft || ! preset.published)) return;
            if (isActivated && juce::isPositiveAndBelow(index, cachedPresets.size()))
            {
                presetSelector.setSelectedId(index + 1, juce::dontSendNotification);
                deleteSelectedPreset();
            }
        })
        .withEventListener("setMasterVolume", [this](juce::var payload)
        {
            setPerformanceVolume(static_cast<float>(static_cast<double>(payload.getProperty("value", masterOutput.getGain()))));
        })
        .withEventListener("setTranspose", [this](juce::var payload)
        {
            if (isActivated)
                midi.setTransposeSemitones(static_cast<int>(payload.getProperty("semitones", 0)));
        })
        .withEventListener("setKeyTranspose", [this](juce::var payload)
        {
            if (isActivated && stage.active()) stage.setKey(int(payload["targetKey"]));
            else if (isActivated)
                midi.setTargetKey(static_cast<int>(payload.getProperty("targetKey", 0)));
        })
        .withEventListener("setOctaveShift", [this](juce::var payload)
        {
            if (isActivated && !stage.active())
                midi.setOctaveShift(static_cast<int>(payload.getProperty("octaves", 0)));
        })
        .withEventListener("setBreathSensitivity", [this](juce::var payload)
        {
            if (payload.getProperty("deviceIdentifier", "").toString() != midi.getConnectedDeviceIdentifier()
                || static_cast<juce::int64>(payload.getProperty("connectionGeneration", -1))
                    != static_cast<juce::int64>(midi.getConnectionGeneration())) return;
            const bool commit = static_cast<bool>(payload.getProperty("commit", true));
            midi.setBreathSensitivity(static_cast<int>(payload.getProperty("strength", 0)), commit);
            // Preview is already local and meters have their own lightweight
            // clock. Do not resend the complete library/settings on each drag.
            if (commit) lastWebStateAtMs = 0;
        })
        .withEventListener("setGrowlSensitivity", [this, matchesTechniqueInput](juce::var payload)
        {
            if (!matchesTechniqueInput(payload)) return;
            const auto value = payload.getProperty("sensitivity", "standard").toString();
            midi.setGrowlSensitivity(value == "easy" ? 0 : value == "hard" ? 2 : 1);
        })
        .withEventListener("copyMachineCode", [this](juce::var)
        {
            juce::SystemClipboard::copyTextToClipboard(machineCode);
        })
        .withEventListener("chooseVideo", [this](juce::var) { chooseVideoForWebInterface(); })
        .withEventListener("scoreLibrary", [this](juce::var payload) { handleScoreLibraryRequest(payload); })
        .withEventListener("onlineScoreRequest", [this](juce::var payload) { handleOnlineScoreRequest(payload); })
        .withEventListener("onlineScoreExpansion", [this](juce::var payload)
        {
            onlineScoreExpanded = static_cast<bool>(payload.getProperty("expanded", false));
        })
        .withEventListener("onlineScoreViewport", [this](juce::var payload) { updateOnlineScoreViewport(payload); })
        .withEventListener("nativeVideoViewport", [this](juce::var payload)
        {
            if (!fengyin::VlcVideoSurface::supported()) return;
            if(payload.getProperty("session","").toString()!=videoWebSession || videoWebSession.isEmpty())return;
            const bool visible=static_cast<bool>(payload.getProperty("visible",false));
            if(visible && static_cast<int>(payload.getProperty("generation",-1))!=webVideoGeneration)return;
            if(!vlcViewportGate.apply(static_cast<juce::int64>(payload.getProperty("epoch",-1)),
                static_cast<juce::int64>(payload.getProperty("revision",-1)),visible))return;
            if(!visible || !webPresentationVisible) {
                vlcViewportVisible=false;
                vlcVideo.updateViewport(vlcViewport,false);
                return;
            }
            // Browser CSS pixels are JUCE logical coordinates (zoom is locked).
            vlcViewport=juce::Rectangle<int>(
                static_cast<int>(payload.getProperty("x",0)),static_cast<int>(payload.getProperty("y",0)),
                juce::jlimit(0,getWidth(),static_cast<int>(payload.getProperty("width",0))),
                juce::jlimit(0,getHeight(),static_cast<int>(payload.getProperty("height",0)))).getIntersection(getLocalBounds());
            vlcViewportVisible=static_cast<bool>(payload.getProperty("visible",false));
            vlcVideo.updateViewport(vlcViewport,vlcViewportVisible && webPresentationVisible);
        })
        .withEventListener("setBendRange", [this](juce::var payload)
        {
            if (isActivated && ! pluginLoading) changeInstrumentBendRange(payload);
        })
        .withEventListener("setVideoPlaybackState", [this](juce::var payload)
        {
            if (static_cast<int>(payload.getProperty("generation", -1)) != webVideoGeneration) return;
            if (! isActivated && !scorePreviewPlayingFile)
            {
                pauseAccompaniment();
                return;
            }
            const bool wasPlaying = videoPlaybackActive;
            videoPlaybackActive = static_cast<bool>(payload.getProperty("playing", false));
            audioOutputSyncTicks = 0;
            if (videoPlaybackActive)
            {
                interruptIdleVideoPreparation();
                if (webVideoAudioReady && !wasPlaying)
                {
                    playAccompaniment();
                }
            }
            else
                pauseAccompaniment();
        })
        .withEventListener("syncVideoPlayback", [this](juce::var payload)
        {
            if (fengyin::VlcVideoSurface::supported()) return; // VLC is the only clock.
            if (static_cast<int>(payload.getProperty("generation", -1)) != webVideoGeneration) return;
            if (!webVideoAudioReady || webInterface == nullptr) return;
            // The audio transport is the clock. Browser frame stalls must not
            // rewind/seek the sound or invalidate its read-ahead buffer.
            webVideoPosition = accompaniment.getPosition();
            auto clock = std::make_unique<juce::DynamicObject>();
            clock->setProperty("generation", webVideoGeneration);
            clock->setProperty("seekRevision",webVideoSeekRevision);
            clock->setProperty("position", webVideoPosition);
            clock->setProperty("playing", videoPlaybackActive);
            clock->setProperty("finished", accompaniment.hasFinished());
            webInterface->emitEventIfBrowserIsVisible("videoPlaybackClock", juce::var(clock.release()));
        })
        .withEventListener("videoPlaybackMetrics", [this](juce::var payload)
        {
            if(!pluginHost.isStageTimingEnabled() || static_cast<int>(payload.getProperty("generation",-1))!=webVideoGeneration)return;
            juce::Logger::writeToLog("Video timing: fps="+juce::String(static_cast<double>(payload.getProperty("fps",0)),2)
                +" dropped="+juce::String(static_cast<int>(payload.getProperty("dropped",0)))
                +" width="+juce::String(static_cast<int>(payload.getProperty("width",0)))
                +" height="+juce::String(static_cast<int>(payload.getProperty("height",0)))
                +" proxy="+juce::String(static_cast<bool>(payload.getProperty("proxy",false))?1:0)
                +" corrections="+juce::String(static_cast<int>(payload.getProperty("clockCorrections",0))));
        })
        .withEventListener("seekVideo", [this](juce::var payload)
        {
            if (static_cast<int>(payload.getProperty("generation", -1)) != webVideoGeneration) return;
            const auto revision=static_cast<int>(payload.getProperty("seekRevision",0));
            if(revision<webVideoSeekRevision)return;
            webVideoSeekRevision=revision;
            webVideoPosition = static_cast<double>(payload.getProperty("position", 0.0));
            if (webVideoAudioReady) seekAccompaniment(webVideoPosition);
        })
        .withEventListener("setVideoVolume", [this](juce::var payload)
        {
            webVideoVolume = unitControl(double(payload.getProperty("value", webVideoVolume)), webVideoVolume);
            performanceSettings->setValue("accompanimentVolume", double(webVideoVolume));
            accompaniment.setVolume(webVideoVolume);
            if (auto* player=vlcVideo.player()) player->setVolume(webVideoVolume);
        })
        .withEventListener("setVideoRate", [this](juce::var payload)
        {
            if (static_cast<int>(payload.getProperty("generation", -1)) != webVideoGeneration) return;
            if (auto* player = vlcVideo.player())
                player->setRate(static_cast<float>(static_cast<double>(payload.getProperty("rate", 1.0))));
        })
        .withEventListener("setPerformanceEqualizer", [this](juce::var message)
        {
            if (!isActivated) return;
            masterOutput.practice().setEqualizer(int(message["high"]), int(message["mid"]), int(message["low"]));
        })
        .withEventListener("setMetronome", [this](juce::var message)
        {
            const bool enabled = isActivated && bool(message["running"]);
            masterOutput.practice().setMetronome(enabled, int(message["bpm"]), int(message["meter"]), int(message["volume"]));
        })
        .withEventListener("setPerformanceReverb", [this](juce::var payload)
        {
            globalReverb = unitControl(double(payload.getProperty("value", globalReverb)), globalReverb);
            performanceSettings->setValue("reverb", double(globalReverb));
            applyGlobalReverb();
        })
        .withEventListener("setToneStyle", [this](juce::var payload)
        {
            if (! isActivated || ! pluginHost.hasPlugin() || pluginHost.usesDjSource()) return;
            pluginHost.unloadEffect();
            const auto instrumentKey = currentInstrumentKey.isNotEmpty() ? currentInstrumentKey
                : utf8(fengyin::SwamPluginClassifier::instrumentKey(pluginHost.getPluginName().toStdString()));
            const auto style = fengyin::ToneStyleCatalog::find(instrumentKey,
                payload.getProperty("id", "natural").toString());
            currentToneStyleId = style.id;
            currentPresetDisplayName.clear();
            currentPresetId.clear();
            currentPresetIsCustom = false;
            currentBaseToneSettings = style.settings;
            masterOutput.setToneStyle(style.settings);
            currentSwamToneParameterCount = currentPluginBrand == "swam"
                ? pluginHost.applySwamToneProfile(style.swam) : 0;
            if (currentPluginBrand == "swam") pluginHost.applyExpressionAttackControl();
        })
        .withEventListener("setInstrumentModel", [this](juce::var payload)
        {
            if (! isActivated || ! studioUnlocked || currentPluginBrand != "swam" || ! pluginHost.hasPlugin()) return;
            const auto index = static_cast<int>(payload.getProperty("index", -1));
            if (! pluginHost.selectInstrumentModel(index)) return;
            applyCurrentSwamToneStyle();
            pluginStatus.setText(utf8("已切换乐器型号：") + pluginHost.getCurrentInstrumentModelName(),
                                 juce::dontSendNotification);
        })
        .withEventListener("previewCustomTone", [this](juce::var payload)
        {
            if (isActivated && studioUnlocked && pluginHost.hasPlugin() && !pluginLoading && !effectLoading) {
                masterOutput.setToneStyle(customToneSettingsFromPayload(payload));
                if(pluginHost.usesPerformanceReverb() && payload.hasProperty("reverb"))
                    pluginHost.setPerformanceReverbMix(static_cast<float>(static_cast<double>(payload["reverb"])/100.0));
            }
        })
        .withEventListener("cancelCustomTone", [this](juce::var)
        {
            if (pluginHost.hasPlugin()) {
                masterOutput.setToneStyle(currentBaseToneSettings);
                if(pluginHost.usesPerformanceReverb())pluginHost.setPerformanceReverbMix(currentBaseToneSettings.reverbMix);
            }
        })
        .withEventListener("saveCustomPreset", [this](juce::var payload)
        {
            if (! isActivated || ! studioUnlocked || pluginLoading || effectLoading || ! pluginHost.hasPlugin())
            {
                if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioSaveResult", juce::String());
                return;
            }
            studioInstrumentName = currentInstrumentChineseName;
            const auto name = payload.getProperty("name", {}).toString().trim();
            if (name.isEmpty() || name.length() > 10)
            {
                if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioSaveResult", juce::String());
                return;
            }
            const auto baseStyleId = payload.getProperty("baseStyleId", currentToneStyleId).toString();
            // Save the settings actually auditioned, not a potentially stale UI snapshot.
            const auto overwriteId = payload.getProperty("overwriteId", juce::String()).toString();
            for (const auto& existing : cachedPresets)
                if (existing.id == overwriteId && existing.customTone) editingPresetId = overwriteId;
            commitCustomPreset(name, baseStyleId, static_cast<bool>(payload.getProperty("publish", false)));
        })
        .withEventListener("requestAudioSettings", [this](juce::var) { emitAudioSettingsState(); })
        .withEventListener("applyAudioSettings", [this](juce::var payload) { applyAudioSettingsFromWeb(payload); })
        .withEventListener("requestSuperLowLatencyStatus", [this](juce::var) { emitSuperLowLatencyState(); })
        .withEventListener("startSuperLowLatencyOptimisation", [this](juce::var)
        {
            startSuperLowLatencyOptimisation(false);
        })
        .withEventListener("restoreOriginalAudioDriver", [this](juce::var)
        {
            startSuperLowLatencyOptimisation(true);
        })
        .withEventListener("beginBreathMatch", [this, matchesTechniqueInput](juce::var payload)
        {
            guidedMatchRequest = static_cast<int>(payload.getProperty("request", 0));
            if (!matchesTechniqueInput(payload))
            {
                emitGuidedMatch("disconnected");
                return;
            }
            startBreathDetection(midi.getConnectedDeviceIdentifier(), true);
        })
        .withEventListener("cancelBreathMatch", [this](juce::var payload)
        {
            if (!webBreathDetectionActive || guidedMatchRequest != static_cast<int>(payload.getProperty("request", -1))) return;
            midi.stopGuidedBreathMatch();
            breathDetectionActive = webBreathDetectionActive = false;
            guidedMatchWebPhase.clear();
            lastWebStateAtMs = 0;
        })
        .withEventListener("exportBreathMatchReport", [this](juce::var)
        {
            const auto directory = juce::File::getSpecialLocation(juce::File::userDesktopDirectory);
            auto file = directory.getNonexistentChildFile(utf8("风吟-匹配诊断-")
                + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S"), ".txt");
            auto report = midi.breathMatchReport();
            const auto output = audio.getStatus();
            report << "Audio output ready: " << (output.ready ? "yes" : "no")
                   << ", mode: " << output.deviceType << ", frames: " << output.bufferSize << "\n";
            const bool saved = directory.isDirectory() && file.replaceWithText(report, false, false, "\r\n");
            if (!saved) juce::SystemClipboard::copyTextToClipboard(report);
            if (webInterface != nullptr)
                webInterface->emitEventIfBrowserIsVisible("breathMatchReportResult", juce::var(saved
                    ? utf8("诊断已保存到桌面") : utf8("诊断已复制，可直接粘贴发送")));
        })
        .withEventListener("beginTechniqueLearn", [this, matchesTechniqueInput](juce::var payload)
        {
            const auto requestedId = payload.getProperty("techniqueId", {}).toString().toStdString();
            const auto requestedTechnique = requestedId.empty()
                ? static_cast<fengyin::PerformanceTechnique>(juce::jlimit(0, static_cast<int>(fengyin::PerformanceTechnique::count) - 1,
                                                                         static_cast<int>(payload.getProperty("technique", 0))))
                : fengyin::techniqueFromId(requestedId);
            if (requestedTechnique == fengyin::PerformanceTechnique::count) return;
            if (requestedTechnique!=fengyin::PerformanceTechnique::vibrato && requestedTechnique!=fengyin::PerformanceTechnique::growl && requestedTechnique!=fengyin::PerformanceTechnique::mute) return;
            const auto technique = static_cast<int>(requestedTechnique);
            if (! midi.getSnapshot().deviceConnected)
            {
                if (webInterface != nullptr)
                {
                    auto result = std::make_unique<juce::DynamicObject>();
                    result->setProperty("success", false);
                    result->setProperty("message", utf8("请先连接电吹管"));
                    webInterface->emitEventIfBrowserIsVisible("techniqueLearnResult", juce::var(result.release()));
                }
                return;
            }
            if (!matchesTechniqueInput(payload)) return;
            activeTechniqueLearn = technique;
            techniqueLearnConnectionGeneration = midi.getConnectionGeneration();
            pendingTechniqueToggle = static_cast<bool>(payload.getProperty("toggle", false));
            techniqueLearnEndsAtMs = juce::Time::getMillisecondCounterHiRes() + 10000.0;
            midi.beginTechniqueLearn(static_cast<fengyin::PerformanceTechnique>(technique));
        })
        .withEventListener("setTechniqueConfiguration", [this, matchesTechniqueInput](juce::var payload)
        {
            if (!matchesTechniqueInput(payload)) return;
            const auto target = fengyin::techniqueFromId(payload.getProperty("techniqueId", {}).toString().toStdString());
            if (target == fengyin::PerformanceTechnique::count) return;
            if (target!=fengyin::PerformanceTechnique::vibrato && target!=fengyin::PerformanceTechnique::growl && target!=fengyin::PerformanceTechnique::mute) return;
            const auto modeText = payload.getProperty("mode", "auto").toString();
            auto mode = fengyin::TechniqueControlMode::automatic;
            if (modeText == "breath") mode = fengyin::TechniqueControlMode::breath;
            else if (modeText == "hardware") mode = fengyin::TechniqueControlMode::hardware;
            else if (modeText == "hybrid") mode = fengyin::TechniqueControlMode::hybrid;
            else if (modeText == "off") mode = fengyin::TechniqueControlMode::off;
            if (target == fengyin::PerformanceTechnique::mute && mode != fengyin::TechniqueControlMode::off)
                mode = fengyin::TechniqueControlMode::hardware;
            midi.setTechniquePreference(target, mode, static_cast<float>(double(payload.getProperty("strength", 0.5))));
        })
        .withEventListener("cancelTechniqueLearn", [this](juce::var)
        {
            midi.cancelTechniqueLearn();
            activeTechniqueLearn = -1;
            techniqueLearnEndsAtMs = 0.0;
        })
        .withEventListener("removeTechniqueMapping", [this, matchesTechniqueInput](juce::var payload)
        {
            if (!matchesTechniqueInput(payload)) return;
            const auto technique = static_cast<int>(payload.getProperty("technique", 0));
            midi.cancelTechniqueLearn();
            activeTechniqueLearn=-1;
            techniqueLearnEndsAtMs=0;
            for (auto mapping : midi.getTechniqueMappings())
                if (static_cast<int>(mapping.technique) == technique)
                {
                    mapping.sourceType=fengyin::TechniqueSourceType::none;
                    mapping.sourceNumber=-1;
                    mapping.toggle=false;
                    midi.setTechniqueBinding(mapping);
                    break;
                }
        })
        .withEventListener("setBuiltinEffects", [this](juce::var payload)
        {
            masterOutput.setEqTone(static_cast<float>(static_cast<double>(payload.getProperty("eq", 0.2))));
            masterOutput.setWarmth(static_cast<float>(static_cast<double>(payload.getProperty("warmth", masterOutput.getWarmth()))));
            if(!pluginLoading && !effectLoading) {
                const auto mix=static_cast<float>(static_cast<double>(payload.getProperty("reverb", 0.28)));
                if(pluginHost.usesPerformanceReverb())pluginHost.setPerformanceReverbMix(mix);
                else masterOutput.setReverbMix(mix);
            }
        })
        .withEventListener("showMidiSetup", [this](juce::var) { showMidiSetup(); })
        .withEventListener("showExpressionSettings", [this](juce::var) { showExpressionSettings(); })
        .withEventListener("showAudioSettings", [this](juce::var) { showDeviceSettings(); })
        .withEventListener("configureAsio4All", [this](juce::var)
        {
            const auto message = audio.configureAsio4All();
            if (webInterface) webInterface->emitEventIfBrowserIsVisible("editorResult", message);
        })
        .withEventListener("downloadAsio4All", [](juce::var) { juce::URL("https://asio4all.org/download/").launchInDefaultBrowser(); })
        .withEventListener("downloadVBCable", [](juce::var) { juce::URL("https://vb-audio.com/Cable/").launchInDefaultBrowser(); })
        .withEventListener("testEngineOutput", [this](juce::var)
        {
            const auto message = audio.requestEngineTestTone();
            if (webInterface) webInterface->emitEventIfBrowserIsVisible("editorResult", message);
        })
        .withEventListener("exportAudioPathDiagnostic", [this](juce::var)
        {
            const auto folder = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FengYin");
            const auto destination = juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
                .getNonexistentChildFile(utf8("风吟音频链路诊断-") + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S"), ".txt");
            const auto contents = juce::String("FengYin audio-path diagnostic v1\nExported: ")
                + juce::Time::getCurrentTime().toISO8601(true)
                + "\n=== App source (pre built-in effects) ===\n"
                + folder.getChildFile("audio-source-diagnostic.log").loadFileAsString()
                + "\n=== Engine and Windows endpoint sessions ===\n"
                + folder.getChildFile("audio-engine.log").loadFileAsString();
            const auto ok = destination.replaceWithText(contents);
            if (ok) destination.revealToUser();
            if (webInterface) webInterface->emitEventIfBrowserIsVisible("editorResult",
                ok ? utf8("诊断已保存到桌面，请将文本文件发给我。") : utf8("诊断导出失败，请检查桌面写入权限。"));
        })
        .withEventListener("playVoice", [this](juce::var payload) {
            interruptIdleVideoPreparation();
            const auto id=payload.getProperty("id",juce::String()).toString();
            const int token=payload.getProperty("token",0);
            int size=0;
            const auto* data=BinaryData::getNamedResource((id+"_wav").toRawUTF8(),size);
            const auto gain=static_cast<float>(payload.getProperty("volume",.45));
            if(stageVoiceMuted || stage.active() || token<=0 || !data || recorder.isRecording() || windowRecorder.busy() || !voicePrompts.play(data,size,token,gain))
                if(webInterface)webInterface->emitEventIfBrowserIsVisible("voiceFinished",-token);
        })
        .withEventListener("stopVoice", [this](juce::var) {if(recordingPromptPhase==0)voicePrompts.stop();})
        .withEventListener("toggleRecording", [this](juce::var payload) {
            recordingAnnouncementsEnabled=!stageVoiceMuted && !stage.active() && static_cast<bool>(payload.getProperty("announce",true));
            recordingPromptVolume=juce::jlimit(0.f,.7f,static_cast<float>(payload.getProperty("volume",.45)));
            if(isActivated || recorder.isRecording() || windowRecorder.busy())toggleRecording();
        })
        .withEventListener("toggleScreenRecording", [this](juce::var payload) {
            recordingAnnouncementsEnabled=!stageVoiceMuted && !stage.active() && static_cast<bool>(payload.getProperty("announce",true));
            recordingPromptVolume=juce::jlimit(0.f,.7f,static_cast<float>(payload.getProperty("volume",.45)));
            toggleScreenRecording();
        })
        .withEventListener("cancelRecordingPreparation", [this](juce::var) {
            if (!windowRecorder.busy() || windowRecorder.recording()
                || windowRecorder.stopping() || windowRecorder.needsVideoGeneration()) return;
            voicePrompts.stop();
            recordingPromptPhase = 0;
            windowRecorder.stop();
            updateRecordingPerformanceGate();
            lastWebStateAtMs = 0;
        })
        .withEventListener("resumeScreenRecording", [this](juce::var) {resumeScreenRecording();})
        .withEventListener("chooseRecordingLocation", [this](juce::var) { chooseRecordingLocation(); })
        .withEventListener("openPreviousRecordingLocation", [this](juce::var)
        {
            const auto path = performanceSettings->getValue("previousRecordingLocation");
            if (juce::File::isAbsolutePath(path) && juce::File(path).isDirectory())
                juce::File(path).revealToUser();
            else if (webInterface) webInterface->emitEventIfBrowserIsVisible(
                "editorResult", utf8("找不到上次的保存位置，请检查磁盘是否已连接。"));
        })
        .withEventListener("showRecordings", [this](juce::var)
        {
            const auto folder = fengyin::RecordingPaths::root();
            if (folder.isDirectory() || fengyin::RecordingPaths::ensureFolders()) folder.revealToUser();
            else if (webInterface) webInterface->emitEventIfBrowserIsVisible(
                "editorResult", utf8("无法打开录制保存位置，请检查磁盘是否已连接。"));
        })
        .withEventListener("activate", [this](juce::var payload)
        {
            const auto status = license.activate(payload.getProperty("code", juce::String()).toString());
            refreshLicenseUi();
            emitLicenseState(status);
        })
        .withEventListener("startTrial", [this](juce::var)
        {
            const auto status = license.startTrial();
            refreshLicenseUi();
            emitLicenseState(status);
        })
        .withEventListener("showActivation", [this](juce::var) { showActivationDialog(); })
        .withResourceProvider([](const juce::String& path) { return getWebResource(path); });

    webInterface = std::make_unique<juce::WebBrowserComponent>(options);
    vlcVideo.setWebViewCompanion(webInterface.get());
    addAndMakeVisible(*webInterface);
    // The component may have received its first resized() callback before the browser existed.
    // Give WebView2 a real viewport immediately so the legacy native UI never appears at startup.
    webInterface->setBounds(getLocalBounds());
    const auto localInterface = prepareLocalWebInterface();
    webInterface->goToURL(localInterface.existsAsFile()
        ? juce::URL(localInterface).toString(false)
        : juce::WebBrowserComponent::getResourceProviderRoot());
    webInterface->toFront(false);
}

juce::File MainComponent::prepareLocalWebInterface()
{
    const auto root = scoreWebRuntimeRoot();
    juce::StringArray files {
        "prototype/index.html", "prototype/styles.css", "prototype/mountain.webp", "prototype/dunhuang.webp", "prototype/midnight.webp", "prototype/rain.webp", "prototype/begonia.webp", "prototype/note.webp", "prototype/word.webp", "prototype/performance-themes.css", "prototype/app.js", "prototype/pinyin-pro.js", "prototype/stage.js", "prototype/voice-catalog.js", "prototype/voice-guide.js", "assets/fengyin-app-icon.png"
    };
    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
    {
        const juce::String filename(BinaryData::originalFilenames[i]);
        if (filename.startsWith("instrument_") && filename.endsWith(".png"))
            files.add("assets/instruments/" + filename);
    }
    for (const auto& relative : files)
    {
        const auto resourcePath = relative.startsWith("prototype/") ? relative.fromFirstOccurrenceOf("prototype/", false, false) : relative;
        const auto resource = getWebResource("/" + resourcePath);
        if (! resource.has_value()) return {};
        const auto destination = root.getChildFile(relative);
        destination.getParentDirectory().createDirectory();
        if (! destination.replaceWithData(resource->data.data(), resource->data.size())) return {};
    }
    return root.getChildFile("prototype").getChildFile("index.html");
}

bool MainComponent::dismissOnlineScoreExpansion()
{
    if (!onlineScoreExpanded || !webInterface) return false;
    webInterface->emitEventIfBrowserIsVisible("onlineScoreEscape", {});
    return true;
}

void MainComponent::updateOnlineScoreViewport(juce::var payload, bool opening)
{
    onlineScoreViewport = std::move(payload);
    auto* browser = onlineScorePlayerUrl.isEmpty() ? onlineScoreBrowser.get() : onlineScorePlayer.get();
    if (browser == nullptr) return;

    const auto visible = webPresentationVisible && onlineScoreRequest > 0
        && static_cast<bool>(onlineScoreViewport.getProperty("visible", false));
    if (visible)
    {
        const auto bounds = juce::Rectangle<int>(
            static_cast<int>(onlineScoreViewport.getProperty("x", 0)), static_cast<int>(onlineScoreViewport.getProperty("y", 0)),
            juce::jlimit(0, getWidth(), static_cast<int>(onlineScoreViewport.getProperty("width", 0))),
            juce::jlimit(0, getHeight(), static_cast<int>(onlineScoreViewport.getProperty("height", 0))))
            .getIntersection(getLocalBounds());
        browser->setBounds(bounds);
        browser->setPageFit(static_cast<bool>(onlineScoreViewport.getProperty("fitPage", false)));
        browser->setVisible(!bounds.isEmpty() && (opening || !browser->hasLoadError()));
        browser->toFront(false);
        browser->raiseNativeHost();
    }
    else browser->setVisible(false);
}

void MainComponent::openOnlineScorePlayer(const juce::String& url, int request)
{
    if (onlineScoreBrowser == nullptr || request != onlineScoreRequest || !onlineScorePlayerUrl.isEmpty())
        return;

    if (!onlineScorePlayer)
    {
        onlineScorePlayer = std::make_unique<fengyin::score_demo::Browser>(
            [this](const juce::String& event, const juce::var& value)
            {
                if (webInterface && onlineScorePlayerUrl.isNotEmpty())
                    webInterface->emitEventIfBrowserIsVisible(event, value);
            });
        addChildComponent(*onlineScorePlayer);
    }
    onlineScoreBrowser->setVisible(false);
    onlineScorePlayerUrl = url;
    updateOnlineScoreViewport(onlineScoreViewport, true);
    if (webInterface)
        webInterface->emitEventIfBrowserIsVisible("onlineScorePage",
            fengyin::score_demo::object({{"request", request}, {"ready", true}, {"playing", true},
                                         {"loading", true}, {"playerUrl", url}}));
    onlineScorePlayer->open(url, false, request, true);
}

void MainComponent::closeOnlineScorePlayer()
{
    if (onlineScorePlayerUrl.isEmpty()) return;
    onlineScorePlayerUrl.clear();
    onlineScorePlayer->clear();
}

void MainComponent::handleOnlineScoreRequest(juce::var payload)
{
    const auto kind = payload.getProperty("kind", "").toString();
    if (kind == "stop")
    {
        onlineScoreRequest = 0;
        closeOnlineScorePlayer();
        if (onlineScoreBrowser) onlineScoreBrowser->clear();
        return;
    }

    const auto request = static_cast<int>(payload.getProperty("request", 0));
    if (request <= 0) return;
    if (kind == "returnToResults" || kind == "retryPlayer")
    {
        if (request != onlineScoreRequest || !onlineScoreBrowser || onlineScorePlayerUrl.isEmpty())
            return;
        const auto playerUrl = onlineScorePlayerUrl;
        closeOnlineScorePlayer();
        if (kind == "retryPlayer")
        {
            onlineScoreViewport = payload.getProperty("viewport", {});
            openOnlineScorePlayer(playerUrl, request);
        }
        else
        {
            updateOnlineScoreViewport(payload.getProperty("viewport", {}), true);
            onlineScoreBrowser->showPreservedResults();
        }
        return;
    }

    const auto source = payload.getProperty("source", "").toString();
    const auto url = kind == "login" ? fengyin::score_demo::loginUrl(source)
                      : kind == "siteSearch" ? fengyin::score_demo::siteSearchUrl(source, payload.getProperty("query", "").toString())
                      : juce::String();
    if (url.isEmpty())
    {
        if (webInterface) webInterface->emitEventIfBrowserIsVisible("onlineScorePage",
            fengyin::score_demo::object({{"request", request}, {"ready", false}, {"message", utf8("搜索内容无效，请重新输入。")}}));
        return;
    }
    juce::Logger::writeToLog("Online score request " + juce::String(request)
        + " kind=" + kind + " site=" + source);
    closeOnlineScorePlayer();
    if (!onlineScoreBrowser)
    {
        onlineScoreBrowser = std::make_unique<fengyin::score_demo::Browser>(
            [this](const juce::String& event, const juce::var& value)
            {
                if (webInterface && onlineScorePlayerUrl.isEmpty())
                    webInterface->emitEventIfBrowserIsVisible(event, value);
            },
            [this](const juce::String& playerUrl, int requestId)
            {
                openOnlineScorePlayer(playerUrl, requestId);
            });
        addChildComponent(*onlineScoreBrowser);
    }
    onlineScoreRequest = request;
    updateOnlineScoreViewport(payload.getProperty("viewport", {}), true);
    onlineScoreBrowser->open(url, kind == "siteSearch", request);
}

void MainComponent::sendScoreLibrary(const juce::String& status, const juce::String& message)
{
    if (webInterface)
        webInterface->emitEventIfBrowserIsVisible("scoreLibraryState", scoreLibrary.snapshot(status, message));
}

void MainComponent::scanScoreLibrary()
{
    const auto directory = scoreLibrary.directory;
    scoreLibrary.files.clear();
    const auto revision = ++scoreLibrary.revision;
    if (directory == juce::File())
    {
        scoreLibrary.scanned = false;
        scoreLibrary.scanning = false;
        sendScoreLibrary("unconfigured");
        return;
    }

    scoreLibrary.scanning = true;
    sendScoreLibrary("loading");
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    juce::Thread::launch([safe, directory, revision]
    {
        const bool readable = directory.isDirectory() && directory.hasReadAccess();
        auto files = readable ? fengyin::score_demo::LocalLibrary::scan(directory)
                              : fengyin::score_demo::LocalLibrary::Files{};
        juce::MessageManager::callAsync([safe, revision, readable, found = std::move(files)]() mutable
        {
            if (!safe || revision != safe->scoreLibrary.revision) return;
            safe->scoreLibrary.files = std::move(found);
            safe->scoreLibrary.scanned = readable;
            safe->scoreLibrary.scanning = false;
            safe->sendScoreLibrary(readable ? "ready" : "missing");
        });
    });
}

void MainComponent::handleScoreLibraryRequest(juce::var payload)
{
    const auto action = payload.getProperty("action", {}).toString();
    if (action == "state" || action == "refresh")
    {
        if (scoreLibrary.scanning) sendScoreLibrary("loading");
        else if (action == "refresh" || !scoreLibrary.scanned) scanScoreLibrary();
        else sendScoreLibrary("ready");
        return;
    }

    if (action == "chooseDirectory")
    {
        if (scoreDirectoryChooser) return;
        auto start = scoreLibrary.directory;
        if (!start.isDirectory()) start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        scoreDirectoryChooser = std::make_unique<juce::FileChooser>(utf8("选择本地曲库文件夹"), start, juce::String());
        const auto safe = juce::Component::SafePointer<MainComponent>(this);
        scoreDirectoryChooser->launchAsync(juce::FileBrowserComponent::openMode
            | juce::FileBrowserComponent::canSelectDirectories, [safe](const juce::FileChooser& chooser)
        {
            if (!safe) return;
            const auto selected = chooser.getResult();
            juce::MessageManager::callAsync([safe] { if (safe) safe->scoreDirectoryChooser.reset(); });
            if (!selected.isDirectory()) return;
            const auto previous = safe->scoreLibrary.directory;
            safe->scoreLibrary.directory = selected;
            if (!safe->scoreLibrary.save())
            {
                safe->scoreLibrary.directory = previous;
                if (safe->webInterface) safe->webInterface->emitEventIfBrowserIsVisible(
                    "scoreLibraryError", utf8("未能保存曲库路径，请重试。"));
                return;
            }
            safe->scanScoreLibrary();
        });
        return;
    }

    if (static_cast<int>(payload.getProperty("revision", -1)) != scoreLibrary.revision) return;
    const auto found = scoreLibrary.files.find(payload.getProperty("id", {}).toString());
    if (found == scoreLibrary.files.end()) return;
    const auto& file = found->second;
    if (action == "favorite")
    {
        const auto path = file.getFullPathName();
        const auto previous = scoreLibrary.favorites;
        if (static_cast<bool>(payload.getProperty("favorite", false))) scoreLibrary.favorites.addIfNotAlreadyThere(path);
        else scoreLibrary.favorites.removeString(path);
        const auto saved = scoreLibrary.save();
        if (!saved) scoreLibrary.favorites = previous;
        if (webInterface) webInterface->emitEventIfBrowserIsVisible("scoreLibraryFavorite",
            fengyin::score_demo::object({{"id", found->first}, {"revision", scoreLibrary.revision}, {"saved", saved},
                                         {"favorite", scoreLibrary.favorites.contains(path)}}));
    }
    else if (action == "play")
    {
        const auto request = static_cast<int>(payload.getProperty("request", 0));
        if (request <= 0) return;
        if (file.existsAsFile() && !file.isSymbolicLink()) openScorePreviewVideo(file, request);
        else if (webInterface) webInterface->emitEventIfBrowserIsVisible("scoreLibraryError", utf8("找不到这段视频，请重新打开本地曲库。"));
    }
}

void MainComponent::chooseVideoForWebInterface()
{
    const auto safeThis = juce::Component::SafePointer<MainComponent>(this);
    webVideoChooser.open([safeThis](juce::File file)
        {
            if (safeThis == nullptr) return;
            if (file.existsAsFile()) safeThis->openScorePreviewVideo(file);
        }, [safeThis](juce::String message)
        {
            if (safeThis && safeThis->webInterface) safeThis->webInterface->emitEventIfBrowserIsVisible("editorResult", message);
        });
}

void MainComponent::openScorePreviewVideo(const juce::File& file, int request)
{
   #if JUCE_MAC
    // WKWebView reads only inside the application's local interface directory.
    // Link the selected file there when possible; other volumes need one temporary copy.
    const auto revision = ++scorePreviewRevision;
    const auto directory = scoreWebRuntimeRoot().getChildFile("prototype").getChildFile("score-preview-media");
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    juce::Thread::launch([safe, file, request, revision, directory]
    {
        auto temporary = std::make_shared<juce::TemporaryFile>(directory.getChildFile("video" + file.getFileExtension()));
        const auto playable = temporary->getFile();
        const auto ready = directory.createDirectory() &&
            (::link(file.getFullPathName().toRawUTF8(), playable.getFullPathName().toRawUTF8()) == 0
             || file.copyFileTo(playable));
        juce::MessageManager::callAsync([safe, file, playable, request, revision, ready, temp = std::move(temporary)]
        {
            if (!safe || revision != safe->scorePreviewRevision) return;
            if (!ready)
            {
                if (safe->webInterface) safe->webInterface->emitEventIfBrowserIsVisible(
                    "scoreLibraryError", utf8("无法打开这段视频，请检查文件权限或可用磁盘空间。"));
                return;
            }
            safe->scoreBrowserMedia = temp;
            safe->loadVideoForWebInterface(file, request, true, playable);
        });
    });
   #else
    loadVideoForWebInterface(file, request, true);
   #endif
}

void MainComponent::loadVideoForWebInterface(const juce::File& file, int scorePlayRequest, bool scorePreview,
                                            const juce::File& browserFile)
{
    scorePreviewPlayingFile = scorePreview;
   #if JUCE_MAC
    const bool browserAudioPreview = scorePreview;
   #else
    const bool browserAudioPreview = false;
   #endif
    const auto generation = ++webVideoGeneration;
    webVideoSeekRevision=0;
    videoPlaybackActive = false;
    webVideoAudioExtractor.cancel();
    webVideoPlaybackCache.interrupt();
    webVideoProxyReady = juce::File();
    webVideoProxyAttempted = false;
    webVideoPrepareAfterMs = juce::Time::getMillisecondCounterHiRes()+3000.0;
    accompaniment.unload();
    webVideoFile = file;
    webVideoPosition = 0.0;
    webVideoAudioReady = false;
    if(fengyin::VlcVideoSurface::supported())invalidateVlcViewport();

    if (webInterface != nullptr)
    {
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("url", juce::URL(browserFile == juce::File() ? file : browserFile).toString(false));
        result->setProperty("name", file.getFileName());
        result->setProperty("generation", generation);
        result->setProperty("scorePlayRequest", scorePlayRequest);
        result->setProperty("browserAudioPreview", browserAudioPreview);
        result->setProperty("engine", fengyin::VlcVideoSurface::supported() ? "vlc" : "legacy");
        webInterface->emitEventIfBrowserIsVisible("videoSelected", juce::var(result.release()));
    }

    // The standalone macOS preview uses the original video soundtrack in WebKit.
    // Windows continues through the existing native accompaniment transport.
    if (browserAudioPreview) return;

    if (fengyin::VlcVideoSurface::supported())
    {
        // Do not extract a WAV, decode in WebView2, or prepare proxy files.
        // VLC's own audio output remains independent of the live instrument.
        if (!vlcVideo.initialise())
        { emitVideoAudioState(false,utf8("无法创建 VLC 播放窗口，请重新启动风吟")); return; }
        vlcVideo.player()->setVolume(webVideoVolume);
        vlcVideo.player()->load(file.getFullPathName().toStdString(),generation);
        vlcVideo.updateViewport(vlcViewport,vlcViewportVisible && webPresentationVisible);
        lastVlcStateAtMs=0;
        return;
    }

    if (accompaniment.loadForVideo(file))
    {
        accompaniment.setVolume(webVideoVolume);
        webVideoAudioReady = true;
        emitVideoAudioState(true, utf8("伴奏声音已进入风吟混音与录音"));
        return;
    }

    emitVideoAudioState(false, utf8("正在准备伴奏音轨，请稍候…"));
    webVideoAudioExtractor.extractAsync(file,
        [safeThis = juce::Component::SafePointer<MainComponent>(this), file, generation](bool success, const juce::File& audioFile, const juce::String& error)
        {
            if (safeThis == nullptr || safeThis->webVideoGeneration != generation || safeThis->webVideoFile != file) return;
            const auto loaded = success && safeThis->accompaniment.loadAudioFile(audioFile);
            safeThis->webVideoAudioReady = loaded;
            if (loaded)
            {
                safeThis->accompaniment.setVolume(safeThis->webVideoVolume);
                safeThis->accompaniment.setPosition(safeThis->webVideoPosition);
                if (safeThis->videoPlaybackActive) safeThis->accompaniment.play();
                safeThis->emitVideoAudioState(true, utf8("伴奏声音已进入风吟混音与录音"));
            }
            else
                safeThis->emitVideoAudioState(false, error.isNotEmpty() ? error : utf8("无法读取视频中的伴奏音轨"));
        });
}

void MainComponent::emitVideoAudioState(bool ready, const juce::String& message)
{
    if (webInterface == nullptr) return;
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty("ready", ready);
    result->setProperty("generation", webVideoGeneration);
    result->setProperty("message", message);
    webInterface->emitEventIfBrowserIsVisible("videoAudioState", juce::var(result.release()));
}

void MainComponent::updateIdleVideoPreparation()
{
    if (fengyin::VlcVideoSurface::supported()) return;
    const auto now=juce::Time::getMillisecondCounterHiRes();
    const bool busy=videoPlaybackActive || recorder.isRecording() || windowRecorder.busy()
        || snapshot.breath>.01f || snapshot.lastNote>=0 || pluginLoading || effectLoading
        || pluginHost.warmingContainerCount()>0
        || pluginCatalog.getProgress().scanning;
    if(busy) {
        interruptIdleVideoPreparation();return;
    }
    if(now<webVideoPrepareAfterMs || !isActivated || !webVideoAudioReady || webVideoFile==juce::File())return;
    if(webVideoProxyReady.existsAsFile()) {
        if(webInterface && webPresentationVisible && webInterfaceReady) {
            auto result=std::make_unique<juce::DynamicObject>();
            result->setProperty("generation",webVideoGeneration);
            result->setProperty("url",juce::URL(webVideoProxyReady).toString(false));
            webInterface->emitEventIfBrowserIsVisible("videoPlaybackPrepared",juce::var(result.release()));
            webVideoProxyReady=juce::File();
        }
        return;
    }
    if(webVideoProxyAttempted || webVideoPlaybackCache.busy())return;
    webVideoProxyAttempted=true;
    const auto generation=webVideoGeneration;
    webVideoPlaybackCache.prepare(webVideoAudioExtractor.getExecutable(),webVideoFile,
        [safeThis=juce::Component::SafePointer<MainComponent>(this),generation](const juce::File& file){
            if(safeThis && safeThis->webVideoGeneration==generation && file.existsAsFile()) {
                safeThis->webVideoProxyReady=file;
                juce::Logger::writeToLog("Idle video playback cache ready (audio unchanged)");
            }
        });
}

void MainComponent::pauseAccompaniment()
{
    if (auto* player=vlcVideo.player()) player->setPlaying(false);
    else accompaniment.pause();
}
void MainComponent::playAccompaniment()
{
    if (auto* player=vlcVideo.player()) player->setPlaying(true);
    else accompaniment.play();
}
double MainComponent::accompanimentPosition() const
{
    return fengyin::VlcVideoSurface::supported() ? vlcVideo.getState().position : accompaniment.getPosition();
}
bool MainComponent::accompanimentFinished() const
{
    return fengyin::VlcVideoSurface::supported() ? vlcVideo.getState().finished : accompaniment.hasFinished();
}
void MainComponent::seekAccompaniment(double seconds)
{
    if(auto* player=vlcVideo.player())player->seek(seconds,webVideoSeekRevision);
    else accompaniment.setPosition(seconds);
}
void MainComponent::invalidateVlcViewport()
{
    vlcViewportGate.invalidate();
    vlcViewportVisible=false;
    vlcVideo.updateViewport(vlcViewport,false);
    lastVlcStateAtMs=0;
    if(webInterface && webInterfaceReady) {
        auto event=std::make_unique<juce::DynamicObject>();
        event->setProperty("session",videoWebSession);
        event->setProperty("epoch",static_cast<juce::int64>(vlcViewportGate.currentEpoch()));
        webInterface->emitEventIfBrowserIsVisible("nativeVideoViewportReset",juce::var(event.release()));
    }
}

void MainComponent::updateVlcPlayback()
{
    if(!fengyin::VlcVideoSurface::supported() || !vlcVideo.player())return;
    const auto now=juce::Time::getMillisecondCounterHiRes();
    if(now-lastVlcStateAtMs<200)return;
    lastVlcStateAtMs=now;
    const auto status=vlcVideo.getState();
    if(status.generation!=webVideoGeneration)return;
    webVideoAudioReady=status.ready && status.error.empty();
    if((webVideoAudioReady || !status.error.empty()) && lastVideoTimingGeneration!=status.generation) {
        lastVideoTimingGeneration=status.generation;
        juce::Logger::writeToLog("Video open timing generation="+juce::String(status.generation)
            +" dllMs="+juce::String(status.dllLoadMs,1)+" initialiseMs="+juce::String(status.initialiseMs,1)
            +" firstReadyMs="+juce::String(status.firstReadyMs,1)+" success="+juce::String(webVideoAudioReady?1:0));
    }
    if(status.finished || !status.error.empty())videoPlaybackActive=false;
    if(webInterface && webPresentationVisible && webInterfaceReady) {
        auto result=std::make_unique<juce::DynamicObject>();
        result->setProperty("generation",status.generation);
        result->setProperty("engine","vlc");
        result->setProperty("viewportEpoch",static_cast<juce::int64>(vlcViewportGate.currentEpoch()));
        result->setProperty("url",juce::URL(webVideoFile).toString(false));
        result->setProperty("name",webVideoFile.getFileName());
        result->setProperty("seekRevision",status.seekRevision);
        result->setProperty("ready",webVideoAudioReady);
        result->setProperty("playing",videoPlaybackActive);
        result->setProperty("finished",status.finished);
        result->setProperty("position",status.position);
        result->setProperty("duration",status.duration);
        result->setProperty("error",juce::String::fromUTF8(status.error.c_str()));
        webInterface->emitEventIfBrowserIsVisible("nativeVideoState",juce::var(result.release()));
    }
}

void MainComponent::interruptIdleVideoPreparation()
{
    if(webVideoPlaybackCache.busy()) {
        webVideoPlaybackCache.interrupt();
        webVideoProxyAttempted=false;
    }
    webVideoPrepareAfterMs=juce::Time::getMillisecondCounterHiRes()+3000.0;
}

std::optional<juce::WebBrowserComponent::Resource> MainComponent::getWebResource(const juce::String& path)
{
    const auto requested = path == "/" ? juce::String("index.html") : path.trimCharactersAtStart("/");
    const void* data = nullptr;
    int size = 0;
    juce::String mime;
    if (requested == "index.html") { data = BinaryData::index_html; size = BinaryData::index_htmlSize; mime = "text/html"; }
    else if (requested == "performance-themes.css") { data = BinaryData::performancethemes_css; size = BinaryData::performancethemes_cssSize; mime = "text/css"; }
    else if (requested == "word.webp") { data = BinaryData::word_webp; size = BinaryData::word_webpSize; mime = "image/webp"; }
    else if (requested == "note.webp") { data = BinaryData::note_webp; size = BinaryData::note_webpSize; mime = "image/webp"; }
    else if (requested == "begonia.webp") { data = BinaryData::begonia_webp; size = BinaryData::begonia_webpSize; mime = "image/webp"; }
    else if (requested == "rain.webp") { data = BinaryData::rain_webp; size = BinaryData::rain_webpSize; mime = "image/webp"; }
    else if (requested == "midnight.webp") { data = BinaryData::midnight_webp; size = BinaryData::midnight_webpSize; mime = "image/webp"; }
    else if (requested == "dunhuang.webp") { data = BinaryData::dunhuang_webp; size = BinaryData::dunhuang_webpSize; mime = "image/webp"; }
    else if (requested == "mountain.webp") { data = BinaryData::mountain_webp; size = BinaryData::mountain_webpSize; mime = "image/webp"; }
    else if (requested == "styles.css") { data = BinaryData::styles_css; size = BinaryData::styles_cssSize; mime = "text/css"; }
    else if (requested == "stage.js") { data=BinaryData::stage_js;size=BinaryData::stage_jsSize;mime="text/javascript"; }
    else if (requested == "app.js") { data = BinaryData::app_js; size = BinaryData::app_jsSize; mime = "text/javascript"; }
    else if (requested == "pinyin-pro.js") { data = BinaryData::pinyinpro_js; size = BinaryData::pinyinpro_jsSize; mime = "text/javascript"; }
    else if (requested == "voice-catalog.js") { data = BinaryData::voicecatalog_js; size = BinaryData::voicecatalog_jsSize; mime = "text/javascript"; }
    else if (requested == "voice-guide.js") { data = BinaryData::voiceguide_js; size = BinaryData::voiceguide_jsSize; mime = "text/javascript"; }
    else if (requested == "fengyin-app-icon.png" || requested == "assets/fengyin-app-icon.png")
    {
        data = BinaryData::fengyinappicon_png; size = BinaryData::fengyinappicon_pngSize; mime = "image/png";
    }
    else
    {
        const auto filename = requested.fromFirstOccurrenceOf("assets/instruments/", false, false);
        if (requested != "assets/instruments/" + filename || !filename.startsWith("instrument_")
            || !filename.endsWith(".png") || filename.containsAnyOf("/\\"))
            return std::nullopt;
        const auto image = embeddedToneAsset(filename.toStdString());
        data = image.data;
        size = image.size;
        mime = "image/png";
        if (data == nullptr) return std::nullopt;
    }

    std::vector<std::byte> bytes(static_cast<size_t>(size));
    std::memcpy(bytes.data(), data, static_cast<size_t>(size));
    return juce::WebBrowserComponent::Resource { std::move(bytes), mime };
}

juce::Rectangle<int> MainComponent::getContentBounds() const
{
    return getLocalBounds().withTrimmedLeft(238).reduced(28, 22);
}

void MainComponent::showPage(Page page)
{
    if (page == Page::chain && ! studioUnlocked) return;
    currentPage = page;
    const juce::String names[] { utf8("开始演奏"), utf8("音色方案"), utf8("定制音色"),
                                utf8("电吹管设置"), utf8("声音设置"), utf8("软件设置") };
    title.setText(utf8("风吟 · ") + names[static_cast<int>(page)], juce::dontSendNotification);
    updatePageVisibility();
    resized();
    repaint();
}

void MainComponent::updatePageVisibility()
{
    chainNav.setVisible(false);
    const auto play = currentPage == Page::play;
    const auto sounds = currentPage == Page::sounds;
    const auto chain = currentPage == Page::chain;
    const auto wind = currentPage == Page::wind;
    const auto audioPage = currentPage == Page::audio;
    const auto software = currentPage == Page::settings;

    for (auto* component : std::array<juce::Component*, 8> { &videoPlayer, &noteLabel, &breathLabel, &recordButton,
                             &recordingStatus, &masterVolume, &masterVolumeLabel, &recordingManagerButton })
        component->setVisible(play);
    for (auto* component : std::array<juce::Component*, 5> { &presetSelector, &savePresetButton, &loadPresetButton,
                             &defaultPresetButton, &deletePresetButton })
        component->setVisible(sounds);
    for (auto* component : std::array<juce::Component*, 10> { &scanPluginsButton, &pluginSelector, &loadPluginButton,
                             &pluginEditorButton, &effectSelector, &loadEffectButton, &removeEffectButton,
                             &effectEditorButton, &bypassEffectButton, &effectStatus })
        component->setVisible(chain);
    pluginStatus.setVisible(chain || sounds);
    savePresetButton.setVisible(sounds && studioUnlocked);
    deletePresetButton.setVisible(sounds && studioUnlocked);
    defaultPresetButton.setVisible(false);
    detectButton.setVisible(wind);
    expressionButton.setVisible(wind);
    settingsButton.setVisible(audioPage);
    themeSelector.setVisible(software);
    lowPerformanceToggle.setVisible(software);
    helpButton.setVisible(software);
    licenseButton.setVisible(software);

    const std::array<std::pair<juce::TextButton*, Page>, 6> navigation {{
        { &playNav, Page::play }, { &soundsNav, Page::sounds }, { &chainNav, Page::chain },
        { &windNav, Page::wind }, { &audioNav, Page::audio }, { &softwareNav, Page::settings }
    }};
    for (const auto& [button, navPage] : navigation)
    {
        const auto selected = navPage == currentPage;
        button->setColour(juce::TextButton::buttonColourId,
                          selected ? themeAccent.withAlpha(0.22f) : themeBackground.darker(0.15f));
        button->setColour(juce::TextButton::textColourOffId, selected ? juce::Colours::white : themeMuted);
    }
}

void MainComponent::applyTheme(Theme theme)
{
    currentTheme = theme;
    if (theme == Theme::gold)
    {
        themeBackground = juce::Colour(0xff160e08); themePanel = juce::Colour(0xff28180d);
        themePanelBright = juce::Colour(0xff372210); themeAccent = juce::Colour(0xffffc85a);
        themeAccent2 = juce::Colour(0xffe76e32); themeMuted = juce::Colour(0xffc5a982);
    }
    else if (theme == Theme::minimal)
    {
        themeBackground = juce::Colour(0xff11151b); themePanel = juce::Colour(0xff1b2028);
        themePanelBright = juce::Colour(0xff1f262f); themeAccent = juce::Colour(0xff75a9dc);
        themeAccent2 = juce::Colour(0xff8b98a8); themeMuted = juce::Colour(0xff9caab8);
    }
    else
    {
        themeBackground = juce::Colour(0xff07101d); themePanel = juce::Colour(0xff102238);
        themePanelBright = juce::Colour(0xff142b46); themeAccent = juce::Colour(0xff43d9ff);
        themeAccent2 = juce::Colour(0xff9b63ff); themeMuted = juce::Colour(0xff8fa7bd);
    }
    title.setColour(juce::Label::textColourId, juce::Colours::white);
    deviceStatus.setColour(juce::Label::textColourId, themeMuted);
    audioStatus.setColour(juce::Label::textColourId, themeMuted);
    breathLabel.setColour(juce::Label::textColourId, themeAccent);
    updatePageVisibility();
    repaint();
}

void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll(themeBackground);
    // WebView2 and VLC already own their child-window pixels. Repainting the
    // obsolete native dashboard underneath them only submits extra D2D work.
    if (webInterface != nullptr && webInterfaceReady) return;
    g.setColour(themeBackground.darker(0.3f));
    g.fillRect(getLocalBounds().removeFromLeft(238));
    g.setGradientFill({ themeAccent, 26.0f, 26.0f, themeAccent2, 76.0f, 76.0f, false });
    g.fillRoundedRectangle(26.0f, 24.0f, 48.0f, 48.0f, 14.0f);
    g.setColour(juce::Colours::white);
    g.setFont(juce::FontOptions(24.0f, juce::Font::bold));
    g.drawText(utf8("风"), 26, 24, 48, 48, juce::Justification::centred);
    g.drawText(utf8("风吟"), 86, 24, 120, 28, juce::Justification::centredLeft);
    g.setColour(themeMuted);
    g.setFont(juce::FontOptions(12.0f));
    g.drawText(utf8("电吹管演奏工作站"), 86, 50, 135, 22, juce::Justification::centredLeft);

    if (currentPage != Page::play)
    {
        auto pagePanel = getContentBounds().withTrimmedTop(80).toFloat();
        g.setColour(themePanel);
        g.fillRoundedRectangle(pagePanel, 22.0f);
        g.setColour(themeMuted);
        g.setFont(juce::FontOptions(16.0f));
        const juce::String descriptions[] { {}, utf8("命名、保存并快速恢复完整的演奏音色。"),
            utf8("按从左到右的顺序管理音源、效果器和最终输出。"),
            utf8("连接电吹管并调整气息、起音与弯音手感。"),
            utf8("自动跟随 Windows 默认耳机或音响，并选择共享低延迟方案。"),
            utf8("选择视觉主题、性能模式、使用向导和永久授权。") };
        g.drawText(descriptions[static_cast<int>(currentPage)], pagePanel.toNearestInt().reduced(28).removeFromTop(36),
                   juce::Justification::centredLeft);
        return;
    }

    auto area = getContentBounds().toFloat();
    auto stage = area.withTrimmedTop(78.0f).withTrimmedBottom(185.0f);
    g.setColour(themePanel);
    g.fillRoundedRectangle(stage, 22.0f);

    stage.removeFromTop(104.0f);
    const auto centre = stage.removeFromRight(350.0f).getCentre();
    const auto breath = juce::jlimit(0.0f, 1.0f, snapshot.breath);
    const auto radius = 105.0f + breath * 18.0f;
    g.setColour(themeAccent.withAlpha(0.18f + breath * 0.35f));
    g.fillEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
    g.setColour(themeAccent);
    g.drawEllipse(centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f, 2.0f);
    g.setColour(themeAccent2.withAlpha(0.75f));
    g.drawEllipse(centre.x - radius + 17.0f, centre.y - radius + 17.0f,
                  radius * 2.0f - 34.0f, radius * 2.0f - 34.0f, 1.0f);

    auto visual = area.removeFromBottom(160.0f);
    g.setColour(themePanel);
    g.fillRoundedRectangle(visual, 18.0f);
    g.setGradientFill(juce::ColourGradient(themeAccent, visual.getX(), visual.getBottom(),
                                           themeAccent2, visual.getRight(), visual.getY(), false));
    const auto bars = 54;
    auto meterArea = visual.removeFromRight(34.0f).reduced(7.0f, 12.0f);
    const auto meterWidth = 7.0f;
    g.setColour(juce::Colour(0xff203346));
    g.fillRoundedRectangle(meterArea.getX(), meterArea.getY(), meterWidth, meterArea.getHeight(), 3.0f);
    g.fillRoundedRectangle(meterArea.getRight() - meterWidth, meterArea.getY(), meterWidth, meterArea.getHeight(), 3.0f);
    g.setColour(displayedLeftPeak > 0.9f || displayedRightPeak > 0.9f ? juce::Colour(0xffff526b) : themeAccent);
    g.fillRoundedRectangle(meterArea.getX(), meterArea.getBottom() - meterArea.getHeight() * displayedLeftPeak,
                           meterWidth, meterArea.getHeight() * displayedLeftPeak, 3.0f);
    g.fillRoundedRectangle(meterArea.getRight() - meterWidth, meterArea.getBottom() - meterArea.getHeight() * displayedRightPeak,
                           meterWidth, meterArea.getHeight() * displayedRightPeak, 3.0f);
    const auto width = visual.getWidth() / static_cast<float>(bars);
    for (int i = 0; i < bars; ++i)
    {
        const auto level = spectrumLevels[static_cast<size_t>(i)];
        const auto height = 8.0f + level * 105.0f;
        g.fillRoundedRectangle(visual.getX() + static_cast<float>(i) * width + 2.0f,
                               visual.getBottom() - height - 12.0f,
                               juce::jmax(2.0f, width - 5.0f), height, 2.0f);
    }
    if (! lowPerformanceToggle.getToggleState())
    {
        auto lights = visual.removeFromBottom(12.0f).reduced(6.0f, 1.0f);
        constexpr int lightCount = 34;
        const auto lightWidth = lights.getWidth() / static_cast<float>(lightCount);
        const auto leading = static_cast<int>(simulatedPhase * 4.0f) % lightCount;
        for (int i = 0; i < lightCount; ++i)
        {
            const auto distance = (i - leading + lightCount) % lightCount;
            const auto glow = distance < 6 ? 1.0f - static_cast<float>(distance) / 7.0f : 0.12f;
            g.setColour((i % 2 == 0 ? themeAccent : themeAccent2).withAlpha(glow));
            g.fillRoundedRectangle(lights.getX() + static_cast<float>(i) * lightWidth, lights.getY(),
                                   juce::jmax(3.0f, lightWidth - 5.0f), lights.getHeight(), 3.0f);
        }
    }
}

void MainComponent::requestCompactMode(bool compact)
{
    if (compact == compactMode || windowModePromptOpen) return;
    const juce::Component::SafePointer<MainComponent> safe(this);
    auto apply = [safe, compact](int result)
    {
        if (safe == nullptr) return;
        safe->windowModePromptOpen = false;
        if (result == 0) return;
        if (compact)
        {
            safe->pauseAccompaniment();
            safe->videoPlaybackActive=false;
            if (safe->webInterface)
                safe->webInterface->emitEventIfBrowserIsVisible("pauseForDriverChange", juce::var());
        }
        safe->compactMode = compact;
        if (safe->webInterface)
            safe->webInterface->emitEventIfBrowserIsVisible("windowModeChanged", compact);
        if (safe->onWindowModeChanged) safe->onWindowModeChanged(compact);
    };
    if (compact && webVideoFile.existsAsFile())
    {
        windowModePromptOpen = true;
        juce::AlertWindow::showAsync(juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle(utf8("切换到精简模式？"))
            .withMessage(utf8("精简模式下视频伴奏不可用。切换将暂停当前视频及伴奏，请使用网页或其他伴奏来源。"))
            .withButton(utf8("暂停并切换")).withButton(utf8("取消")), apply);
    }
    else apply(1);
}

void MainComponent::resized()
{
    if (webInterface != nullptr)
    {
        invalidateVlcViewport(); // Re-show only after geometry from this layout epoch.
        webInterface->setBounds(getLocalBounds());
        return;
    }
    {
        auto sidebar = getLocalBounds().removeFromLeft(238).reduced(18);
        sidebar.removeFromTop(92);
        for (auto* button : { &playNav, &soundsNav, &chainNav, &windNav, &audioNav, &softwareNav })
        {
            button->setBounds(sidebar.removeFromTop(50).reduced(0, 4));
            sidebar.removeFromTop(3);
        }

        auto content = getContentBounds();
        auto header = content.removeFromTop(72);
        title.setBounds(header.removeFromLeft(365));
        audioStatus.setBounds(header.removeFromRight(250));
        deviceStatus.setBounds(header);
        auto page = content.withTrimmedTop(8);

        if (currentPage == Page::play)
        {
            auto stage = page.withTrimmedBottom(178);
            auto performanceArea = stage.removeFromRight(350);
            videoPlayer.setBounds(stage.reduced(18, 8));
            noteLabel.setBounds(performanceArea.withSizeKeepingCentre(250, 110).translated(0, -14));
            breathLabel.setBounds(performanceArea.withSizeKeepingCentre(330, 38).translated(0, 70));
            auto actions = page.removeFromBottom(48).reduced(12, 3);
            recordButton.setBounds(actions.removeFromLeft(140)); actions.removeFromLeft(8);
            recordingManagerButton.setBounds(actions.removeFromLeft(116)); actions.removeFromLeft(12);
            recordingStatus.setBounds(actions.removeFromLeft(320));
            masterVolume.setBounds(actions.removeFromRight(260));
            masterVolumeLabel.setBounds(actions.removeFromRight(70));
        }
        else
        {
            auto inner = page.reduced(30).withTrimmedTop(62);
            if (currentPage == Page::sounds)
            {
                presetSelector.setBounds(inner.removeFromTop(48)); inner.removeFromTop(16);
                auto row = inner.removeFromTop(46);
                loadPresetButton.setBounds(row.removeFromLeft(130)); row.removeFromLeft(10);
                savePresetButton.setBounds(row.removeFromLeft(160)); row.removeFromLeft(10);
                defaultPresetButton.setBounds(row.removeFromLeft(120)); row.removeFromLeft(10);
                deletePresetButton.setBounds(row.removeFromLeft(90));
                pluginStatus.setBounds(inner.removeFromTop(52));
            }
            else if (currentPage == Page::chain)
            {
                auto row = inner.removeFromTop(52);
                scanPluginsButton.setBounds(row.removeFromLeft(130)); row.removeFromLeft(12);
                pluginSelector.setBounds(row.removeFromLeft(380)); row.removeFromLeft(12);
                loadPluginButton.setBounds(row.removeFromLeft(116)); row.removeFromLeft(10);
                pluginEditorButton.setBounds(row.removeFromLeft(116));
                pluginStatus.setBounds(inner.removeFromTop(58)); inner.removeFromTop(26);
                row = inner.removeFromTop(52);
                effectSelector.setBounds(row.removeFromLeft(380)); row.removeFromLeft(12);
                loadEffectButton.setBounds(row.removeFromLeft(112)); row.removeFromLeft(10);
                effectEditorButton.setBounds(row.removeFromLeft(112)); row.removeFromLeft(10);
                bypassEffectButton.setBounds(row.removeFromLeft(92)); row.removeFromLeft(10);
                removeEffectButton.setBounds(row.removeFromLeft(112));
                effectStatus.setBounds(inner.removeFromTop(58));
            }
            else if (currentPage == Page::wind)
            {
                detectButton.setBounds(inner.removeFromTop(56).removeFromLeft(230)); inner.removeFromTop(18);
                expressionButton.setBounds(inner.removeFromTop(56).removeFromLeft(230));
            }
            else if (currentPage == Page::audio)
                settingsButton.setBounds(inner.removeFromTop(56).removeFromLeft(230));
            else if (currentPage == Page::settings)
            {
                themeSelector.setBounds(inner.removeFromTop(48).removeFromLeft(300)); inner.removeFromTop(14);
                lowPerformanceToggle.setBounds(inner.removeFromTop(46).removeFromLeft(300)); inner.removeFromTop(16);
                helpButton.setBounds(inner.removeFromTop(54).removeFromLeft(210)); inner.removeFromTop(14);
                licenseButton.setBounds(inner.removeFromTop(54).removeFromLeft(210));
            }
        }
    }
}

void MainComponent::logAudioDiagnostic(const fengyin::AudioDeviceStatus& status)
{
    const auto now=juce::Time::getMillisecondCounterHiRes();
    if(now<nextAudioDiagnosticMs)return;
    nextAudioDiagnosticMs=now+5000;
    const bool detailed=pluginHost.isStageTimingEnabled();
    const auto folder=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("FengYin");
    folder.createDirectory();
    const auto log=folder.getChildFile(detailed?"audio-timing-diagnostic.log":"audio-source-diagnostic.log");
    if(log.getSize()>(detailed?16*1024*1024:256*1024))log.replaceWithText("");
    // UI-thread, once per five seconds. Never query process resources from audio.
    juce::String resources;
#if JUCE_WINDOWS
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb = sizeof(memory);
    DWORD handles = 0;
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        resources += " rssBytes=" + juce::String(static_cast<juce::int64>(memory.WorkingSetSize))
            + " privateBytes=" + juce::String(static_cast<juce::int64>(memory.PrivateUsage));
    if (GetProcessHandleCount(GetCurrentProcess(), &handles)) resources += " handles=" + juce::String(handles);
#endif
    log.appendText(juce::Time::getCurrentTime().toISO8601(true)
        +" sourcePeak="+juce::String(pluginHost.takeDiagnosticSourcePeak(),6)
        +" callbacks="+juce::String(pluginHost.getCallbackCount())
        +" signalBlocks="+juce::String(pluginHost.getSignalBlocks())
        +" device="+status.deviceName+pluginHost.takeStageTimingReport()
        +(detailed ? juce::String() : pluginHost.takeCallbackCadenceReport())
        +" audioCpu="+juce::String(status.cpuUsage,5)+resources
        +" rawBreath="+juce::String(snapshot.rawBreath,4)
        +" effectiveBreath="+juce::String(snapshot.breath,4)
        +" breathSensitivity="+juce::String(midi.getBreathSensitivity())
        +" droppedMidi="+juce::String(pluginHost.getDroppedMidiEventCount())
        +" lateMidiDelivered="+juce::String(pluginHost.getLateMidiEventCount())
        +" midiMessages="+juce::String(snapshot.messageCount)
        +" midiAgeMs="+juce::String(snapshot.lastMessageAgeMs,1)
        +" midiNotesOn="+juce::String(snapshot.noteOnCount)+" midiNotesOff="+juce::String(snapshot.noteOffCount)
        +" midiControllers="+juce::String(snapshot.controllerCount)
        +" sensingTimeouts="+juce::String(snapshot.sensingTimeouts)
        +" stream["+status.streamDiagnostic+"]"
        +" invalidInput="+juce::String(masterOutput.getInvalidInputSamples())
        +" invalidOutput="+juce::String(masterOutput.getInvalidOutputSamples())
        +" signalRecoveries="+juce::String(masterOutput.getSignalRecoveries())
        +" type="+status.deviceType+" rate="+juce::String(status.sampleRate)
        +" buffer="+juce::String(status.bufferSize)+" xruns="+juce::String(status.xRunCount)
        +" callbackOverruns="+juce::String(pluginHost.getCallbackOverruns())
        +" overloadSamples="+juce::String(masterOutput.getOverloadSamples())
        +" accompanimentReadMisses="+juce::String(accompaniment.getReadMissCount())
        +(detailed ? " mediaState[generation="+juce::String(webVideoGeneration)
          +",selected="+juce::String(webVideoFile==juce::File()?0:1)
          +",audioReady="+juce::String(webVideoAudioReady?1:0)
          +",requestedPlaying="+juce::String(videoPlaybackActive?1:0)
          +",transportPlaying="+juce::String((fengyin::VlcVideoSurface::supported()?vlcVideo.getState().playing:accompaniment.isPlaying())?1:0)
          +",vlcDecodedVideo="+juce::String(vlcVideo.getState().decodedVideo)
          +",vlcDisplayedVideo="+juce::String(vlcVideo.getState().displayedVideo)
          +",vlcLostVideo="+juce::String(vlcVideo.getState().lostVideo)
          +",vlcDecodedAudio="+juce::String(vlcVideo.getState().decodedAudio)
          +",extractBusy="+juce::String(webVideoAudioExtractor.busy()?1:0)
          +",proxyBusy="+juce::String(webVideoPlaybackCache.busy()?1:0)
          +",proxyAttempted="+juce::String(webVideoProxyAttempted?1:0)
          +",recording="+juce::String(recorder.isRecording()?1:0)
          +",windowRecorderBusy="+juce::String(windowRecorder.busy()?1:0)
          +",breath="+juce::String(snapshot.breath,4)
          +",note="+juce::String(snapshot.lastNote)
          +",pluginLoading="+juce::String(pluginLoading?1:0)
          +",effectLoading="+juce::String(effectLoading?1:0)+"]" : juce::String())+"\n");
}

void MainComponent::releaseNextStageLayer()
{
    if(retiringStageBanks.empty()) return;
    auto& bank=retiringStageBanks.back();
    for(auto& group:bank->groups) for(auto& layer:group->layers) if(layer){
        layer->host.stopStageDevice();
        layer.reset();
        return;
    }
    if(bank->reverb) bank->reverb->releaseResources();
    retiringStageBanks.pop_back();
}

void MainComponent::timerCallback()
{
    releaseNextStageLayer();
    if(webInterface && webInterfaceReady){
        if(stage.active() && lastStageGroup!=stage.selected()){
            lastStageGroup=stage.selected();auto bank=stage.current();
            midi.setTechniqueContext(bank->groups[size_t(lastStageGroup)]->layers[0]->preset.instrumentKey);
            lastWebStateAtMs=0;
        }
        const int code=pedal.learned.exchange(-1);
        if(code>=0){juce::DynamicObject::Ptr msg=new juce::DynamicObject();
            msg->setProperty("ok",code!=8192);msg->setProperty("code",code==8192?-1:code%4096);
            msg->setProperty("direction",code>=4096?-1:1);
            if(code==8192)msg->setProperty("message",utf8("上一个和下一个需要使用不同的踏键"));
            webInterface->emitEventIfBrowserIsVisible("stagePedalResult",juce::var(msg.get()));}
    }

    updateVlcPlayback();
    if(performanceNotesEnabled) {
        const auto now=juce::Time::getMillisecondCounterHiRes()*.001;
        const bool allowed=isActivated && !recordingPerformancePaused && videoPlaybackActive && pluginHost.hasPlugin() && !pluginLoading
            && !midi.getSnapshot().deviceConnected;
        const bool running=performanceNotesStarted>0 && now-performanceNotesStarted<180;
        if(performanceNote>=0 && (!allowed || !running || now>=performanceNotesNext)) {
            pluginHost.noteOff(performanceNote,now);performanceNote=-1;
            pluginHost.breathChanged(0,now);
            performanceNotesNext=now+.15;
        }
        if(allowed && performanceNotesStarted==0) {
            performanceNotesStarted=now;performanceNotesNext=now;
            juce::Logger::writeToLog("Performance notes: explicit diagnostic started; 180 seconds maximum");
        }
        if(allowed && now-performanceNotesStarted<180 && performanceNote<0 && now>=performanceNotesNext) {
            static constexpr int notes[]{55,60,64,67,72,76};
            performanceNote=notes[performanceNoteStep++%6];
            const int breath=60+(performanceNoteStep%4)*20;
            pluginHost.breathChanged(static_cast<float>(breath)/127.0f,now);
            pluginHost.noteOn(performanceNote,90.0f/127.0f,now);
            performanceNotesNext=now+1.5;
        }
    }
    windowRecorder.poll();
    advanceRecordingPrompt(voicePrompts.consumeFinished());
    if(windowRecorder.needsVideoGeneration())windowRecorder.generateVideo();
    updateRecordingPerformanceGate();
    if(windowRecorder.takeCompleted() && webInterface) {
        const auto message=recordingPromptError.isNotEmpty()?recordingPromptError:windowRecorder.wasCancelled()?utf8("已取消录制准备")
            :windowRecorder.error().isEmpty()?utf8(windowRecorder.isAudioOnly()?"录制成功！在这里查看录音文件":"录制成功！在这里查看录屏文件"):windowRecorder.error();
        // Successful saves have one anchored result beside My Recordings.
        // Keep the general notification only for cancellation or failure.
        if(windowRecorder.wasCancelled() || recordingPromptError.isNotEmpty() || windowRecorder.error().isNotEmpty())
            webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",message);
        auto result=std::make_unique<juce::DynamicObject>();
        result->setProperty("success",!windowRecorder.wasCancelled()&&recordingPromptError.isEmpty()&&windowRecorder.error().isEmpty());
        result->setProperty("message",message);
        result->setProperty("canRecover",!windowRecorder.wasCancelled()&&windowRecorder.hasRecoverableVideo()&&windowRecorder.error().isNotEmpty());
        result->setProperty("cleanupWarning",windowRecorder.hasCleanupWarning());
        result->setProperty("videoQualityWarning",windowRecorder.hasVideoQualityWarning());
        result->setProperty("kind",windowRecorder.isAudioOnly()?"audio":"video");
        webInterface->emitEventIfBrowserIsVisible("recordingResult",juce::var(result.release()));
        recordingStatus.setText(message,juce::dontSendNotification);
        recordingPromptError.clear();
        lastWebStateAtMs=0;
    }
    midi.tickTechniqueAutomation(); // Restore the established native UI timer path.
    if (superLowLatencyRunning && ++superLowLatencyPollTicks >= 30)
    {
        superLowLatencyPollTicks = 0;
        const auto systemStatus = windowsLowLatencyOptimizer.getStatus();
        if (systemStatus.state != "idle")
        {
            superLowLatencyRunning = false;
            if (isActivated)
            {
                if (pluginHost.hasPlugin()) midi.setPerformanceSink(recordingPerformancePaused?nullptr:&pluginHost);
                else midi.setPerformanceSink(recordingPerformancePaused?nullptr:&testSynth);
            }
            emitSuperLowLatencyState();
        }
    }
    if (++licensePollTicks >= 300)
    {
        licensePollTicks = 0;
        refreshLicenseUi();
    }
    if (++midiConnectionPollCounter >= 30)
    {
        midiConnectionPollCounter = 0;
        reconcileMidiInputs();
        emitMidiConnectionState();
    }
    snapshot = midi.getSnapshot();
    if (videoPlaybackActive && webVideoAudioReady && accompanimentFinished())
        videoPlaybackActive = false;
    if (!containerPrewarmStarted && isActivated && pluginChoicesLoaded && !pluginCatalog.getProgress().scanning && !pluginLoading && !effectLoading
        && !recorder.isRecording() && !windowRecorder.busy() && !videoPlaybackActive && snapshot.breath <= 0.01f
        && snapshot.lastNote < 0 && juce::Time::getMillisecondCounterHiRes() >= containerPrewarmAfterMs)
    {
        juce::Array<juce::PluginDescription> containers;
        std::optional<juce::PluginDescription> qin, kontakt;
        for (const auto& candidate : cachedInstrumentPlugins)
        {
            const auto brand = fengyin::SupportedInstrumentClassifier::classify(candidate.name,
                candidate.manufacturerName, candidate.fileOrIdentifier);
            if (brand == fengyin::SupportedInstrumentClassifier::Brand::kong
                && (!qin || candidate.version.compareNatural(qin->version) > 0)) qin = candidate;
            else if (brand == fengyin::SupportedInstrumentClassifier::Brand::kontakt
                && (!kontakt || candidate.version.compareNatural(kontakt->version) > 0)) kontakt = candidate;
        }
        if (qin) containers.add(*qin);
        if (kontakt) containers.add(*kontakt);
        const auto status = audio.getStatus();
        pluginHost.prewarmContainers(containers, status.sampleRate > 0 ? status.sampleRate : 48000,
                                    status.bufferSize > 0 ? status.bufferSize : 128);
        containerPrewarmStarted = true;
    }
    if (snapshot.breath > 0.01f || snapshot.lastNote >= 0)
        lastPerformanceActivityMs = juce::Time::getMillisecondCounterHiRes();
    updateIdleVideoPreparation();
    if (++audioOutputSyncTicks >= 60)
    {
        audioOutputSyncTicks = 0;
        if (audio.systemDefaultOutputChanged())
            followSystemAudioOutputIfNeeded();
    }
    const auto midiConnectionGeneration = midi.getConnectionGeneration();
    if (breathDetectionActive && (!snapshot.deviceConnected
        || midiConnectionGeneration != breathDetectionConnectionGeneration))
    {
        if (webBreathDetectionActive)
        {
            midi.stopGuidedBreathMatch();
            emitGuidedMatch("disconnected");
        }
        else midi.cancelBreathDetection();
        breathDetectionActive = false;
        webBreathDetectionActive = false;
    }
    if (midiConnectionGeneration != lastMidiConnectionGeneration)
    {
        lastMidiConnectionGeneration = midiConnectionGeneration;
        // connect() restores this device's saved settings. Never re-learn from
        // unsolicited motion/lip CCs, even on the first connection of this run.
        if (snapshot.deviceConnected) configureTechniqueDefaults();
    }
    // Automatic technique timing is independent of browser visual frame rate.
    if (activeTechniqueLearn >= 0)
    {
        const auto sameInput = snapshot.deviceConnected && techniqueLearnConnectionGeneration == midiConnectionGeneration;
        const auto learned = sameInput ? midi.consumeTechniqueLearnResult() : fengyin::TechniqueLearnResult{};
        if (learned.ready)
        {
            auto mappings = midi.getTechniqueMappings();
            auto previousMode = fengyin::TechniqueControlMode::hardware;
            auto previousStrength = 0.5f;
            for (int index = mappings.size(); --index >= 0;)
                if (mappings.getReference(index).technique == learned.mapping.technique)
                {
                    previousMode = mappings.getReference(index).mode;
                    previousStrength = mappings.getReference(index).strength;
                    mappings.remove(index);
                }
            auto mapping = learned.mapping;
            mapping.toggle = pendingTechniqueToggle;
            mapping.mode = previousMode == fengyin::TechniqueControlMode::hybrid
                ? previousMode : fengyin::TechniqueControlMode::hardware;
            mapping.strength = previousStrength;
            midi.setTechniqueBinding(mapping);
            activeTechniqueLearn = -1;
            techniqueLearnEndsAtMs = 0.0;
            if (webInterface != nullptr)
            {
                auto result = std::make_unique<juce::DynamicObject>();
                result->setProperty("success", true);
                result->setProperty("message", utf8(mapping.ewiSoloGlidePressed >= 0
                    ? "滑音条映射成功，触碰开启技巧，松手恢复"
                    : "映射成功，已对这支电吹管全局保存"));
                webInterface->emitEventIfBrowserIsVisible("techniqueLearnResult", juce::var(result.release()));
            }
        }
        else if (!sameInput || juce::Time::getMillisecondCounterHiRes() >= techniqueLearnEndsAtMs)
        {
            midi.cancelTechniqueLearn();
            activeTechniqueLearn = -1;
            techniqueLearnEndsAtMs = 0.0;
            if (webInterface != nullptr)
            {
                auto result = std::make_unique<juce::DynamicObject>();
                result->setProperty("success", false);
                result->setProperty("message", sameInput ? utf8("10 秒内没有识别到控制信号，请重试")
                                                        : utf8("电吹管连接已变化，请重新映射"));
                webInterface->emitEventIfBrowserIsVisible("techniqueLearnResult", juce::var(result.release()));
            }
        }
    }
    if (++lowLatencyMonitorTicks >= 60)
    {
        midi.flushOnsetTrace();
        pluginHost.flushOnsetTrace();
        lowLatencyMonitorTicks = 0;
        // 运行中只告警，绝不在演奏背后改缓冲或重启音频设备。
        if (audio.hasSustainedRuntimeInstability() && webInterface != nullptr)
        {
            // Keep performance diagnostics without interrupting the player with a toast.
            juce::Logger::writeToLog("Sustained audio load and xrun increments; inspect audio diagnostics");
            rawAudioFallbackPending = audio.getStatus().deviceType.containsIgnoreCase("RAW Test Mode");
        }
    }
    const auto currentAudio = audio.getStatus();
    if (rawAudioFallbackPending && !videoPlaybackActive && !recorder.isRecording() && !windowRecorder.busy()
        && !breathDetectionActive && juce::Time::getMillisecondCounterHiRes() - lastPerformanceActivityMs > 2500)
    {
        rawAudioFallbackPending = false;
        if (audio.recoverUnstableRawOutput()) emitAudioSettingsState();
    }
    // Diagnostic capture must continue while the web presentation is hidden.
    // Disk IO remains on the message timer, never on the audio callback.
    logAudioDiagnostic(currentAudio);
    const auto scanProgress = pluginCatalog.getProgress();
    simulatedPhase += 0.09f;
    displayedLeftPeak = juce::jmax(displayedLeftPeak * 0.88f, juce::jlimit(0.0f, 1.0f, masterOutput.getLeftPeak()));
    displayedRightPeak = juce::jmax(displayedRightPeak * 0.88f, juce::jlimit(0.0f, 1.0f, masterOutput.getRightPeak()));
    const auto webNow = juce::Time::getMillisecondCounterHiRes();
    const bool webActive = snapshot.breath > 0.01f || snapshot.lastNote >= 0
        || videoPlaybackActive || recorder.isRecording() || windowRecorder.busy() || pluginLoading || effectLoading || pluginCatalog.getProgress().scanning;
    const std::array<int,6> controlFlags {int(snapshot.deviceConnected),int(pluginHost.hasPlugin()),
        int(pluginLoading),int(effectLoading),activeTechniqueLearn,int(isActivated)};
    if(controlFlags!=lastWebControlFlags) {
        lastWebControlFlags=controlFlags;lastWebStateAtMs=0;
    }
    if(webPresentationVisible && webInterface && webInterfaceReady
        && webNow-lastWebMeterAtMs>=(webActive ? (videoPlaybackActive ? 200.0 : 100.0) : 1000.0)) {
        lastWebMeterAtMs=webNow;
        auto meters=std::make_unique<juce::DynamicObject>();
        meters->setProperty("breath",snapshot.breath);
        meters->setProperty("rawBreath",snapshot.rawBreath);
        meters->setProperty("note",snapshot.lastNote);
        meters->setProperty("noteSerial",double(snapshot.noteOnCount));
        meters->setProperty("noteReceived",snapshot.lastNote>=0);
        meters->setProperty("audioCpu",currentAudio.cpuUsage);
        meters->setProperty("outputLeftPeak",masterOutput.getLeftPeak());
        meters->setProperty("outputRightPeak",masterOutput.getRightPeak());
        meters->setProperty("instrumentPeak",currentAudio.ready&&!pluginLoading?masterOutput.getInstrumentPeak():0.0f);
        meters->setProperty("audioXruns",currentAudio.xRunCount);
        meters->setProperty("callbackOverruns",static_cast<juce::int64>(pluginHost.getCallbackOverruns()));
        meters->setProperty("overloadSamples",static_cast<juce::int64>(masterOutput.getOverloadSamples()));
        meters->setProperty("droppedMidiEvents",static_cast<juce::int64>(pluginHost.getDroppedMidiEventCount()));
        webInterface->emitEventIfBrowserIsVisible("backendMeterState",juce::var(meters.release()));
    }
    if (webPresentationVisible && webInterface != nullptr && webInterfaceReady
        && webNow - lastWebStateAtMs >= 1000.0)
    {
        lastWebStateAtMs = webNow;
        webUpdateCounter = 0;
        // Configuration/catalogue snapshots are not audio meters. The web UI
        // consumes peaks, not spectrumLevels: do not compute an unused FFT or
        // serialize every library entry for each breath/level update.
        auto state = std::make_unique<juce::DynamicObject>();
        state->setProperty("audioTimingEnabled",pluginHost.isStageTimingEnabled());
        if (webVideoAudioReady && !fengyin::VlcVideoSurface::supported())
        {
            auto clock = std::make_unique<juce::DynamicObject>();
            clock->setProperty("generation", webVideoGeneration);
            clock->setProperty("seekRevision",webVideoSeekRevision);
            clock->setProperty("position", accompaniment.getPosition());
            clock->setProperty("playing", videoPlaybackActive);
            clock->setProperty("finished", accompaniment.hasFinished());
            state->setProperty("videoClock", juce::var(clock.release()));
        }
        state->setProperty("deviceConnected", snapshot.deviceConnected);
        state->setProperty("deviceName", midi.getConnectedDeviceName());
        state->setProperty("ewiSoloGlideLearning", midi.isEwiSolo());
        state->setProperty("deviceIdentifier", midi.getConnectedDeviceIdentifier());
        state->setProperty("connectionGeneration", static_cast<juce::int64>(midi.getConnectionGeneration()));
        state->setProperty("breathSensitivity", midi.getBreathSensitivity());
        state->setProperty("deviceMatched", snapshot.deviceConnected && midi.hasCompletedBreathMatch());
        state->setProperty("breathMatching", breathDetectionActive && webBreathDetectionActive);
        state->setProperty("guidedMatchRequest", guidedMatchRequest);
        state->setProperty("guidedMatchPhase", guidedMatchWebPhase);
        const auto deviceProfile = midi.getActiveProfile();
        state->setProperty("deviceProfileName", utf8(deviceProfile.displayName.c_str()));
        state->setProperty("deviceProfileId", utf8(deviceProfile.id.c_str()));
        state->setProperty("deviceRecognized", deviceProfile.id != "generic-wind-controller");
        state->setProperty("breathController", deviceProfile.breathController);
        state->setProperty("safeOnsetProtection", deviceProfile.safeOnsetProtection);
        state->setProperty("hasBiteSensor", deviceProfile.hasBiteSensor);
        state->setProperty("hasThumbController", deviceProfile.hasThumbController);
        state->setProperty("hasAssignableButtons", deviceProfile.hasAssignableButtons);
        state->setProperty("hasMotionController", deviceProfile.hasMotionController);
        state->setProperty("breath", snapshot.breath);
        state->setProperty("rawBreath", snapshot.rawBreath);
        state->setProperty("note", snapshot.lastNote);
        state->setProperty("noteSerial",double(snapshot.noteOnCount));
        state->setProperty("noteReceived", snapshot.lastNote >= 0);
        state->setProperty("audioDevice", currentAudio.deviceName);
        state->setProperty("audioDeviceType", currentAudio.deviceType);
        state->setProperty("audioSampleRate", currentAudio.sampleRate);
        state->setProperty("audioBufferSize", currentAudio.actualEnginePeriod > 0
            ? currentAudio.actualEnginePeriod : currentAudio.bufferSize);
        state->setProperty("audioHostBlock", currentAudio.bufferSize);
        const auto pluginLatencyMs = currentAudio.sampleRate > 0.0
            ? pluginHost.getProcessingLatencySamples() * 1000.0 / currentAudio.sampleRate : 0.0;
        state->setProperty("latency", currentAudio.estimatedBufferLatencyMs + pluginLatencyMs);
        state->setProperty("pluginLatency", pluginLatencyMs);
        state->setProperty("audioCpu", currentAudio.cpuUsage);
        state->setProperty("audioXruns", currentAudio.xRunCount);
        state->setProperty("callbackOverruns", static_cast<juce::int64>(pluginHost.getCallbackOverruns()));
        state->setProperty("overloadSamples", static_cast<juce::int64>(masterOutput.getOverloadSamples()));
        state->setProperty("droppedMidiEvents", static_cast<juce::int64>(pluginHost.getDroppedMidiEventCount()));
        state->setProperty("activated", currentLicenseStatus.activated);
        state->setProperty("featuresUnlocked", currentLicenseStatus.canUseFeatures());
        state->setProperty("trialActive", currentLicenseStatus.trialActive);
        state->setProperty("trialExpired", currentLicenseStatus.trialExpired);
        state->setProperty("trialRemainingSeconds", currentLicenseStatus.trialRemainingSeconds);
        state->setProperty("licenseMessage", currentLicenseStatus.message);
        state->setProperty("machineCode", machineCode);
        state->setProperty("recording", recorder.isRecording() || (windowRecorder.busy() && windowRecorder.isAudioOnly()));
        state->setProperty("recordingLocation", fengyin::RecordingPaths::root().getFullPathName());
        state->setProperty("previousRecordingLocation", performanceSettings->getValue("previousRecordingLocation"));
        state->setProperty("checkingRecordingLocation", checkingRecordingLocation);
        state->setProperty("recordingPreparing",windowRecorder.preparing()||(windowRecorder.busy()&&!windowRecorder.recording()&&!windowRecorder.stopping()&&!windowRecorder.needsVideoGeneration()));
        state->setProperty("recordingSaving",windowRecorder.stopping() || windowRecorder.needsVideoGeneration());
        state->setProperty("recordingPerformancePaused",recordingPerformancePaused);
        state->setProperty("screenRecordingBusy",windowRecorder.busy() && !windowRecorder.isAudioOnly());
        state->setProperty("screenRecording",windowRecorder.recording() && !windowRecorder.isAudioOnly());
        state->setProperty("screenRecordingStopping",windowRecorder.stopping() && !windowRecorder.isAudioOnly());
        state->setProperty("screenRecordingPending",windowRecorder.needsVideoGeneration());
       #if JUCE_WINDOWS
        state->setProperty("screenRecordingSupported",true);
       #else
        state->setProperty("screenRecordingSupported",false);
       #endif
        state->setProperty("audioRecordingReady",windowRecorder.recording() && windowRecorder.isAudioOnly());
        state->setProperty("audioRecordingStopping",windowRecorder.stopping() && windowRecorder.isAudioOnly());
       #if JUCE_WINDOWS
        state->setProperty("systemOutputRecordingSupported",true);
       #else
        state->setProperty("systemOutputRecordingSupported",false);
       #endif
        state->setProperty("transposeSemitones", midi.getTransposeSemitones());
        state->setProperty("octaveShift", midi.getOctaveShift());
        state->setProperty("octaveWarning", midi.takeOctaveWarning());
        state->setProperty("targetKey",stage.active()?stage.key():midi.getTargetKey());
        state->setProperty("stageId",stage.planId());
        state->setProperty("stageGroup",stage.selected());
        state->setProperty("stageRangeWarning",stage.rangeWarning.exchange(-1));
        state->setProperty("growlSensitivity", midi.getGrowlSensitivity());
        state->setProperty("automaticBreathDetection", false);
        state->setProperty("djSourceChain",pluginHost.usesDjSource());
        const bool externalReverb=pluginHost.usesPerformanceReverb();
        const float effectiveReverb=externalReverb?pluginHost.getPerformanceReverbMix():masterOutput.getReverbMix();
        state->setProperty("externalReverb",externalReverb);
        state->setProperty("reverbAvailable",externalReverb?pluginHost.performanceReverbAvailable():true);
        state->setProperty("reverbMix",effectiveReverb);
        state->setProperty("globalReverb",globalReverb);
        state->setProperty("metronomeBeat", masterOutput.practice().beat());
        state->setProperty("masterVolume",masterOutput.getGain());
        state->setProperty("videoVolume",webVideoVolume);
        if(stage.active()){state->setProperty("reverbAvailable",true);state->setProperty("externalReverb",true);}
        const auto tempo=fengyin::MusicTempoPolicy::forMode(midi.getMusicTempoMode());
        state->setProperty("musicTempoMode",midi.getMusicTempoMode());state->setProperty("musicTempoBpm",tempo.bpm);
        state->setProperty("reverbPreDelayMs",tempo.predelayMs);
        state->setProperty("eqTone", masterOutput.getEqTone());
        state->setProperty("toneWarmth", masterOutput.getWarmth());
        state->setProperty("toneStyleId", currentToneStyleId);
        const auto toneSettings = masterOutput.getToneStyle();
        auto toneObject = std::make_unique<juce::DynamicObject>();
        toneObject->setProperty("brightness", (toneSettings.tone + 1.0f) * 50.0f);
        toneObject->setProperty("bass", (toneSettings.bass + 1.0f) * 50.0f);
        toneObject->setProperty("air", toneSettings.air * 100.0f);
        toneObject->setProperty("saturation", toneSettings.saturation / 0.35f * 100.0f);
        toneObject->setProperty("warmth", toneSettings.warmth * 100.0f);
        toneObject->setProperty("compression", juce::jlimit(0.0f, 100.0f, (0.85f - toneSettings.compressionThreshold) / 0.55f * 100.0f));
        toneObject->setProperty("ratio", (toneSettings.compressionRatio - 1.0f) / 3.0f * 100.0f);
        toneObject->setProperty("damping", toneSettings.reverbDamping * 100.0f);
        toneObject->setProperty("width", toneSettings.reverbWidth * 100.0f);
        toneObject->setProperty("harsh", toneSettings.harshControl / 0.35f * 100.0f);
        toneObject->setProperty("reverb", effectiveReverb / (externalReverb?1.f:0.6f) * 100.0f);
        toneObject->setProperty("room", toneSettings.reverbRoomSize * 100.0f);
        toneObject->setProperty("output", toneSettings.outputGain * 50.0f);
        state->setProperty("toneSettings", juce::var(toneObject.release()));
        const auto currentPluginName = pluginHost.hasPlugin() ? pluginHost.getPluginName() : juce::String();
        state->setProperty("pluginName", pluginHost.hasPlugin() ? currentPluginName : utf8("安全测试音源"));
        state->setProperty("pluginLoaded", stage.active() || pluginHost.hasPlugin());
        state->setProperty("pluginIdentifier", pluginHost.getPluginIdentifier());
        state->setProperty("pluginLoading", pluginLoading);
        state->setProperty("pluginBrand", currentPluginBrand);
        state->setProperty("instrumentChineseName", currentInstrumentChineseName);
        state->setProperty("compactMode", compactMode);
        state->setProperty("instrumentKey", currentInstrumentKey);
        state->setProperty("bendRange", bendRange);
        state->setProperty("bendRangeApplied", bendRangeApplied);
        state->setProperty("bendRangeRemembered", bendRangeRemembered);
        state->setProperty("bendRecommended", currentPluginBrand == "kong" ? 3 : 1);
        state->setProperty("bendPreferenceKey", bendPreferenceKey());
        if(auto bank=stage.current()){
            const int index=stage.selected();
            auto& main=*bank->groups.at(size_t(index))->layers[0];
            const int range=bank->groups.at(size_t(index))->bendSemitones;
            state->setProperty("bendPreferenceKey",bank->id+"|"+juce::String(index));
            state->setProperty("bendRange",range);
            state->setProperty("bendRangeApplied",range>0);
            state->setProperty("bendRangeRemembered",false);
            state->setProperty("bendRecommended",main.preset.pluginBrand=="kong"?3:main.preset.pluginBrand=="sf2"?2:1);
        }
        juce::Array<juce::var> instrumentModels;
        const auto swamModelNames = currentPluginBrand == "swam" ? pluginHost.getInstrumentModelNames()
                                                                  : juce::StringArray();
        for (int index = 0; index < swamModelNames.size(); ++index)
        {
            auto model = std::make_unique<juce::DynamicObject>();
            model->setProperty("id", juce::String(index));
            model->setProperty("name", swamModelNames[index]);
            instrumentModels.add(juce::var(model.release()));
        }
        state->setProperty("instrumentModels", juce::var(instrumentModels));
        state->setProperty("instrumentModelId", pluginHost.getCurrentInstrumentModelIndex());
        state->setProperty("instrumentModelName", pluginHost.getCurrentInstrumentModelName());
        state->setProperty("swamToneParameterCount", currentSwamToneParameterCount);
        state->setProperty("swamToneIncomplete", ! currentPresetIsCustom
            && pluginHost.hasPlugin() && pluginHost.getSwamToneAudit().isObject()
            && (static_cast<int>(pluginHost.getSwamToneAudit()["verifiedAtApply"])
                != static_cast<int>(pluginHost.getSwamToneAudit()["expectedAtApply"])
                || ! static_cast<bool>(pluginHost.getSwamToneAudit()["modelApplied"])));
        state->setProperty("scanning", scanProgress.scanning);
        state->setProperty("scanProgress", scanProgress.fraction);
        state->setProperty("pluginStatus", pluginStatus.getText());
        state->setProperty("effectName", pluginHost.hasEffect() ? pluginHost.getEffectName() : juce::String());
        state->setProperty("effectLoaded", pluginHost.hasEffect());
        state->setProperty("effectLoading", effectLoading);
        state->setProperty("presetEditing", editingPresetId.isNotEmpty());
        state->setProperty("activePresetName", currentPresetDisplayName);
        state->setProperty("outputLeftPeak", masterOutput.getLeftPeak());
        state->setProperty("instrumentPeak", currentAudio.ready && !pluginLoading ? masterOutput.getInstrumentPeak() : 0.0f);
        state->setProperty("outputRightPeak", masterOutput.getRightPeak());
        state->setProperty("activePresetCustom", currentPresetIsCustom);
        state->setProperty("activePresetId", currentPresetId);
        state->setProperty("appVersion", JUCE_APPLICATION_VERSION_STRING);
        state->setProperty("appBuild", FENGYIN_BUILD_REVISION);
        juce::String activeVariant;
        if (currentPresetIsCustom && currentPresetId.isNotEmpty()) activeVariant = "custom:" + currentPresetId;
        else
        {
            // Catalogue variants can share instrument/style (the two violins).
            // Resolve the loaded package name as well; never highlight both.
            for (const auto& tone : fengyin::publishedToneCatalog)
                if (currentInstrumentKey == utf8(tone.instrumentKey.data())
                    && currentToneStyleId == utf8(tone.styleId.data())
                    && (currentPresetDisplayName == utf8(tone.name.data())
                        || (currentPresetDisplayName.isEmpty() && tone.kind == fengyin::PublishedToneKind::swamStyle)))
                { activeVariant = "builtin:" + utf8(tone.id.data()); break; }
        }
        state->setProperty("activeToneVariantId", activeVariant);
        state->setProperty("techniqueLearning", activeTechniqueLearn);
        state->setProperty("pitchMappingNeedsRemap",midi.pitchMappingNeedsRemap());
        const auto currentFamily = currentTechniqueFamily();
        state->setProperty("instrumentFamily", utf8(fengyin::SwamPluginClassifier::familyChineseName(currentFamily)));
        juce::Array<juce::var> techniqueMappings;
        struct RoleDescription { fengyin::PerformanceTechnique role; const char* id; const char* name; };
        for (const auto& role : {
                RoleDescription { fengyin::PerformanceTechnique::vibrato, "vibrato", "咬嘴／压力" },
                RoleDescription { fengyin::PerformanceTechnique::growl, "growl", "体感控制" },
                RoleDescription { fengyin::PerformanceTechnique::portamento, "portamento", "摇杆／拇指控制" },
                RoleDescription { fengyin::PerformanceTechnique::mute, "mute", "功能键 1" },
                RoleDescription { fengyin::PerformanceTechnique::alternateFingering, "altFingering", "功能键 2" },
                RoleDescription { fengyin::PerformanceTechnique::halfValve, "halfValve", "功能键 3" },
                // These extra entries are not hardware slots. They expose the
                // persisted on/off and strength values needed by the breath
                // control page for the current instrument.
                RoleDescription { fengyin::PerformanceTechnique::flutter, "flutter", "花舌／颤弓" },
                RoleDescription { fengyin::PerformanceTechnique::overblow, "overblow", "超吹／泛音" },
                RoleDescription { fengyin::PerformanceTechnique::breathNoise, "breathNoise", "气声" },
                RoleDescription { fengyin::PerformanceTechnique::bowPressure, "bowPressure", "弓压" } })
        {
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty("technique", static_cast<int>(role.role));
            item->setProperty("id", role.id);
            item->setProperty("name", utf8(role.name));
            item->setProperty("relevant", true);
            const auto actualRole=role.role==fengyin::PerformanceTechnique::mute
                ? fengyin::simpleOther(currentInstrumentKey.toStdString()) : role.role;
            item->setProperty("pluginSupported", fengyin::simpleRoleSupported(currentInstrumentKey.toStdString(),role.role)
                && pluginHost.hasIndependentTechniqueRoute(actualRole));
            if (role.role == fengyin::PerformanceTechnique::growl && pluginHost.usesSwamBreathGrowl())
                item->setProperty("presetBreathControl", true);
            item->setProperty("hardwareAvailable", true);
            item->setProperty("supported", true);
            item->setProperty("recommendedSource", utf8("只学习硬件信号，具体技巧随音色自动切换"));
            item->setProperty("recommendationReason", utf8("全局硬件控制位"));
            const auto defaultMode=role.role==fengyin::PerformanceTechnique::vibrato
                ? fengyin::TechniqueControlMode::breath : fengyin::TechniqueControlMode::off;
            item->setProperty("defaultMode", static_cast<int>(defaultMode));
            item->setProperty("featured", true);
            item->setProperty("sourceType", 0);
            item->setProperty("sourceNumber", -1);
            item->setProperty("toggle", false);
            item->setProperty("mode", static_cast<int>(fengyin::TechniqueControlMode::off));
            item->setProperty("strength", 0.5f);
            for (const auto& mapping : midi.getTechniqueMappings())
                if (mapping.technique == role.role)
                {
                    item->setProperty("sourceType", static_cast<int>(mapping.sourceType));
                    item->setProperty("sourceNumber", mapping.sourceNumber);
                    item->setProperty("toggle", mapping.toggle);
                    item->setProperty("mode", static_cast<int>(mapping.mode));
                    item->setProperty("strength", mapping.strength);
                    break;
                }
            techniqueMappings.add(juce::var(item.release()));
        }
        state->setProperty("techniqueMappings", juce::var(techniqueMappings));
        juce::Array<juce::var> instruments;
        for (const auto& plugin : cachedInstrumentPlugins)
        {
            const auto brand = fengyin::SupportedInstrumentClassifier::classify(plugin.name, plugin.manufacturerName, plugin.fileOrIdentifier);
            const auto isSwam = brand == fengyin::SupportedInstrumentClassifier::Brand::swam;
            const auto isKong = brand == fengyin::SupportedInstrumentClassifier::Brand::kong;
            const auto isKontakt = brand == fengyin::SupportedInstrumentClassifier::Brand::kontakt;
            const auto isSf2 = brand == fengyin::SupportedInstrumentClassifier::Brand::sf2;
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty("name", plugin.name);
            item->setProperty("pluginId", plugin.createIdentifierString());
            item->setProperty("isSwam", isSwam);
            item->setProperty("brand", isKong ? "kong" : isSwam ? "swam" : isKontakt ? "kontakt" : isSf2 ? "sf2" : "unsupported");
            item->setProperty("supported", isSwam || isKong || isKontakt || isSf2);
            item->setProperty("chineseName", fengyin::instrumentDisplayName(plugin));
            item->setProperty("instrumentKey", isSwam
                ? utf8(fengyin::SwamPluginClassifier::instrumentKey(plugin.name.toStdString()))
                : isKong ? "kong-engine" : isKontakt ? "kontakt-engine" : isSf2 ? "sf2-engine" : juce::String());
            item->setProperty("label", fengyin::instrumentDisplayName(plugin));
            instruments.add(juce::var(item.release()));
        }
        juce::Array<juce::var> effects;
        for (const auto& effect : cachedEffectPlugins) effects.add(effect.name);
        state->setProperty("instruments", juce::var(instruments));
        state->setProperty("kongInstruments", juce::var(pluginCatalog.getKongInstruments()));
        state->setProperty("kongLibrary", pluginCatalog.getKongLibraryState());
        state->setProperty("effects", juce::var(effects));
        juce::Array<juce::var> publishedTones;
        for (const auto& tone : fengyin::publishedToneCatalog)
        {
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty("id", utf8(tone.id.data()));
            item->setProperty("name", utf8(tone.name.data()));
            item->setProperty("instrumentKey", utf8(tone.instrumentKey.data()));
            item->setProperty("styleId", utf8(tone.styleId.data()));
            item->setProperty("kind", (tone.kind == fengyin::PublishedToneKind::kongProject || tone.kind == fengyin::PublishedToneKind::kongPackage) ? "kong"
                : tone.kind == fengyin::PublishedToneKind::kontaktPackage ? "kontakt"
                : tone.kind == fengyin::PublishedToneKind::sf2Package ? "sf2"
                : tone.kind == fengyin::PublishedToneKind::swamPackage ? "package" : "swam");
            item->setProperty("assetName", utf8(tone.assetName.data()));
            publishedTones.add(juce::var(item.release()));
        }
        state->setProperty("publishedTones", juce::var(publishedTones));
        juce::Array<juce::var> presets;
        for (const auto& preset : cachedPresets)
        {
            auto item = std::make_unique<juce::DynamicObject>();
            item->setProperty("id", preset.id);
            item->setProperty("name", preset.name);
            item->setProperty("brand", preset.pluginBrand);
            item->setProperty("pluginId", preset.pluginIdentifier);
            item->setProperty("instrumentKey", preset.instrumentKey);
            item->setProperty("instrumentChineseName", preset.instrumentChineseName);
            item->setProperty("customTone", preset.customTone);
            item->setProperty("studioDraft", preset.studioDraft);
            item->setProperty("djSourceChain", preset.djSource.enabled);
            item->setProperty("published", preset.published);
            item->setProperty("baseToneStyleId", preset.baseToneStyleId);
            item->setProperty("containerInstrument", preset.containerInstrument);
            item->setProperty("containerAdapter", preset.containerAdapter);
            presets.add(juce::var(item.release()));
        }
        state->setProperty("presets", juce::var(presets));
        state->setProperty("studioUnlocked", studioUnlocked);
        state->setProperty("effectChain", pluginHost.describeEffectChain());
        webInterface->emitEventIfBrowserIsVisible("backendState", juce::var(state.release()));
    }
    if (! autoGuideShown && autoGuideAtMs > 0.0 && juce::Time::getMillisecondCounterHiRes() >= autoGuideAtMs)
    {
        autoGuideShown = true;
        if (! getOnboardingMarkerFile().existsAsFile()) showSetupGuide(true);
    }

    if (currentAudio.ready)
    {
        audioStatus.setText(currentAudio.deviceName + " · "
                                + juce::String(currentAudio.estimatedBufferLatencyMs, 1) + " ms",
                            juce::dontSendNotification);
    }
    else
    {
        audioStatus.setText(utf8("音频设备未就绪"), juce::dontSendNotification);
    }

    if (scanProgress.scanning)
    {
        pluginStatus.setText(utf8("正在扫描音源：")
                                + juce::String(juce::roundToInt(scanProgress.fraction * 100.0f)) + "%",
                             juce::dontSendNotification);
        scanPluginsButton.setEnabled(false);
        loadPluginButton.setEnabled(false);
    }
    else
    {
        scanPluginsButton.setEnabled(isActivated);
        loadPluginButton.setEnabled(isActivated && pluginSelector.getSelectedId() > 0);
        if (! pluginChoicesLoaded && scanProgress.fraction >= 1.0f)
            refreshPluginChoices();
    }
    savePresetButton.setEnabled(isActivated && pluginHost.hasPlugin());
    loadPresetButton.setEnabled(isActivated && presetSelector.getSelectedId() > 0);
    defaultPresetButton.setEnabled(isActivated && presetSelector.getSelectedId() > 0);
    deletePresetButton.setEnabled(isActivated && presetSelector.getSelectedId() > 0);
    loadEffectButton.setEnabled(isActivated && pluginHost.hasPlugin() && effectSelector.getSelectedId() > 0);
    removeEffectButton.setEnabled(isActivated && pluginHost.hasEffect());
    pluginEditorButton.setEnabled(isActivated && pluginHost.hasPlugin());
    effectEditorButton.setEnabled(isActivated && pluginHost.hasEffect());
    bypassEffectButton.setEnabled(isActivated && pluginHost.hasEffect());
    recordButton.setEnabled((isActivated || recorder.isRecording() || windowRecorder.busy()) && !windowRecorder.stopping());
    if (recorder.isRecording() || (windowRecorder.busy() && windowRecorder.isAudioOnly()))
    {
        recordButton.setButtonText(utf8(windowRecorder.stopping()?"正在保存…":"■ 停止并保存"));
        const auto seconds = juce::roundToInt(recorder.isRecording()?recorder.getElapsedSeconds():windowRecorder.elapsedSeconds());
        recordingStatus.setText(utf8("正在录音  ") + juce::String::formatted("%02d:%02d", seconds / 60, seconds % 60),
                                juce::dontSendNotification);
    }
    if (breathDetectionActive && webBreathDetectionActive)
    {
        using Phase = fengyin::GuidedBreathMatch::Phase;
        const auto result = midi.pollGuidedBreathMatch(juce::Time::getMillisecondCounterHiRes());
        if (result.phase != Phase::waiting && result.phase != guidedMatchPhase)
        {
            guidedMatchPhase = result.phase;
            if (result.phase == Phase::matched)
            {
                breathDetectionActive = webBreathDetectionActive = false;
                lastWebStateAtMs = 0;
                emitGuidedMatch("matched");
            }
            else emitGuidedMatch(result.phase == Phase::ambiguous ? "ambiguous" : "listening");
        }
    }
    else if (breathDetectionActive)
    {
        const auto remaining = juce::jmax(0, juce::roundToInt((breathDetectionEndsAtMs - juce::Time::getMillisecondCounterHiRes()) / 1000.0));
        deviceStatus.setText(utf8("请持续吹奏一个长音…还剩 ") + juce::String(remaining) + utf8(" 秒"), juce::dontSendNotification);
        if (juce::Time::getMillisecondCounterHiRes() >= breathDetectionEndsAtMs)
        {
            breathDetectionActive = false;
            const auto controller = midi.finishBreathDetection(true);
            juce::AlertWindow::showMessageBoxAsync(controller >= 0 ? juce::MessageBoxIconType::InfoIcon
                                                                        : juce::MessageBoxIconType::WarningIcon,
                    controller >= 0 ? utf8("识别成功") : utf8("没有识别到气息"),
                    controller >= 0 ? utf8("已自动设置气息控制器 CC") + juce::String(controller)
                                    : utf8("请确认电吹管已经连接，再吹一个音量由弱到强的长音。"));
            webBreathDetectionActive = false;
        }
    }
    else if (snapshot.deviceConnected)
    {
        deviceStatus.setText(utf8("● ") + midi.getConnectedDeviceName() + utf8(" · MIDI 信号已连接"),
                             juce::dontSendNotification);
        noteLabel.setText(snapshot.lastNote >= 0 ? midiNoteName(snapshot.lastNote) : "—",
                          juce::dontSendNotification);
        breathLabel.setText(utf8("气息强度 ") + juce::String(juce::roundToInt(snapshot.breath * 100.0f)) + "%",
                            juce::dontSendNotification);
    }
    else
    {
        const auto simulatedBreath = 0.0f;
        snapshot.breath = simulatedBreath;
        deviceStatus.setText(utf8("○ 未检测到电吹管"), juce::dontSendNotification);
        noteLabel.setText("—", juce::dontSendNotification);
        breathLabel.setText(utf8("气息强度 ") + juce::String(juce::roundToInt(simulatedBreath * 100.0f)) + "%",
                            juce::dontSendNotification);
    }
    if (webInterface == nullptr || !webInterfaceReady) repaint();
}

void MainComponent::emitSuperLowLatencyState(const juce::String& overrideMessage)
{
    if (webInterface == nullptr) return;
    auto status = windowsLowLatencyOptimizer.getStatus();
    status.running = superLowLatencyRunning;
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty("supported", status.supported);
    result->setProperty("eligibleDeviceFound", status.eligibleDeviceFound);
    result->setProperty("running", status.running);
    result->setProperty("canRestore", status.canRestore);
    result->setProperty("restartRequired", status.restartRequired);
    result->setProperty("deviceName", status.deviceName);
    result->setProperty("state", status.running ? "running" : status.state);
    result->setProperty("message", overrideMessage.isNotEmpty() ? overrideMessage : status.message);
    webInterface->emitEventIfBrowserIsVisible("superLowLatencyState", juce::var(result.release()));
}

void MainComponent::startSuperLowLatencyOptimisation(bool restore)
{
    if(windowRecorder.busy()){emitSuperLowLatencyState(utf8("请先停止并保存录屏，再切换音频链路"));return;}
    if (superLowLatencyRunning) return;
    const auto status = windowsLowLatencyOptimizer.getStatus();
    if (! status.supported)
    {
        emitSuperLowLatencyState(status.message);
        return;
    }
    if (restore && ! status.canRestore)
    {
        emitSuperLowLatencyState(utf8("没有找到可恢复的原驱动备份。"));
        return;
    }
    if (! restore && ! status.eligibleDeviceFound)
    {
        emitSuperLowLatencyState(utf8("未找到适用的 Realtek / Senary / C-Media 板载声卡，未修改系统。"));
        return;
    }
    // The user has confirmed the system-driver operation. Quiesce our own
    // playback instead of treating the last MIDI note as an active performer.
    if (recorder.isRecording()) toggleRecording();
    pauseAccompaniment();
    videoPlaybackActive = false;
    pluginHost.resetPerformance();
    testSynth.resetPerformance();
    if (webInterface != nullptr)
        webInterface->emitEventIfBrowserIsVisible("pauseForDriverChange", juce::var());
    const auto launched = restore ? windowsLowLatencyOptimizer.launchRestore()
                                  : windowsLowLatencyOptimizer.launchOptimisation();
    if (! launched)
    {
        emitSuperLowLatencyState(utf8("未获得管理员权限，系统设置没有更改。"));
        return;
    }
    superLowLatencyRunning = true;
    midi.setPerformanceSink(nullptr);
    superLowLatencyPollTicks = 0;
    emitSuperLowLatencyState(restore ? utf8("正在恢复原声卡驱动…")
                                     : utf8("正在备份原驱动并切换微软低延迟驱动…"));
}

void MainComponent::followSystemAudioOutputIfNeeded()
{
    if (! audio.systemDefaultOutputChanged()) return;

    // 切换 Windows 默认输出前先收音，避免正在发声的音符被遗留在旧设备。
    pluginHost.resetPerformance();
    testSynth.resetPerformance();
    if (recorder.isRecording()) toggleRecording();

    const auto shouldResumeAccompaniment = videoPlaybackActive && webVideoAudioReady;
    const auto resumePosition = webVideoAudioReady ? accompanimentPosition() : webVideoPosition;
    pauseAccompaniment();
    const auto changed = audio.followSystemDefaultOutput();

    if (shouldResumeAccompaniment)
    {
        if (fengyin::VlcVideoSurface::supported()) ++webVideoSeekRevision;
        seekAccompaniment(resumePosition);
        playAccompaniment();
    }
    if (! changed) return;

    const auto status = audio.getStatus();
    const auto message = utf8("已自动切换声音输出：") + status.deviceName;
    emitAudioSettingsState(true, message);
}

void MainComponent::startPluginScan()
{
    pluginChoicesLoaded = false;
    pluginSelector.clear(juce::dontSendNotification);
    pluginCatalog.startScan(pluginCatalog.getRecommendedVst3Paths(), true);
    pluginStatus.setText(utf8("正在准备扫描……"), juce::dontSendNotification);
}

void MainComponent::refreshPluginChoices()
{
    pluginSelector.clear(juce::dontSendNotification);
    effectSelector.clear(juce::dontSendNotification);
    cachedInstrumentPlugins.clear();
    cachedEffectPlugins.clear();
    const auto plugins = pluginCatalog.getPlugins();
    const auto swamPlugins = pluginCatalog.getSwamPlugins();
    int itemId = 1;
    const fengyin::SwamFamily familyOrder[] { fengyin::SwamFamily::saxophone, fengyin::SwamFamily::brass,
        fengyin::SwamFamily::woodwind, fengyin::SwamFamily::strings, fengyin::SwamFamily::other };
    for (const auto family : familyOrder)
    {
        bool headingAdded = false;
        for (const auto& plugin : swamPlugins)
            if (plugin.isInstrument
                && fengyin::SwamPluginClassifier::classify(plugin.name.toStdString(), plugin.manufacturerName.toStdString()) == family)
            {
                if (! headingAdded)
                {
                    pluginSelector.addSectionHeading(utf8(fengyin::SwamPluginClassifier::familyChineseName(family)));
                    headingAdded = true;
                }
                cachedInstrumentPlugins.add(plugin);
                pluginSelector.addItem(fengyin::instrumentDisplayName(plugin), itemId++);
            }
    }
    bool kongHeadingAdded = false, otherHeadingAdded = false;
    for (const auto& plugin : plugins)
    {
        bool isSwam = false;
        for (const auto& swam : swamPlugins)
            if (swam.createIdentifierString() == plugin.createIdentifierString())
                isSwam = true;
        const auto isKong = fengyin::SupportedInstrumentClassifier::classify(plugin.name, plugin.manufacturerName, plugin.fileOrIdentifier)
                          == fengyin::SupportedInstrumentClassifier::Brand::kong;
        const auto isKontakt = fengyin::SupportedInstrumentClassifier::classify(plugin.name, plugin.manufacturerName, plugin.fileOrIdentifier)
                          == fengyin::SupportedInstrumentClassifier::Brand::kontakt;
        if (! isSwam && (plugin.isInstrument || isKong))
        {
            if (isKong && ! kongHeadingAdded)
            {
                pluginSelector.addSectionHeading(utf8("民乐引擎"));
                kongHeadingAdded = true;
            }
            else if (! isKong && ! otherHeadingAdded)
            {
                pluginSelector.addSectionHeading(utf8("其他 VST3 音源"));
                otherHeadingAdded = true;
            }
            cachedInstrumentPlugins.add(plugin);
            pluginSelector.addItem(isKong || isKontakt || fengyin::SupportedInstrumentClassifier::classify(plugin.name,plugin.manufacturerName,plugin.fileOrIdentifier)==fengyin::SupportedInstrumentClassifier::Brand::sf2 ? fengyin::instrumentDisplayName(plugin)
                                          : plugin.name + utf8("（当前版本暂未支持）"), itemId++);
        }
        if (! plugin.isInstrument && ! isKong)
        {
            cachedEffectPlugins.add(plugin);
            effectSelector.addItem(plugin.name, cachedEffectPlugins.size());
        }
    }
    pluginChoicesLoaded = true;
    pluginStatus.setText(utf8("扫描完成，共找到 ") + juce::String(plugins.size()) + utf8(" 个音源或效果器"),
                         juce::dontSendNotification);
    tryAutoLoadDefaultPreset();
}

void MainComponent::loadSelectedPlugin()
{
    if (sf2ResourceResolving) return;
    interruptIdleVideoPreparation();
    const auto selectedIndex = pluginSelector.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow(selectedIndex, cachedInstrumentPlugins.size()))
    {
        pluginStatus.setText(utf8("请先选择一个音源"), juce::dontSendNotification);
        return;
    }

    const auto chosen = cachedInstrumentPlugins.getReference(selectedIndex);
    if (! fengyin::SupportedInstrumentClassifier::isSupported(chosen.name, chosen.manufacturerName, chosen.fileOrIdentifier))
    {
        const auto message = utf8("当前版本尚未支持所选音源，请关注后续版本升级。");
        pluginStatus.setText(message, juce::dontSendNotification);
        if (webInterface != nullptr)
        {
            auto result = std::make_unique<juce::DynamicObject>();
            result->setProperty("success", false);
            result->setProperty("message", message);
            webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result.release()));
        }
        return;
    }

    const auto brand = fengyin::SupportedInstrumentClassifier::classify(chosen.name, chosen.manufacturerName, chosen.fileOrIdentifier);
    if (brand == fengyin::SupportedInstrumentClassifier::Brand::sf2)
    {
        if (pluginLoading) return;
        pluginLoading = true;
        const auto audioStatus = audio.getStatus();
        pluginStatus.setText(utf8("正在准备 sf2格式音源，原音色保持可用…"), juce::dontSendNotification);
        auto safe = juce::Component::SafePointer<MainComponent>(this);
        pluginHost.loadAsync(chosen, audioStatus.sampleRate > 0 ? audioStatus.sampleRate : 48000,
            audioStatus.bufferSize > 0 ? audioStatus.bufferSize : 128,
            [safe](bool success, const juce::String& message)
            {
                if (!safe) return;
                safe->pluginLoading = false;
                if (success) {
                    safe->currentPresetDisplayName.clear(); safe->currentPresetId.clear(); safe->currentPresetIsCustom = false;
                    safe->currentPluginBrand = "sf2"; safe->currentInstrumentKey = "sf2-engine";
                    safe->currentInstrumentChineseName = utf8("sf2格式音源");
                    safe->activatePluginOutput(message);
                } else safe->pluginStatus.setText(utf8("加载失败，原音色保留：") + message, juce::dontSendNotification);
                if (safe->webInterface) {
                    auto* result = new juce::DynamicObject(); result->setProperty("success", success);
                    result->setProperty("message", success ? utf8("sf2格式音源已就绪，请打开界面选择文件") : message);
                    safe->webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result));
                }
            });
        return;
    }
    currentPresetDisplayName.clear();
    currentPresetId.clear();
    currentPresetIsCustom = false;
    currentPluginBrand = brand == fengyin::SupportedInstrumentClassifier::Brand::kong ? "kong"
        : brand == fengyin::SupportedInstrumentClassifier::Brand::kontakt ? "kontakt" : "swam";
    if (currentPluginBrand == "swam")
    {
        currentInstrumentKey = utf8(fengyin::SwamPluginClassifier::instrumentKey(chosen.name.toStdString()));
        currentInstrumentChineseName = utf8(fengyin::SwamPluginClassifier::instrumentChineseName(chosen.name.toStdString()));
    }
    else
    {
        currentInstrumentKey = "kong-engine";
        currentInstrumentChineseName = utf8("空音 Qin Engine");
    }

    const auto status = audio.getStatus();
    pluginStatus.setText(utf8("正在加载：") + chosen.name, juce::dontSendNotification);
    // A new instrument invalidates any pending effect factory callback.
    effectLoading = false;
    pluginLoading = true;
    midi.setPerformanceSink(nullptr);
    loadPluginButton.setEnabled(false);
    pluginHost.loadAsync(chosen,
                         status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
                         status.bufferSize > 0 ? status.bufferSize : 128,
                         [this](bool success, const juce::String& message)
                         {
                             pluginLoading = false;
                             loadPluginButton.setEnabled(true);
                             if (! success)
                             {
                                 useTestSynth();
                                 pluginStatus.setText(utf8("加载失败，已恢复测试音源：") + message,
                                                      juce::dontSendNotification);
                                 if (webInterface != nullptr)
                                 {
                                     auto result = std::make_unique<juce::DynamicObject>();
                                     result->setProperty("success", false);
                                     result->setProperty("message", message);
                                     webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result.release()));
                                 }
                                 return;
                             }
                             activatePluginOutput(message);
                             if (webInterface != nullptr)
                             {
                                 auto result = std::make_unique<juce::DynamicObject>();
                                 result->setProperty("success", true);
                                 result->setProperty("message", message);
                                 webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result.release()));
                             }
                         });
}

void MainComponent::loadKongInstrument(const juce::String& instrumentKey, const juce::String&)
{
    if (pluginLoading) return;
    juce::var entry;
    for (const auto& candidate : pluginCatalog.getKongInstruments())
        if (candidate.getProperty("key", {}).toString() == instrumentKey) { entry = candidate; break; }
    const auto report = [this](bool success, const juce::String& message)
    {
        pluginStatus.setText(message, juce::dontSendNotification);
        if (webInterface == nullptr) return;
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("success", success);
        result->setProperty("message", message);
        webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result.release()));
    };
    if (entry.isVoid()) { report(false, utf8("未找到该乐器的扫描记录，请重新扫描音源")); return; }
    const auto identifier = entry.getProperty("pluginId", {}).toString();
    const auto program = entry.getProperty("program", {}).toString();
    const auto name = entry.getProperty("name", {}).toString();
    const auto select = [this, instrumentKey, program, name, report]()
    {
        // Select while detached: a sampler may perform disk IO in setCurrentProgram.
        pluginHost.detach();
        const auto selected = pluginHost.selectProgramByAliases({ program });
        if (selected)
        {
            currentPluginBrand = "kong";
            currentInstrumentKey = instrumentKey;
            currentInstrumentChineseName = name;
            currentPresetDisplayName.clear();
            currentPresetId.clear();
            currentPresetIsCustom = false;
        }
        activatePluginOutput(pluginHost.getPluginName());
        report(selected, selected ? utf8("已载入：") + name
                                  : utf8("空音乐器选择失败，请重新扫描或检查音色库是否完整安装"));
    };
    if (pluginHost.hasPlugin() && pluginHost.getPluginIdentifier() == identifier) { select(); return; }
    juce::PluginDescription chosen;
    bool found = false;
    for (const auto& candidate : cachedInstrumentPlugins)
        if (candidate.createIdentifierString() == identifier) { chosen = candidate; found = true; break; }
    if (! found) { report(false, utf8("未找到对应的空音插件，请重新扫描")); return; }
    const auto status = audio.getStatus();
    pluginLoading = true;
    pluginHost.loadAsync(chosen, status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
        status.bufferSize > 0 ? status.bufferSize : 128,
        [this, select, report](bool success, const juce::String& message)
        {
            pluginLoading = false;
            if (! success) { useTestSynth(); report(false, utf8("空音载入失败：") + message); return; }
            currentPluginBrand = "kong";
            currentInstrumentKey = "kong-engine";
            currentInstrumentChineseName = utf8("空音 Qin Engine");
            select();
        });
}

void MainComponent::loadPublishedTone(const juce::String& catalogueId)
{
    leaveStage();
    const fengyin::PublishedToneDefinition* definition = nullptr;
    for (const auto& candidate : fengyin::publishedToneCatalog)
        if (catalogueId == utf8(candidate.id.data())) { definition = &candidate; break; }

    const auto report = [this](bool success, const juce::String& message)
    {
        pluginStatus.setText(message, juce::dontSendNotification);
        if (webInterface == nullptr) return;
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("success", success);
        result->setProperty("message", message);
        webInterface->emitEventIfBrowserIsVisible("pluginLoadResult", juce::var(result.release()));
    };
    if (definition == nullptr || definition->kind == fengyin::PublishedToneKind::swamStyle)
    {
        report(false, utf8("未找到内置音色方案"));
        return;
    }
    const auto asset = embeddedToneAsset(definition->assetName);
    if (asset.data == nullptr || asset.size <= 0)
    {
        report(false, utf8("内置音色数据缺失，请重新安装风吟"));
        return;
    }

    if (definition->kind == fengyin::PublishedToneKind::swamPackage || definition->kind == fengyin::PublishedToneKind::kongPackage || definition->kind == fengyin::PublishedToneKind::kontaktPackage || definition->kind == fengyin::PublishedToneKind::sf2Package)
    {
        std::optional<fengyin::SoundPreset> imported;
        if (const auto cached = publishedPresetCache.find(catalogueId); cached != publishedPresetCache.end())
            imported = cached->second;
        else
        {
        const auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
            .getNonexistentChildFile("fengyin-release-tone", ".fytonepack", false);
        if (! file.replaceWithData(asset.data, static_cast<size_t>(asset.size)))
        {
            report(false, utf8("无法准备内置音色数据"));
            return;
        }
        juce::String error;
        imported = fengyin::TonePackage::read(file, error);
        file.deleteFile();
        if (! imported)
        {
            report(false, utf8("内置音色校验失败：") + error);
            return;
        }
        publishedPresetCache[catalogueId] = *imported;
        }
        auto preset = *imported;
        fengyin::applyPublishedReverbDefault(definition->kind,preset);
        preset.id = utf8(definition->id.data());
        preset.name = utf8(definition->name.data());
        preset.studioDraft = false;
        preset.published = true;
        preset.customTone = false;
        loadPreset(preset, [this, definition, report](bool success, const juce::String& message)
        {
            if (success)
            {
                currentToneStyleId = utf8(definition->styleId.data());
                currentPresetDisplayName = utf8(definition->name.data());
                currentPresetId.clear();
                currentPresetIsCustom = false;
            }
            report(success, message);
        });
        return;
    }

    juce::PluginDescription qin;
    bool found = false;
    for (const auto& candidate : cachedInstrumentPlugins)
        if (fengyin::SupportedInstrumentClassifier::classify(candidate.name, candidate.manufacturerName,
                                                               candidate.fileOrIdentifier)
            == fengyin::SupportedInstrumentClassifier::Brand::kong)
        { qin = candidate; found = true; break; }
    if (! found)
    {
        report(false, utf8("未找到 QinEngineV3，请先安装空音并重启风吟"));
        return;
    }

    juce::MemoryBlock project(asset.data, static_cast<size_t>(asset.size));
    const auto pluginState = fengyin::KongReleaseStates::read(
        juce::String::fromUTF8(BinaryData::releasestates_xml, BinaryData::releasestates_xmlSize),
        utf8(definition->assetName.data()));
    if (pluginState.getSize() == 0)
    {
        report(false, utf8("内置空音方案损坏，未加载"));
        return;
    }
    fengyin::SoundPreset preset;
    preset.id = utf8(definition->id.data());
    preset.name = utf8(definition->name.data());
    preset.pluginIdentifier = qin.createIdentifierString();
    preset.instrumentDescriptionXml = qin.createXml()->toString();
    preset.pluginBrand = "kong";
    preset.instrumentKey = utf8(definition->instrumentKey.data());
    preset.instrumentChineseName = utf8(definition->name.data());
    preset.toneStyleId = preset.baseToneStyleId = utf8(definition->styleId.data());
    preset.samplerState = pluginState;
    preset.containerProjectState = project;
    preset.containerInstrument = true;
    preset.containerAdapter = "kong-v3";
    preset.published = true;
    const auto settings = kongReleaseSettings(definition->instrumentKey);
    preset.eqTone = settings.tone;
    preset.warmth = settings.warmth;
    preset.reverbMix = settings.reverbMix;
    preset.compressionThreshold = settings.compressionThreshold;
    preset.compressionRatio = settings.compressionRatio;
    preset.saturation = settings.saturation;
    preset.harshControl = settings.harshControl;
    preset.reverbRoomSize = settings.reverbRoomSize;
    preset.reverbDamping = settings.reverbDamping;
    preset.reverbWidth = settings.reverbWidth;
    preset.outputGain = settings.outputGain;
    preset.bass = settings.bass;
    preset.air = settings.air;
    if (pluginLoading)
    {
        report(false, utf8("音源正在加载，请稍候重试"));
        return;
    }
    const auto status = audio.getStatus();
    currentPluginBrand = "kong";
    currentInstrumentKey = preset.instrumentKey;
    currentInstrumentChineseName = preset.instrumentChineseName;
    pluginStatus.setText(utf8("正在加载空音方案：") + preset.name, juce::dontSendNotification);
    effectLoading = false;
    pluginLoading = true;
    pluginHost.loadAsync(qin,
        status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
        status.bufferSize > 0 ? status.bufferSize : 128,
        pluginState,
        [this, preset, definition, report](bool loaded, const juce::String& message)
        {
            if (! loaded)
            {
                pluginLoading = false;
                useTestSynth();
                report(false, utf8("空音方案加载失败：") + message);
                return;
            }
            // The KAM-backed QinEngine instance must become the live audio
            // source before its FengYin effects are restored.  Previously this
            // path only changed UI/preset state and left the old SWAM audible.
            activatePluginOutput(message, false);
            pluginLoading = false;
            completeLoadedPreset(preset, [this, definition, report](bool success, const juce::String& result)
            {
                if (success)
                {
                    currentToneStyleId = utf8(definition->styleId.data());
                    currentPresetDisplayName = utf8(definition->name.data());
                    currentPresetId.clear();
                    currentPresetIsCustom = false;
                }
                report(success, result);
            });
        });
}

void MainComponent::beginContainerInstrument(const juce::String& adapter)
{
    const auto emit = [this](bool success, const juce::String& stage, const juce::String& message)
    {
        if (webInterface == nullptr) return;
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("success", success);
        result->setProperty("stage", stage);
        result->setProperty("message", message);
        webInterface->emitEventIfBrowserIsVisible("containerInstrumentResult", juce::var(result.release()));
    };
    if (pluginLoading) { emit(false, "error", utf8("音源正在加载，请稍候重试")); return; }
    const auto* adapterDefinition = fengyin::ContainerPluginAdapterCatalog::find(adapter);
    if (adapterDefinition == nullptr || ! adapterDefinition->enabled)
    {
        emit(false, "error", utf8("该容器音源适配器尚未启用"));
        return;
    }

    juce::PluginDescription chosen;
    bool found = false;
    for (const auto& candidate : cachedInstrumentPlugins)
        if (fengyin::SupportedInstrumentClassifier::classify(candidate.name, candidate.manufacturerName,
                                                              candidate.fileOrIdentifier)
            == (adapter == "kontakt" ? fengyin::SupportedInstrumentClassifier::Brand::kontakt : fengyin::SupportedInstrumentClassifier::Brand::kong))
        {
            chosen = candidate;
            found = true;
            break;
        }
    if (! found)
    {
        emit(false, "error", adapter=="kontakt" ? utf8("没有找到Kontakt，请先安装并扫描音源") : utf8("没有找到 QinEngineV3，请先扫描音源"));
        return;
    }

    captureToneBeforePresetEdit();
    const auto ready = [this, emit, adapter]()
    {
        currentPluginBrand = adapter=="kontakt" ? "kontakt" : "kong";
        currentInstrumentKey = "container-draft";
        currentInstrumentChineseName = adapter=="kontakt" ? utf8("正在添加Kontakt音色") : utf8("正在添加空音乐器");
        currentPresetDisplayName.clear();
        currentPresetId.clear();
        currentPresetIsCustom = false;
        containerInstrumentDraftActive = true;
        containerInstrumentDraftAdapter = adapter;
        containerInstrumentStateBeforeSelection = pluginHost.captureContainerState();
        containerInstrumentPendingState.reset();
        containerInstrumentPendingProject.reset();
        activatePluginOutput(pluginHost.getPluginName());
        const auto opened = pluginHost.showPluginEditor(false);
        emit(opened, opened ? "ready" : "error", opened
            ? (adapter=="kontakt" ? utf8("请在Kontakt原厂窗口选择音色库，确认能发声后返回风吟") : utf8("请在空音窗口点击“＋”并选择乐器，完成后返回风吟"))
            : utf8("无法打开空音原厂界面"));
    };

    // Always create a fresh container instance. Reusing the currently sounding
    // instance would retain its slots and could make two instruments respond to
    // the same MIDI channel after the user presses “+”.
    const auto status = audio.getStatus();
    pluginLoading = true;
    emit(true, "loading", utf8("正在打开 QinEngineV3……"));
    pluginHost.loadAsync(chosen, status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
        status.bufferSize > 0 ? status.bufferSize : 128,
        [this, ready, emit](bool success, const juce::String& message)
        {
            pluginLoading = false;
            if (! success)
            {
                emit(false, "error", utf8("空音加载失败：") + message);
                restoreToneBeforePresetEdit();
                return;
            }
            ready();
        });
}

void MainComponent::commitContainerInstrument(const juce::String& name)
{
    const auto emit = [this](bool success, const juce::String& stage, const juce::String& message)
    {
        if (webInterface == nullptr) return;
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("success", success);
        result->setProperty("stage", stage);
        result->setProperty("message", message);
        webInterface->emitEventIfBrowserIsVisible("containerInstrumentResult", juce::var(result.release()));
    };
    if (! containerInstrumentDraftActive || ! pluginHost.hasPlugin())
    {
        emit(false, "error", utf8("添加流程已失效，请重新点击“添加空音乐器”"));
        return;
    }
    const bool isKontakt=containerInstrumentDraftAdapter=="kontakt";
    if (isKontakt ? containerInstrumentPendingState.getSize()==0 : containerInstrumentPendingProject.getSize() == 0)
    {
        const auto state = pluginHost.captureContainerState();
        if (state.getSize() == 0)
        {
            emit(false, "error", utf8("没有读取到空音乐器状态，请在原厂界面重新选择乐器"));
            return;
        }
        const auto unchanged = state.getSize() == containerInstrumentStateBeforeSelection.getSize()
            && (state.getSize() == 0 || std::memcmp(state.getData(), containerInstrumentStateBeforeSelection.getData(),
                                                    state.getSize()) == 0);
        if (unchanged)
        {
            emit(false, "error", utf8("尚未检测到新乐器，请先在空音窗口点击“＋”选择乐器和奏法"));
            return;
        }
        const auto project = isKontakt ? juce::MemoryBlock() : fengyin::KongProjectFile::fromPluginState(state);
        if (!isKontakt && project.getSize() == 0)
        {
            emit(false, "error", utf8("未读取到已选的乐器和奏法，请在空音里完成选择后重试"));
            return;
        }
        containerInstrumentPendingState = state;
        containerInstrumentPendingProject = project;
        pluginHost.closePluginEditor(false);
        emit(true, "captured", utf8("已保存当前乐器和奏法，请给这个音色起个名字"));
        return;
    }
    if (name.isEmpty()) { emit(false, "error", utf8("请填写音色名称")); return; }
    for (const auto& existing : cachedPresets)
        if (existing.containerInstrument && existing.pluginBrand == "kong"
            && existing.name.equalsIgnoreCase(name))
        {
            emit(false, "error", utf8("已经有同名音色，请换一个名称"));
            return;
        }

    const auto state = containerInstrumentPendingState;
    const auto project = containerInstrumentPendingProject;
    const auto description = fengyin::KongProjectFile::describe(project);
    if (!isKontakt && ! description.has_value()) { emit(false, "error", utf8("空音 KAM 状态无效，请重新选择")); return; }
    const auto* instrument = isKontakt ? nullptr : fengyin::KongInstrumentCatalog::matchProgram(description->kai);

    fengyin::SoundPreset preset;
    preset.id = juce::Uuid().toString();
    preset.name = name;
    preset.pluginIdentifier = pluginHost.getPluginIdentifier();
    preset.pluginBrand = isKontakt ? "kontakt" : "kong";
    preset.instrumentDescriptionXml=pluginHost.getInstrumentDescriptionXml();
    preset.containerInstrument = true;
    preset.containerAdapter = containerInstrumentDraftAdapter;
    preset.instrumentKey = isKontakt ? "container:kontakt:"+preset.id : instrument != nullptr ? juce::String(instrument->key)
        : "container:" + containerInstrumentDraftAdapter + ":" + description->kai.toLowerCase();
    preset.instrumentChineseName = instrument != nullptr ? utf8(instrument->chineseName) : name;
    preset.samplerState = state;
    preset.containerProjectState = project;
    preset.customTone = true;
    preset.baseToneStyleId = "natural";
    preset.toneStyleId = "natural";
    const auto settings = masterOutput.getToneStyle();
    preset.eqTone = settings.tone;
    preset.warmth = settings.warmth;
    preset.reverbMix = settings.reverbMix;
    preset.compressionThreshold = settings.compressionThreshold;
    preset.compressionRatio = settings.compressionRatio;
    preset.saturation = settings.saturation;
    preset.harshControl = settings.harshControl;
    preset.reverbRoomSize = settings.reverbRoomSize;
    preset.reverbDamping = settings.reverbDamping;
    preset.reverbWidth = settings.reverbWidth;
    preset.outputGain = settings.outputGain;
    preset.bass = settings.bass;
    preset.air = settings.air;
    if (! presetStore.save(preset))
    {
        emit(false, "error", utf8("保存失败，请检查磁盘空间"));
        return;
    }

    // Saving must not tear down the instance that was just proven audible.
    // The editor can be closed only after both VST and KAM state are retained.
    pluginHost.closePluginEditor(false);

    currentPluginBrand = preset.pluginBrand;
    currentInstrumentKey = preset.instrumentKey;
    currentInstrumentChineseName = preset.instrumentChineseName;
    currentPresetDisplayName = preset.name;
    currentPresetId = preset.id;
    currentPresetIsCustom = true;
    pluginHost.configureKongTechniqueProfile(currentPluginBrand == "kong" ? currentInstrumentKey : juce::String(),preset.kongTechniques);
    midi.setTechniqueContext(currentInstrumentKey);
    containerInstrumentDraftActive = false;
    containerInstrumentDraftAdapter.clear();
    containerInstrumentStateBeforeSelection.reset();
    containerInstrumentPendingState.reset();
    containerInstrumentPendingProject.reset();
    editingReturnValid = false;
    applyGlobalReverb();
    refreshPresetChoices();
    pluginStatus.setText(utf8("已添加空音音色：") + name, juce::dontSendNotification);
    emit(true, "saved", utf8("已添加：") + name);
}

void MainComponent::cancelContainerInstrument()
{
    if (! containerInstrumentDraftActive) return;
    containerInstrumentDraftActive = false;
    containerInstrumentDraftAdapter.clear();
    containerInstrumentStateBeforeSelection.reset();
    containerInstrumentPendingState.reset();
    containerInstrumentPendingProject.reset();
    restoreToneBeforePresetEdit();
}

void MainComponent::loadSelectedEffect()
{
    interruptIdleVideoPreparation();
    if (! studioUnlocked || effectLoading || pluginLoading) return;
    const auto index = effectSelector.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow(index, cachedEffectPlugins.size()) || ! pluginHost.hasPlugin()) return;
    const auto chosen = cachedEffectPlugins.getReference(index);
    const auto status = audio.getStatus();
    effectStatus.setText(utf8("正在加载效果器：") + chosen.name, juce::dontSendNotification);
    effectLoading = true;
    loadEffectButton.setEnabled(false);
    pluginHost.loadEffectAsync(chosen, status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
        status.bufferSize > 0 ? status.bufferSize : 128,
        [this](bool success, const juce::String& message)
        {
            effectLoading = false;
            loadEffectButton.setEnabled(true);
            if (success)
            {
                bypassEffectButton.setToggleState(false, juce::dontSendNotification);
                bypassEffectButton.setButtonText(utf8("旁通"));
            }
            effectStatus.setText(success ? utf8("当前效果器：") + message : utf8("效果器加载失败：") + message,
                                 juce::dontSendNotification);
            if (webInterface) webInterface->emitEventIfBrowserIsVisible("editorResult",
                success ? utf8("效果器已加入串联链路：") + message : utf8("效果器加载失败：") + message);
        });
}

void MainComponent::removeEffect()
{
    if(pluginHost.usesDjSource()) {
        if(webInterface)webInterface->emitEventIfBrowserIsVisible("editorResult",utf8("DJ 音色保留原效果链；可在效果器列表中旁通混响"));
        return;
    }
    effectLoading = false;
    pluginHost.unloadEffect();
    bypassEffectButton.setToggleState(false, juce::dontSendNotification);
    bypassEffectButton.setButtonText(utf8("旁通"));
    effectStatus.setText(utf8("效果器：未使用"), juce::dontSendNotification);
}

void MainComponent::useTestSynth()
{
    masterOutput.setSourceEffectsBypassed(false);
    effectLoading = false;
    midi.setPerformanceSink(nullptr);
    pluginHost.detach();
    pluginHost.unload();
    audio.getDeviceManager().removeAudioCallback(&testSynth);
    audio.getDeviceManager().addAudioCallback(&testSynth);
    midi.setPerformanceSink(recordingPerformancePaused?nullptr:&testSynth);
    masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::generic);
    currentPluginBrand.clear();
    currentInstrumentKey.clear();
    currentInstrumentChineseName.clear();
}

void MainComponent::refreshPresetChoices()
{
    cachedPresets = presetStore.loadAll();
    std::sort(cachedPresets.begin(), cachedPresets.end(), [](const auto& a, const auto& b)
    { return a.name.compareIgnoreCase(b.name) < 0; });
    presetSelector.clear(juce::dontSendNotification);
    for (int i = 0; i < cachedPresets.size(); ++i)
    {
        const auto& preset = cachedPresets.getReference(i);
        const auto isDefault = preset.id == presetStore.getDefaultId();
        presetSelector.addItem(preset.name + (isDefault ? utf8(" · 默认") : juce::String()), i + 1);
    }
}

void MainComponent::saveCurrentPreset()
{
    if (! pluginHost.hasPlugin())
    {
        pluginStatus.setText(utf8("请先加载一个 VST3 音源"), juce::dontSendNotification);
        return;
    }

    juce::String initialName = utf8(fengyin::SwamPluginClassifier::instrumentChineseName(pluginHost.getPluginName().toStdString()));
    for (const auto& existing : cachedPresets)
        if (existing.id == editingPresetId) initialName = existing.name;
    const auto isEditing = editingPresetId.isNotEmpty();
    savePresetDialog = std::make_unique<juce::AlertWindow>(isEditing ? utf8("保存方案修改") : utf8("保存音色方案"),
                                                           isEditing ? utf8("修改名称或直接保存，将覆盖原来的方案。")
                                                                     : utf8("给这套音源和效果器起一个容易记住的名字。"),
                                                           juce::MessageBoxIconType::QuestionIcon);
    savePresetDialog->addTextEditor("name",
        initialName,
        utf8("方案名称"));
    savePresetDialog->addButton(utf8("保存"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    savePresetDialog->addButton(utf8("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    savePresetDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        if (result == 1 && savePresetDialog != nullptr)
            commitCurrentPreset(savePresetDialog->getTextEditorContents("name").trim());
        else
            editingPresetId.clear();
        savePresetDialog.reset();
    }), false);
}

void MainComponent::commitCurrentPreset(const juce::String& name)
{
    if (name.isEmpty()) return;
    fengyin::SoundPreset preset;
    if (editingPresetId.isNotEmpty())
        for (const auto& existing : cachedPresets)
            if (existing.id == editingPresetId) { preset = existing; break; }
    preset.id = editingPresetId.isNotEmpty() ? editingPresetId : juce::Uuid().toString();
    preset.name = name;
    preset.pluginIdentifier = pluginHost.getPluginIdentifier();
    preset.instrumentDescriptionXml = pluginHost.getInstrumentDescriptionXml();
    preset.instrumentState = currentPluginBrand == "kong" ? juce::MemoryBlock() : pluginHost.captureInstrumentState();
    if (currentPluginBrand == "sf2") {
        const auto state=fengyin::sf2::State::decode(preset.instrumentState.getData(),int(preset.instrumentState.getSize()));
        if(!state || !state->hasResource() || !state->ready || state->error.isNotEmpty()) {
            pluginStatus.setText(utf8("SF2 尚未就绪，请选好音源并停吹完成加载后再保存"),juce::dontSendNotification);
            if(webInterface)webInterface->emitEventIfBrowserIsVisible("studioSaveResult",juce::String());
            return;
        }
    }
    preset.effects = pluginHost.captureEffectChain();
    preset.djSource = pluginHost.getDjSource();
    preset.performanceReverb=pluginHost.usesPerformanceReverb();
    preset.toneParameters = pluginHost.captureToneParameters();
    preset.samplerState = currentPluginBrand == "kong" ? pluginHost.captureContainerState()
        : currentPluginBrand=="kontakt" ? preset.instrumentState : juce::MemoryBlock();
    preset.swamBreathGrowl = currentPluginBrand == "swam" && pluginHost.usesSwamBreathGrowl();
    preset.kongTechniques=currentPluginBrand=="kong" ? pluginHost.getKongTechniqueProfile() : fengyin::KongTechniqueProfile{};
    if (currentPluginBrand == "kong")
    {
        auto previousProject=preset.containerProjectState;
        if(previousProject.getSize()==0)
            for(const auto& existing:cachedPresets)
                if(existing.id==currentPresetId) {previousProject=existing.containerProjectState;break;}
        preset.containerProjectState = fengyin::KongProjectFile::fromPluginState(preset.samplerState,previousProject);
    }
    preset.instrumentModelIndex = pluginHost.getCurrentInstrumentModelIndex();
    preset.instrumentModelName = pluginHost.getCurrentInstrumentModelName();
    preset.eqTone = masterOutput.getEqTone();
    preset.warmth = masterOutput.getWarmth();
    preset.reverbMix = preset.performanceReverb?pluginHost.getPerformanceReverbMix():masterOutput.getReverbMix();
    const auto settings = masterOutput.getToneStyle();
    preset.compressionThreshold = settings.compressionThreshold;
    preset.compressionRatio = settings.compressionRatio;
    preset.saturation = settings.saturation;
    preset.harshControl = settings.harshControl;
    preset.reverbRoomSize = settings.reverbRoomSize;
    preset.reverbDamping = settings.reverbDamping;
    preset.reverbWidth = settings.reverbWidth;
    preset.outputGain = settings.outputGain;
    preset.bass = settings.bass;
    preset.air = settings.air;
    preset.toneStyleId = currentToneStyleId;
    preset.baseToneStyleId = currentToneStyleId;
    preset.pluginBrand = currentPluginBrand;
    preset.instrumentKey = currentInstrumentKey;
    preset.instrumentChineseName = currentInstrumentChineseName;
    preset.pluginProgramName = pluginHost.getCurrentProgramName();
    preset.customTone = true;
    if (preset.containerAdapter.isEmpty() && currentInstrumentKey.startsWith("container:"))
    {
        preset.containerInstrument = true;
        preset.containerAdapter = currentPluginBrand=="kontakt" ? "kontakt" : "kong-v3";
        if(currentPluginBrand=="kontakt") preset.samplerState=preset.instrumentState;
    }

    if (presetStore.save(preset))
    {
        const auto savedId = preset.id;
        editingPresetId.clear();
        editingReturnValid = false;
        applyGlobalReverb();
        refreshPresetChoices();
        for (int i = 0; i < cachedPresets.size(); ++i)
            if (cachedPresets.getReference(i).id == savedId)
                presetSelector.setSelectedId(i + 1, juce::dontSendNotification);
        pluginStatus.setText(utf8("音色方案已保存或更新"), juce::dontSendNotification);
    }
    else
    {
        pluginStatus.setText(utf8("保存失败，请检查磁盘空间"), juce::dontSendNotification);
    }
}

fengyin::ToneStyleSettings MainComponent::customToneSettingsFromPayload(const juce::var& payload) const
{
    auto result = currentBaseToneSettings;
    const auto normal = [&payload](const char* name, double fallback)
    {
        return juce::jlimit(0.0, 1.0, static_cast<double>(payload.getProperty(name, fallback * 100.0)) / 100.0);
    };
    const auto bass = normal("bass", 0.5);
    result.tone = static_cast<float>(normal("brightness", (result.tone + 1.0f) * 0.5f) * 2.0 - 1.0);
    result.bass = static_cast<float>(bass * 2.0 - 1.0);
    result.air = static_cast<float>(normal("air", result.air));
    result.warmth = static_cast<float>(normal("warmth", result.warmth));
    const auto compression = normal("compression", 0.35);
    result.compressionThreshold = static_cast<float>(0.85 - compression * 0.55);
    result.compressionRatio = static_cast<float>(1.0 + normal("ratio", (result.compressionRatio - 1.0) / 3.0) * 3.0);
    result.saturation = static_cast<float>(normal("saturation", result.saturation / 0.35f) * 0.35);
    result.harshControl = static_cast<float>(normal("harsh", result.harshControl / 0.35f) * 0.35);
    result.reverbMix = static_cast<float>(normal("reverb", result.reverbMix / 0.6f) * 0.6);
    result.reverbRoomSize = static_cast<float>(normal("room", result.reverbRoomSize));
    result.reverbDamping = static_cast<float>(normal("damping", result.reverbDamping));
    result.reverbWidth = static_cast<float>(normal("width", result.reverbWidth));
    result.outputGain = static_cast<float>(normal("output", result.outputGain / 2.0) * 2.0);
    return result;
}

void MainComponent::commitCustomPreset(const juce::String& name, const juce::String& baseStyleId, bool publish)
{
    if (name.isEmpty() || ! studioUnlocked || studioInstrumentName.isEmpty() || ! pluginHost.hasPlugin())
    {
        if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioSaveResult", juce::String());
        return;
    }
    fengyin::SoundPreset preset;
    for (const auto& existing : cachedPresets)
        if (editingPresetId.isNotEmpty() && existing.id == editingPresetId)
        {
            preset = existing;
            break;
        }
    // Saving a draft must not silently change an already published tone.
    if (preset.published && !publish) preset.id.clear();
    if (preset.id.isEmpty()) preset.id = juce::Uuid().toString();
    preset.name = name;
    preset.pluginIdentifier = pluginHost.getPluginIdentifier();
    preset.published = publish;
    preset.studioDraft = !publish;
    preset.instrumentDescriptionXml = pluginHost.getInstrumentDescriptionXml();
    preset.instrumentState = currentPluginBrand == "kong" ? juce::MemoryBlock() : pluginHost.captureInstrumentState();
    if (currentPluginBrand == "sf2") {
        const auto state=fengyin::sf2::State::decode(preset.instrumentState.getData(),int(preset.instrumentState.getSize()));
        if(!state || !state->hasResource() || !state->ready || state->error.isNotEmpty()) {
            pluginStatus.setText(utf8("SF2 尚未就绪，请选好音源并停吹完成加载后再保存"),juce::dontSendNotification);
            if(webInterface)webInterface->emitEventIfBrowserIsVisible("studioSaveResult",juce::String());
            return;
        }
    }
    preset.effects = pluginHost.captureEffectChain();
    preset.djSource = pluginHost.getDjSource();
    preset.performanceReverb=pluginHost.usesPerformanceReverb();
    preset.toneParameters = pluginHost.captureToneParameters();
    preset.samplerState = currentPluginBrand == "kong" ? pluginHost.captureContainerState()
        : currentPluginBrand=="kontakt" ? preset.instrumentState : juce::MemoryBlock();
    preset.swamBreathGrowl = currentPluginBrand == "swam" && pluginHost.usesSwamBreathGrowl();
    preset.kongTechniques=currentPluginBrand=="kong" ? pluginHost.getKongTechniqueProfile() : fengyin::KongTechniqueProfile{};
    if (currentPluginBrand == "kong")
    {
        auto previousProject=preset.containerProjectState;
        if(previousProject.getSize()==0)
            for(const auto& existing:cachedPresets)
                if(existing.id==currentPresetId) {previousProject=existing.containerProjectState;break;}
        preset.containerProjectState = fengyin::KongProjectFile::fromPluginState(preset.samplerState,previousProject);
        if (preset.containerProjectState.getSize() == 0)
            for (const auto& existing : cachedPresets)
                if (existing.instrumentKey == currentInstrumentKey && existing.containerProjectState.getSize() > 0)
                {
                    preset.containerProjectState = existing.containerProjectState;
                    break;
                }
        if (preset.samplerState.getSize() == 0 || preset.containerProjectState.getSize() == 0)
        {
            if (webInterface)
            {
                webInterface->emitEventIfBrowserIsVisible("studioSaveResult", juce::String());
                webInterface->emitEventIfBrowserIsVisible("editorResult", utf8("请先在空音界面选择乐器和奏法；当前状态不完整，未保存草稿"));
            }
            return;
        }
    }
    preset.instrumentModelIndex = pluginHost.getCurrentInstrumentModelIndex();
    preset.instrumentModelName = pluginHost.getCurrentInstrumentModelName();
    preset.pluginBrand = currentPluginBrand;
    preset.instrumentKey = currentInstrumentKey;
    preset.instrumentChineseName = studioInstrumentName;
    if (currentPluginBrand == "kong")
    {
        preset.containerInstrument = true;
        preset.containerAdapter = "kong-v3";
        if (const auto project = fengyin::KongProjectFile::describe(preset.containerProjectState))
        {
            const auto* definition = fengyin::KongInstrumentCatalog::matchProgram(project->kai);
            preset.instrumentKey = definition ? juce::String(definition->key) : "container:kong-v3:" + project->kai.toLowerCase();
        }
    }
    preset.pluginProgramName = pluginHost.getCurrentProgramName();
    preset.customTone = true;
    if (preset.containerAdapter.isEmpty() && currentInstrumentKey.startsWith("container:"))
    {
        preset.containerInstrument = true;
        preset.containerAdapter = currentPluginBrand=="kontakt" ? "kontakt" : "kong-v3";
        if(currentPluginBrand=="kontakt") preset.samplerState=preset.instrumentState;
    }
    preset.baseToneStyleId = baseStyleId;
    preset.toneStyleId = baseStyleId;
    const auto settings = masterOutput.getToneStyle();
    preset.eqTone = settings.tone;
    preset.warmth = settings.warmth;
    preset.reverbMix = preset.performanceReverb?pluginHost.getPerformanceReverbMix():settings.reverbMix;
    preset.compressionThreshold = settings.compressionThreshold;
    preset.compressionRatio = settings.compressionRatio;
    preset.saturation = settings.saturation;
    preset.harshControl = settings.harshControl;
    preset.reverbRoomSize = settings.reverbRoomSize;
    preset.reverbDamping = settings.reverbDamping;
    preset.reverbWidth = settings.reverbWidth;
    preset.outputGain = settings.outputGain;
    preset.bass = settings.bass;
    preset.air = settings.air;
    if (presetStore.save(preset))
    {
        currentPresetDisplayName = name;
        currentPresetId = preset.id;
        currentPresetIsCustom = true;
        currentBaseToneSettings = settings;
        if(preset.performanceReverb)currentBaseToneSettings.reverbMix=preset.reverbMix;
        editingPresetId = preset.id;
        refreshPresetChoices();
        pluginStatus.setText(utf8("已保存草稿：") + name, juce::dontSendNotification);
        if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioSaveResult", preset.id);
    }
    else
    {
        pluginStatus.setText(utf8("保存失败，请检查磁盘空间"), juce::dontSendNotification);
        if (webInterface) webInterface->emitEventIfBrowserIsVisible("studioSaveResult", juce::String());
    }
}

void MainComponent::resolveSf2Resource(const fengyin::SoundPreset& preset,const juce::File& adjacent,
    std::function<void(bool,const juce::String&)> completion)
{
    const auto state=fengyin::sf2::State::decode(preset.instrumentState.getData(),int(preset.instrumentState.getSize()));
    if(!state || !state->hasResource() || sf2ResourceResolving) {completion(false,utf8("SF2 资源无效或正在处理"));return;}
    sf2ResourceResolving=true;
    auto safe=juce::Component::SafePointer<MainComponent>(this);
    const auto done=[safe,completion](bool ok,const juce::String& error) {
        if(!safe)return;safe->sf2ResourceResolving=false;
        juce::MessageManager::callAsync([safe]{if(safe)safe->sf2ResourceChooser.reset();});
        completion(ok,error);
    };
    const auto copy=[safe,state=*state,done](juce::File source) {
        juce::Thread::launch([safe,state,done,source] {
            juce::String error,hash;
            if(source.getSize()!=state.bytes || juce::SHA256(source).toHexString()!=state.hash)
                error=utf8("所选 SF2 与原方案不一致，未替换原音源");
            else { const auto result=fengyin::sf2::importResource(source,hash);if(result.failed())error=result.getErrorMessage(); }
            juce::MessageManager::callAsync([safe,done,error]{if(safe)done(error.isEmpty(),error);});
        });
    };
    auto source=fengyin::sf2::resourceFile(state->hash);
    if(!source.existsAsFile() && adjacent.isDirectory())source=adjacent.getChildFile(state->hash+".sf2");
    if(source.existsAsFile()){copy(source);return;}
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon,utf8("缺少 SF2 音源"),
        utf8("此方案需要：")+state->name+utf8("。请选择原 SF2 文件，风吟将校验并复制到音源目录。原音色保持可用。"),
        utf8("定位文件"),utf8("取消"),this,juce::ModalCallbackFunction::create([safe,copy,done](int result) {
            if(!safe)return;if(!result){done(false,utf8("已取消，原音色保留"));return;}
            safe->sf2ResourceChooser=std::make_unique<VideoFileChooser>(*safe,juce::File(),true);
            safe->sf2ResourceChooser->open([copy,done](const juce::File& file) {
                if(file.existsAsFile())copy(file);else done(false,utf8("已取消，原音色保留"));
            },[done](const juce::String& error){done(false,error);});
        }));
}

void MainComponent::importStudioPackage()
{
    if (! isActivated || ! studioUnlocked || studioImportChooser || pluginLoading || effectLoading || sf2ResourceResolving) return;
    studioImportChooser = std::make_unique<juce::FileChooser>(utf8("导入整套音色方案包"), juce::File(), "*.fytonepack");
    auto safe = juce::Component::SafePointer<MainComponent>(this);
    studioImportChooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe](const juce::FileChooser& chooser)
        {
            if (! safe) return;
            const auto file = chooser.getResult();
            juce::MessageManager::callAsync([safe] { if (safe) safe->studioImportChooser.reset(); });
            if (file == juce::File() || ! safe->studioUnlocked) return;
            const auto reply = [safe](bool success, bool loaded, const juce::String& message, const fengyin::SoundPreset& preset)
            {
                if (! safe || ! safe->webInterface) return;
                auto* result = new juce::DynamicObject();
                result->setProperty("success", success);
                result->setProperty("loaded", loaded);
                result->setProperty("message", message);
                result->setProperty("id", preset.id);
                result->setProperty("name", preset.name);
                result->setProperty("instrumentName", preset.instrumentChineseName);
                safe->webInterface->emitEventIfBrowserIsVisible("studioImportResult", juce::var(result));
            };
            juce::String error;
            auto imported = fengyin::TonePackage::read(file, error);
            if (! imported) { reply(false, false, error, {}); return; }
            auto finish=[safe,reply,draft=*imported](bool ready,const juce::String& error) mutable {
                if(!safe)return;
                if(!ready){reply(false,false,error,{});return;}
                if(draft.pluginBrand=="sf2") {
                    const auto base=draft.name;int suffix=1;
                    const auto exists=[&]{for(const auto& p:safe->cachedPresets)
                        if(p.studioDraft && p.instrumentChineseName==draft.instrumentChineseName && p.name==draft.name)return true;return false;};
                    while(exists())draft.name=base+utf8("（导入 ")+juce::String(suffix++)+utf8("）");
                    safe->captureToneBeforePresetEdit();
                    safe->loadPreset(draft,[safe,draft,reply](bool loaded,const juce::String& message){
                        if(!safe)return;
                        if(!loaded){reply(false,false,message,{});return;}
                        if(!safe->presetStore.save(draft)){
                            reply(false,true,utf8("音源已就绪，但草稿写入失败；请检查磁盘空间后另存方案"),draft);return;
                        }
                        safe->editingPresetId=draft.id;safe->refreshPresetChoices();
                        for(int i=0;i<safe->cachedPresets.size();++i)if(safe->cachedPresets[i].id==draft.id)
                            safe->presetSelector.setSelectedId(i+1,juce::dontSendNotification);
                        reply(true,true,utf8("SF2 方案包已完整导入：")+message,draft);
                    });return;
                }
            // Always a new draft, even when the package originated on this PC.
            const auto originalName = draft.name;
            int suffix = 1;
            const auto exists = [&safe, &draft]
            {
                for (const auto& existing : safe->cachedPresets)
                    if (existing.studioDraft && existing.instrumentChineseName == draft.instrumentChineseName
                        && existing.name == draft.name) return true;
                return false;
            };
            while (exists()) draft.name = originalName + utf8("（导入 ") + juce::String(suffix++) + utf8("）");
            if (! safe->presetStore.save(draft)) { reply(false, false, utf8("无法保存导入草稿，请检查磁盘空间"), {}); return; }
            safe->refreshPresetChoices();
            safe->captureToneBeforePresetEdit();
            safe->editingPresetId = draft.id;
            for (int i = 0; i < safe->cachedPresets.size(); ++i)
                if (safe->cachedPresets.getReference(i).id == draft.id)
                    safe->presetSelector.setSelectedId(i + 1, juce::dontSendNotification);
            safe->loadSelectedPreset([safe, preset = draft, reply](bool loaded, const juce::String& message)
            {
                if (! safe) return;
                if (! loaded) safe->editingPresetId.clear();
                reply(true, loaded, loaded ? utf8("方案包已导入：") + message
                    : utf8("方案已保存到草稿箱，但尚未完整加载：") + message, preset);
            });
            };
            if(imported->pluginBrand=="sf2")safe->resolveSf2Resource(*imported,file.getParentDirectory(),std::move(finish));
            else finish(true,{});
        });
}

void MainComponent::exportStudioDraft(const juce::String& id)
{
    const auto preset=presetStore.findById(id);
    if(!preset || !studioUnlocked || studioExportChooser || studioExportWriting)return;
    if(preset->pluginBrand!="sf2"){exportStudioDraftFile(id,false);return;}
    auto safe=juce::Component::SafePointer<MainComponent>(this);
    juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::QuestionIcon,utf8("导出 SF2 方案"),
        utf8("是否连同 SF2 音源文件一起导出？请确保拥有该音源的转移或分发权限。"),
        utf8("连同音源"),utf8("仅导出方案"),utf8("取消"),this,
        juce::ModalCallbackFunction::create([safe,id](int result){if(safe && result) safe->exportStudioDraftFile(id,result==1);}));
}

void MainComponent::exportStudioDraftFile(const juce::String& id,bool withResource)
{
    auto preset = presetStore.findById(id);
    if (! preset || ! studioUnlocked || studioExportChooser || studioExportWriting) return;
    studioExportChooser = std::make_unique<juce::FileChooser>(utf8("导出方案包（插件安装文件另行分发）"),
        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
            .getChildFile(juce::File::createLegalFileName(preset->instrumentChineseName + "-" + preset->name) + (withResource ? ".zip" : ".fytonepack")),
        withResource ? "*.zip" : "*.fytonepack", true, false, this);
    auto safe = juce::Component::SafePointer<MainComponent>(this);
    studioExportChooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
        | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, preset = *preset,withResource](const juce::FileChooser& chooser)
        {
            if (! safe) return;
            const auto file = chooser.getResult();
            if (file != juce::File())
            {
                safe->studioExportWriting=true;
                juce::Thread::launch([safe,preset,file,withResource] {
                    const bool ok=withResource ? fengyin::TonePackage::writeWithSf2(preset,file) : fengyin::TonePackage::write(preset,file);
                    juce::MessageManager::callAsync([safe,ok,withResource] {
                        if(safe)safe->studioExportWriting=false;
                        if(safe && safe->webInterface)safe->webInterface->emitEventIfBrowserIsVisible("studioExportResult",
                            ok ? (withResource ? utf8("方案和音源已导出；解压后导入其中的方案包") : utf8("方案包已导出，目标电脑需有对应音源")) : utf8("导出失败，原文件未覆盖"));
                    });
                });
            }
            juce::MessageManager::callAsync([safe] { if (safe) safe->studioExportChooser.reset(); });
        });
}

void MainComponent::makePresetDefault()
{
    const auto index = presetSelector.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow(index, cachedPresets.size())) return;
    if (presetStore.setDefaultId(cachedPresets.getReference(index).id))
    {
        refreshPresetChoices();
        pluginStatus.setText(utf8("已设为启动后的默认音色"), juce::dontSendNotification);
    }
}

void MainComponent::deleteSelectedPreset()
{
    const auto index = presetSelector.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow(index, cachedPresets.size())) return;
    const auto preset = cachedPresets.getReference(index);
    auto safe = juce::Component::SafePointer<MainComponent>(this);
    juce::AlertWindow::showOkCancelBox(juce::MessageBoxIconType::WarningIcon, utf8("删除音色方案"),
        utf8("确定删除“") + preset.name + utf8("”吗？此操作无法撤销。"), utf8("确认删除"), utf8("取消"), this,
        juce::ModalCallbackFunction::create([safe, id = preset.id](int result)
        {
            if (result == 1 && safe != nullptr && safe->presetStore.remove(id))
            {
                if (safe->editingPresetId == id) safe->editingPresetId.clear();
                if (safe->currentPresetId == id)
                {
                    safe->currentPresetId.clear();
                    safe->currentPresetIsCustom = false;
                    // Removing a saved card must not retune the live instrument.
                }
                safe->refreshPresetChoices();
                safe->pluginStatus.setText(utf8("音色方案已删除"), juce::dontSendNotification);
            }
            else if (result == 1 && safe != nullptr)
                safe->pluginStatus.setText(utf8("删除失败，请检查方案目录是否可写"), juce::dontSendNotification);
        }));
}

void MainComponent::tryAutoLoadDefaultPreset()
{
    if (stage.active() || attemptedDefaultPreset || ! isActivated || pluginCatalog.getPlugins().isEmpty()) return;
    const auto defaultId = presetStore.getDefaultId();
    if (defaultId.isEmpty()) return;
    attemptedDefaultPreset = true;
    for (int i = 0; i < cachedPresets.size(); ++i)
        if (cachedPresets.getReference(i).id == defaultId)
        {
            presetSelector.setSelectedId(i + 1, juce::dontSendNotification);
            loadSelectedPreset();
            return;
        }
}

void MainComponent::showRecordingManager()
{
    managedRecordings = fengyin::RecordingService::getRecordings();
    if (managedRecordings.isEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, utf8("还没有录音"),
                                               utf8("点击“开始录音”，完成后录音会自动出现在这里。"));
        return;
    }
    juce::StringArray choices;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    for (const auto& file : managedRecordings)
    {
        double seconds = 0.0;
        if (auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(file)))
            seconds = static_cast<double>(reader->lengthInSamples) / reader->sampleRate;
        const auto sizeMb = static_cast<double>(file.getSize()) / (1024.0 * 1024.0);
        choices.add(file.getFileNameWithoutExtension() + juce::String::formatted("  ·  %02d:%02d  ·  %.1f MB",
                    static_cast<int>(seconds) / 60, static_cast<int>(seconds) % 60, sizeMb));
    }
    recordingManagerDialog = std::make_unique<juce::AlertWindow>(utf8("我的录音"), utf8("录音按时间从新到旧排列。删除会移入系统回收站。"),
                                                                  juce::MessageBoxIconType::QuestionIcon);
    recordingManagerDialog->addComboBox("recording", choices, utf8("选择录音"));
    recordingManagerDialog->getComboBoxComponent("recording")->setSelectedId(1, juce::dontSendNotification);
    recordingManagerDialog->addButton(utf8("打开文件夹"), 1);
    recordingManagerDialog->addButton(utf8("删除到回收站"), 2);
    recordingManagerDialog->addButton(utf8("关闭"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    recordingManagerDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        const auto index = recordingManagerDialog != nullptr
            ? recordingManagerDialog->getComboBoxComponent("recording")->getSelectedId() - 1 : -1;
        if (result == 1)
            fengyin::RecordingService::getRecordingsFolder().revealToUser();
        else if (result == 2 && juce::isPositiveAndBelow(index, managedRecordings.size()))
        {
            const auto file = managedRecordings.getReference(index);
            if (file.moveToTrash())
                recordingStatus.setText(utf8("已移到回收站：") + file.getFileName(), juce::dontSendNotification);
            else
                recordingStatus.setText(utf8("无法删除录音，请关闭正在使用此文件的程序"), juce::dontSendNotification);
        }
        recordingManagerDialog.reset();
    }), false);
}

juce::File MainComponent::getOnboardingMarkerFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("FengYin").getChildFile("setup-complete.txt");
}

void MainComponent::showSetupGuide(bool automatic)
{
    if (setupGuideDialog != nullptr) return;
    const auto licenseReady = license.getStatus().canUseFeatures();
    const auto midiReady = midi.getSnapshot().deviceConnected;
    const auto audioReady = audio.getStatus().ready;
    const auto pluginsReady = ! pluginCatalog.getPlugins().isEmpty();
    int nextStep = ! licenseReady ? 1 : ! midiReady ? 2 : ! audioReady ? 3 : ! pluginsReady ? 4 : 5;
    const auto mark = [](bool ready) { return ready ? juce::String::fromUTF8("✓ 已完成") : juce::String::fromUTF8("○ 待完成"); };
    auto message = utf8("1. 软件激活：") + mark(licenseReady) + "\n"
                 + utf8("2. 电吹管连接：") + mark(midiReady) + "\n"
                 + utf8("3. 声音设备：") + mark(audioReady) + "\n"
                 + utf8("4. SWAM 音源：") + mark(pluginsReady) + "\n\n";
    const juce::String instructions[] {
        {}, utf8("您可以先开始1小时完整试用，满意后再永久激活。"),
        utf8("请连接并打开电吹管，然后运行连接向导。"),
        utf8("请检查耳机或音响。风吟会自动选择 Windows 共享低延迟方案。"),
        utf8("最后扫描电脑中的 SWAM/VST3 音源。首次扫描可能需要一些时间。"),
        utf8("基础设置已经完成，可以开始演奏。")
    };
    message += instructions[nextStep];
    setupGuideDialog = std::make_unique<juce::AlertWindow>(automatic ? utf8("欢迎使用风吟") : utf8("风吟使用向导"), message,
                                                            nextStep == 5 ? juce::MessageBoxIconType::InfoIcon
                                                                          : juce::MessageBoxIconType::QuestionIcon);
    const juce::String buttonLabels[] { {}, utf8("试用或激活"), utf8("连接电吹管"), utf8("声音设置"), utf8("扫描音源"), utf8("完成") };
    setupGuideDialog->addButton(buttonLabels[nextStep], 1, juce::KeyPress(juce::KeyPress::returnKey));
    setupGuideDialog->addButton(automatic ? utf8("稍后再说") : utf8("关闭"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    setupGuideDialog->enterModalState(true, juce::ModalCallbackFunction::create([this, nextStep](int result)
    {
        setupGuideDialog.reset();
        if (result != 1) return;
        if (nextStep == 1) showActivationDialog();
        else if (nextStep == 2) showMidiSetup();
        else if (nextStep == 3) showDeviceSettings();
        else if (nextStep == 4) startPluginScan();
        else
        {
            const auto marker = getOnboardingMarkerFile();
            marker.getParentDirectory().createDirectory();
            marker.replaceWithText("complete");
        }
    }), false);
}

void MainComponent::captureToneBeforePresetEdit()
{
    if (editingReturnValid) return;
    editingReturnValid = true;
    masterOutput.setPlaybackReverbOverride(-1.0f);
    editingReturnHadPlugin = pluginHost.hasPlugin();
    if (! editingReturnHadPlugin) return;
    editingReturnPluginIdentifier = pluginHost.getPluginIdentifier();
    editingReturnPresetId = currentPresetId;
    editingReturnPresetName = currentPresetDisplayName;
    editingReturnStyleId = currentToneStyleId;
    editingReturnPluginBrand = currentPluginBrand;
    editingReturnInstrumentKey = currentInstrumentKey;
    editingReturnInstrumentName = currentInstrumentChineseName;
    editingReturnWasCustom = currentPresetIsCustom;
    editingReturnModelIndex = pluginHost.getCurrentInstrumentModelIndex();
    editingReturnToneParameters = pluginHost.captureToneParameters();
    editingReturnInstrumentState = currentPluginBrand == "kong" ? juce::MemoryBlock() : pluginHost.captureInstrumentState();
    editingReturnEffects = pluginHost.captureEffectChain();
    editingReturnSamplerState = currentPluginBrand == "kong" ? pluginHost.captureKongState() : juce::MemoryBlock();
    editingReturnKongTechniques=pluginHost.getKongTechniqueProfile();
    editingReturnSwamBreathGrowl=pluginHost.usesSwamBreathGrowl();
    editingReturnDjSource=pluginHost.getDjSource();
    editingReturnPerformanceReverb=pluginHost.usesPerformanceReverb();
    editingReturnContainerProjectState.reset();
    if (currentPluginBrand == "kong")
        for (const auto& preset : cachedPresets)
            if (preset.id == currentPresetId)
            {
                editingReturnContainerProjectState = preset.containerProjectState;
                break;
            }
    if (currentPluginBrand == "kong" && editingReturnContainerProjectState.getSize() == 0)
        editingReturnContainerProjectState = fengyin::KongProjectFile::fromPluginState(editingReturnSamplerState);
    if (currentPluginBrand == "kong")
        for (const auto& preset : cachedPresets)
            if ((currentPresetId.isNotEmpty() && preset.id == currentPresetId)
                || (currentPresetId.isEmpty() && preset.instrumentKey == currentInstrumentKey))
            {
                break;
            }
    editingReturnToneSettings = masterOutput.getToneStyle();
    if(editingReturnPerformanceReverb)editingReturnToneSettings.reverbMix=pluginHost.getPerformanceReverbMix();
}

void MainComponent::restoreToneBeforePresetEdit()
{
    if (! editingReturnValid) return;
    effectLoading = false;
    editingReturnValid = false;
    applyGlobalReverb();
    if (! editingReturnHadPlugin)
    {
        pluginHost.unload();
        currentPresetId.clear();
        currentPresetDisplayName.clear();
        currentPresetIsCustom = false;
        currentInstrumentKey.clear();
        currentInstrumentChineseName.clear();
        currentPluginBrand.clear();
        useTestSynth();
        return;
    }

    juce::PluginDescription chosen;
    bool found = false;
    for (const auto& candidate : pluginCatalog.getPlugins())
        if (candidate.createIdentifierString() == editingReturnPluginIdentifier)
        {
            chosen = candidate;
            found = true;
            break;
        }
    if (! found) return;

    const auto status = audio.getStatus();
    const auto presetId = editingReturnPresetId;
    const auto presetName = editingReturnPresetName;
    const auto styleId = editingReturnStyleId;
    const auto brand = editingReturnPluginBrand;
    const auto instrumentKey = editingReturnInstrumentKey;
    const auto instrumentName = editingReturnInstrumentName;
    const auto wasCustom = editingReturnWasCustom;
    const auto modelIndex = editingReturnModelIndex;
    const auto parameters = editingReturnToneParameters;
    const auto samplerState = editingReturnSamplerState;
    const auto kongTechniques=editingReturnKongTechniques;
    const auto swamBreathGrowl=editingReturnSwamBreathGrowl;
    const auto djProfile=editingReturnDjSource;
    const auto externalReverb=editingReturnPerformanceReverb;
    const auto toneSettings = editingReturnToneSettings;
    const auto effectStates = editingReturnEffects;
    const auto initialState = brand == "kong"
        ? samplerState
        : editingReturnInstrumentState;
    const bool hasFullState = initialState.getSize() > 0;
    if (brand == "kong" && initialState.getSize() == 0)
    {
        pluginStatus.setText(utf8("无法恢复：缺少原厂音源状态"), juce::dontSendNotification);
        return;
    }
    pluginLoading = true;
    pluginHost.loadAsync(chosen,
                         status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
                         status.bufferSize > 0 ? status.bufferSize : 128,
                         initialState,
                         [this, presetId, presetName, styleId, brand, instrumentKey, instrumentName,
                          wasCustom, modelIndex, parameters, toneSettings, effectStates, kongTechniques, swamBreathGrowl, djProfile, externalReverb, hasFullState]
                         (bool success, const juce::String& message)
                         {
                             if (! success) { pluginLoading = false; return; }
                             currentPluginBrand = brand;
                             currentInstrumentKey = instrumentKey;
                             currentInstrumentChineseName = instrumentName;
                             auto finish = [safe = juce::Component::SafePointer<MainComponent>(this),
                                            presetId, presetName, styleId, brand, wasCustom,
                                            modelIndex, parameters, toneSettings, kongTechniques, hasFullState]
                             {
                                 if (safe == nullptr) return;
                                 if (!hasFullState && modelIndex >= 0) safe->pluginHost.selectInstrumentModel(modelIndex);
                                 if (!hasFullState && brand != "kong")
                                     safe->pluginHost.restoreToneParameters(parameters);
                                 safe->masterOutput.setToneStyle(toneSettings);
                                 safe->currentToneStyleId = styleId;
                                 safe->currentPresetId = presetId;
                                 safe->currentPresetDisplayName = presetName;
                                 safe->currentPresetIsCustom = wasCustom;
                                 safe->currentBaseToneSettings = toneSettings;
                                 safe->currentSwamToneParameterCount = parameters.size();
                                 safe->applyInstrumentBendRange(hasFullState);
                                 if(brand=="kong") {
                                     if(safe->pluginHost.getKongTechniqueProfile()!=kongTechniques)
                                         safe->pluginHost.configureKongTechniqueProfile(safe->currentInstrumentKey,kongTechniques);
                                     safe->midi.setTechniqueContext(safe->currentInstrumentKey);
                                 }
                                 safe->pluginLoading = false;
                                 safe->pluginStatus.setText(utf8("已取消修改，恢复原音色"), juce::dontSendNotification);
                             };
                             if(djProfile.enabled && !pluginHost.configureDjSource(djProfile)) { pluginLoading=false; midi.setPerformanceSink(nullptr); pluginStatus.setText(utf8("DJ原始控制路由无法恢复"),juce::dontSendNotification);return; }
                             activatePluginOutput(message, false, !djProfile.enabled, kongTechniques, swamBreathGrowl);
                             const auto audioStatus = audio.getStatus();
                             pluginHost.configurePerformanceReverb(externalReverb);
                             if(externalReverb)midi.setPerformanceSink(nullptr);
                             pluginHost.restoreEffectChain(effectStates, audioStatus.sampleRate > 0 ? audioStatus.sampleRate : 48000,
                                 audioStatus.bufferSize > 0 ? audioStatus.bufferSize : 128,
                                 [safe = juce::Component::SafePointer<MainComponent>(this), finish, externalReverb, toneSettings](bool restored, const juce::String& error)
                                 {
                                     if (! safe) return;
                                     finish();
                                     if(restored && externalReverb)restored=safe->pluginHost.setPerformanceReverbMix(safe->globalReverb);
                                     if (! restored) safe->pluginStatus.setText(utf8("原效果链未完整恢复：") + error, juce::dontSendNotification);
                                     if(safe->pluginHost.usesDjSource() || externalReverb)safe->midi.setPerformanceSink(restored && !safe->recordingPerformancePaused ? &safe->pluginHost : nullptr);
                                 });
                         },false,djProfile.enabled);
}

void MainComponent::loadSelectedPreset(std::function<void(bool, const juce::String&)> completion)
{
    if (pluginLoading || sf2ResourceResolving)
    {
        if (completion) completion(false, utf8("音源正在加载，请稍候，不要重复点击"));
        return;
    }
    const auto index = presetSelector.getSelectedId() - 1;
    if (! juce::isPositiveAndBelow(index, cachedPresets.size()))
    {
        if (completion) completion(false, utf8("请选择一个音色方案"));
        return;
    }
    auto preset = cachedPresets.getReference(index);
    loadPreset(std::move(preset), std::move(completion));
}

void MainComponent::loadPreset(fengyin::SoundPreset preset,
                              std::function<void(bool, const juce::String&)> completion)
{
    leaveStage();
    interruptIdleVideoPreparation();
    if (pluginLoading || sf2ResourceResolving)
    {
        if (completion) completion(false, utf8("音源正在加载，请稍候，不要重复点击"));
        return;
    }

    if (preset.studioDraft && ! studioUnlocked)
    {
        if (completion) completion(false, utf8("此音色为调音师草稿"));
        return;
    }
    // Resolve portable identities against this machine's scan, before replacing
    // the audible instrument. A missing dependency must not silently disappear.
    const auto effectResolution = fengyin::resolvePresetEffects(preset.effects, cachedEffectPlugins,
        preset.djSource.enabled || preset.performanceReverb);
    if (!effectResolution.success) {
        const auto& required = effectResolution.required;
        const auto& availableVersion = effectResolution.availableVersion;
        if (!pluginCatalog.getProgress().scanning) startPluginScan();
        const auto message = availableVersion.isNotEmpty()
            ? utf8("效果器版本不匹配：") + required.name + utf8("，需要 ") + required.version + utf8("，已扫描到 ") + availableVersion
            : utf8("插件扫描列表中未找到所需效果器：") + required.name + " " + required.version
                + utf8("。已启动重新扫描，扫描完成后请重选音色；若仍失败请导出日志。");
        pluginStatus.setText(message, juce::dontSendNotification);
        if (completion) completion(false, message);
        return;
    }

    // A newly-created container instrument is already the live, audible
    // QinEngine instance. Recreating it here discards that known-good instance
    // and introduces an unnecessary state round-trip.
    if (preset.containerInstrument && pluginHost.hasPlugin()
        && currentPresetId == preset.id && currentInstrumentKey == preset.instrumentKey)
    {
        pluginStatus.setText(utf8("当前空音乐器已就绪：") + preset.instrumentChineseName,
                             juce::dontSendNotification);
        if (completion) completion(true, utf8("空音乐器已就绪"));
        return;
    }

    juce::PluginDescription chosen;
    bool found = false;
    for (const auto& candidate : pluginCatalog.getPlugins())
    {
        juce::PluginDescription savedDescription;
        auto savedXml = juce::parseXML(preset.instrumentDescriptionXml);
        const bool portableMatch = savedXml && savedDescription.loadFromXml(*savedXml)
            && candidate.uniqueId == savedDescription.uniqueId
            && candidate.pluginFormatName == savedDescription.pluginFormatName
            && candidate.manufacturerName.trim().equalsIgnoreCase(savedDescription.manufacturerName.trim());
        if (candidate.createIdentifierString() == preset.pluginIdentifier || portableMatch)
        {
            chosen = candidate;
            found = true;
            break;
        }
    }
    if (! found)
    {
        if (!pluginCatalog.getProgress().scanning) startPluginScan();
        const auto message = utf8("找不到此方案需要的音源，已启动扫描，完成后请重选音色");
        pluginStatus.setText(message, juce::dontSendNotification);
        if (completion) completion(false, message);
        return;
    }
    if (! fengyin::SupportedInstrumentClassifier::isSupported(chosen.name, chosen.manufacturerName, chosen.fileOrIdentifier))
    {
        const auto message = utf8("当前版本尚未支持所选音源，请关注后续版本升级。");
        pluginStatus.setText(message, juce::dontSendNotification);
        if (completion) completion(false, message);
        return;
    }

    juce::PluginDescription savedInstrument;
    const auto savedInstrumentXml = juce::parseXML(preset.instrumentDescriptionXml);
    const bool differentVersion = savedInstrumentXml && savedInstrument.loadFromXml(*savedInstrumentXml)
        && savedInstrument.version != chosen.version;
    const bool verifiedForwardMigration=differentVersion&&preset.pluginBrand=="swam"&&savedInstrument.version=="3.8.2"&&chosen.version=="3.9.4";
    juce::String compatibilityWarning;
    if (differentVersion && preset.pluginBrand == "swam")
    {
        if (preset.instrumentState.getSize() > 0 && !verifiedForwardMigration)
        {
            const auto message = utf8("方案与本机 SWAM 版本不同，不能安全恢复完整插件状态：")
                + savedInstrument.version + " → " + chosen.version;
            pluginStatus.setText(message, juce::dontSendNotification);
            if (completion) completion(false, message);
            return;
        }
        if (preset.instrumentModelName.isEmpty() && preset.instrumentModelIndex >= 0)
        {
            preset.instrumentModelIndex = -1;
            compatibilityWarning = utf8("原方案未记录型号名称，跨版本未套用旧型号序号，请在原厂界面确认型号。");
        }
    }
    const std::function<void(bool, const juce::String&)> reportCompletion = [completion, compatibilityWarning](bool success, const juce::String& message)
    {
        if (completion) completion(success, compatibilityWarning.isEmpty() ? message
            : message + " " + compatibilityWarning);
    };
    const auto status = audio.getStatus();
    // KAM and VST state have different schemas. Use the untouched plugin state.
    const auto initialContainerState = preset.containerInstrument || preset.pluginBrand == "kong"
        ? preset.samplerState
        : preset.instrumentState;
    if ((preset.containerInstrument || preset.pluginBrand == "kong") && initialContainerState.getSize() == 0)
    {
        const auto error = utf8("此方案缺少原厂音源状态，请重新创建；未载入不完整的状态。");
        pluginStatus.setText(error, juce::dontSendNotification);
        if (completion) completion(false, error);
        return;
    }
    if (preset.pluginBrand == "sf2")
    {
        const auto state = fengyin::sf2::State::decode(initialContainerState.getData(), int(initialContainerState.getSize()));
        if (!state || !state->hasResource()) { if (completion) completion(false, utf8("SF2 方案缺少完整音源状态")); return; }
        if(!fengyin::sf2::resourceFile(state->hash).existsAsFile()) {
            auto safe=juce::Component::SafePointer<MainComponent>(this);
            resolveSf2Resource(preset,{},[safe,preset,completion](bool ready,const juce::String& error) {
                if(!safe)return;
                if(!ready){if(completion)completion(false,error);return;}
                safe->loadPreset(preset,completion);
            });return;
        }
        pluginLoading = true;
        pluginStatus.setText(utf8("正在准备 SF2 方案，停吹后切换…"), juce::dontSendNotification);
        auto safe = juce::Component::SafePointer<MainComponent>(this);
        pluginHost.loadAsync(chosen, status.sampleRate > 0 ? status.sampleRate : 48000,
            status.bufferSize > 0 ? status.bufferSize : 128, initialContainerState,
            [safe,preset,completion=reportCompletion](bool success,const juce::String& message) {
                if (!safe) return;
                safe->pluginLoading=false;
                if (!success) {
                    safe->pluginStatus.setText(utf8("SF2 加载失败，原音色保留：")+message,juce::dontSendNotification);
                    if(completion)completion(false,message);return;
                }
                safe->currentPluginBrand="sf2";safe->currentInstrumentKey=preset.instrumentKey;
                safe->currentInstrumentChineseName=preset.instrumentChineseName;
                safe->activatePluginOutput(message,false,false);
                safe->completeLoadedPreset(preset,completion);
            },false,false,fengyin::PluginHostEngine::Sf2LoadOptions{preset.effects,preset.performanceReverb,editingReturnValid ? preset.reverbMix : globalReverb});
        return;
    }
    currentPluginBrand = preset.pluginBrand;
    currentInstrumentKey = preset.instrumentKey;
    currentInstrumentChineseName = preset.instrumentChineseName;
    pluginStatus.setText(utf8("正在恢复音色方案……"), juce::dontSendNotification);
    effectLoading = false;
    pluginLoading = true;
    midi.setPerformanceSink(nullptr);
    pluginHost.loadAsync(chosen,
                         status.sampleRate > 0.0 ? status.sampleRate : 48000.0,
                         status.bufferSize > 0 ? status.bufferSize : 128,
                         initialContainerState,
                         [this, preset, completion = reportCompletion](bool success, const juce::String& message)
                         {
                             if (! success)
                             {
                                 pluginLoading = false;
                                 useTestSynth();
                                 pluginStatus.setText(utf8("方案载入失败：") + message, juce::dontSendNotification);
                                 if (completion) completion(false, utf8("方案载入失败：") + message);
                                 return;
                             }
                             if(preset.djSource.enabled && !pluginHost.configureDjSource(preset.djSource)) {
                                 pluginLoading=false;useTestSynth();
                                 if(completion)completion(false,utf8("DJ原始控制路由无法恢复，请检查SWAM版本"));return;
                             }
                             masterOutput.setSourceEffectsBypassed(preset.djSource.enabled);
                             activatePluginOutput(message, preset.instrumentState.getSize() == 0 && preset.samplerState.getSize() == 0, false,preset.kongTechniques);
                             pluginLoading = false;
                             completeLoadedPreset(preset, completion);
                         },verifiedForwardMigration,preset.djSource.enabled);
}

void MainComponent::completeLoadedPreset(const fengyin::SoundPreset& preset,
                                         std::function<void(bool, const juce::String&)> completion)
{
    juce::Logger::writeToLog("Preset parameter restoration begin");
    auto style = fengyin::ToneStyleCatalog::find(currentInstrumentKey, preset.baseToneStyleId);
    style.settings.tone = preset.eqTone;
    style.settings.warmth = preset.warmth;
    style.settings.reverbMix = preset.reverbMix;
    if (preset.customTone || preset.published)
    {
        style.settings.compressionThreshold = preset.compressionThreshold;
        style.settings.compressionRatio = preset.compressionRatio;
        style.settings.saturation = preset.saturation;
        style.settings.harshControl = preset.harshControl;
        style.settings.reverbRoomSize = preset.reverbRoomSize;
        style.settings.reverbDamping = preset.reverbDamping;
        style.settings.reverbWidth = preset.reverbWidth;
        style.settings.outputGain = preset.outputGain;
        style.settings.bass = preset.bass;
        style.settings.air = preset.air;
    }
    juce::String restoreWarning;
    const bool hasFullState = preset.instrumentState.getSize() > 0 || preset.samplerState.getSize() > 0;
    if (! hasFullState && preset.instrumentModelName.isNotEmpty())
    {
        const auto index = pluginHost.getInstrumentModelNames().indexOf(preset.instrumentModelName);
        if (index < 0 || ! pluginHost.selectInstrumentModel(index))
            restoreWarning = utf8("乐器型号未匹配，请在原厂界面确认。");
    }
    else if (! hasFullState && preset.instrumentModelIndex >= 0)
        pluginHost.selectInstrumentModel(preset.instrumentModelIndex);
    if (! hasFullState)
    {
        const auto restored = pluginHost.restoreToneParameters(preset.toneParameters);
        if (restored != preset.toneParameters.size())
            restoreWarning += utf8(" 参数恢复 ") + juce::String(restored) + "/"
                + juce::String(preset.toneParameters.size()) + utf8("，未匹配的参数未写入。");
    }
    currentToneStyleId = "custom:" + preset.id;
    currentBaseToneSettings = style.settings;
    masterOutput.setToneStyle(style.settings);
    currentSwamToneParameterCount = preset.toneParameters.size();
    currentPresetDisplayName = preset.name;
    currentPresetId = preset.id;
    currentPresetIsCustom = preset.customTone;
    applyInstrumentBendRange(hasFullState);
    // Final controls must follow all preset/model/parameter restoration, for
    // built-in and user-created packages alike. Full states are not flattened.
    if(currentPluginBrand=="kong" && pluginHost.getKongTechniqueProfile()!=preset.kongTechniques) {
        pluginHost.configureKongTechniqueProfile(currentInstrumentKey,preset.kongTechniques);
        midi.setTechniqueContext(currentInstrumentKey);
    }
    if(currentPluginBrand=="swam" && !preset.djSource.enabled) pluginHost.applyStandardSwamExpressionCurve(false, preset.swamBreathGrowl);
    pluginStatus.setText(utf8("已恢复音色：") + preset.name, juce::dontSendNotification);
    if(currentPluginBrand=="sf2") {
        if (!editingReturnValid && pluginHost.usesPerformanceReverb()
            && !pluginHost.setPerformanceReverbMix(globalReverb))
        {
            pluginLoading = false;
            if (completion) completion(false, utf8("SF2 混响未能应用"));
            return;
        }
        // The SF2 transaction already prepared and committed the exact chain.
        // Do not reload effects after replacing the previously audible graph.
        pluginLoading=false;
        if(completion)completion(true,utf8("SF2 完整方案已恢复"));
        return;
    }
    juce::Logger::writeToLog("Preset parameters restored; restoring effect chain");
    pluginLoading = true;
    if(preset.performanceReverb)midi.setPerformanceSink(nullptr);
    const auto audioStatus = audio.getStatus();
    pluginHost.configurePerformanceReverb(preset.performanceReverb);
    pluginHost.restoreEffectChain(preset.effects, audioStatus.sampleRate > 0 ? audioStatus.sampleRate : 48000,
        audioStatus.bufferSize > 0 ? audioStatus.bufferSize : 128,
        [safe = juce::Component::SafePointer<MainComponent>(this), completion, restoreWarning, reverbEnabled=preset.performanceReverb, reverbMix=preset.reverbMix](bool success, const juce::String& message)
        {
            if (! safe) return;
            safe->pluginLoading = false;
            safe->effectStatus.setText(message, juce::dontSendNotification);
            // VST3 parameter changes may be pending until the next audio block.
            // The separately saved controller value also makes immediate-save/reload reliable.
            if(success && reverbEnabled)success=safe->pluginHost.setPerformanceReverbMix(safe->editingReturnValid ? reverbMix : safe->globalReverb);
            if (! success) {
                if(safe->pluginHost.usesDjSource() || safe->pluginHost.usesPerformanceReverb())safe->midi.setPerformanceSink(nullptr);
                safe->pluginStatus.setText(utf8("音色未完整恢复：") + message, juce::dontSendNotification);
            }
            if(success && (safe->pluginHost.usesDjSource() || safe->pluginHost.usesPerformanceReverb()))safe->midi.setPerformanceSink(safe->recordingPerformancePaused?nullptr:&safe->pluginHost);
            if (completion) completion(success, message + " " + restoreWarning);
        });
}

void MainComponent::activatePluginOutput(const juce::String& pluginName, bool applyDefaults, bool configureRoutes,
                                         const fengyin::KongTechniqueProfile& kongProfile, bool swamBreathGrowl)
{
    masterOutput.setSourceEffectsBypassed(pluginHost.usesDjSource());
    juce::Logger::writeToLog("Plugin output activation begin; defaults=" + juce::String(applyDefaults ? 1 : 0));
    audio.getDeviceManager().removeAudioCallback(&testSynth);
    const auto brand = fengyin::SupportedInstrumentClassifier::classify(pluginName, {});
    const auto family = brand == fengyin::SupportedInstrumentClassifier::Brand::swam
        ? fengyin::SwamPluginClassifier::classify(pluginName.toStdString(), {}) : fengyin::SwamFamily::notSwam;
    if (brand == fengyin::SupportedInstrumentClassifier::Brand::kong) currentPluginBrand = "kong";
    else if (brand == fengyin::SupportedInstrumentClassifier::Brand::swam) currentPluginBrand = "swam";
    else if (brand == fengyin::SupportedInstrumentClassifier::Brand::kontakt) currentPluginBrand = "kontakt";
    else if (brand == fengyin::SupportedInstrumentClassifier::Brand::sf2) currentPluginBrand = "sf2";
    else if (currentPluginBrand.isEmpty()) currentPluginBrand = "swam";
    const auto hasContainerInstrumentIdentity = currentInstrumentKey.startsWith("container:");
    if (currentPluginBrand == "kontakt") {
        if (!currentInstrumentKey.startsWith("kontakt") && !currentInstrumentKey.startsWith("container:kontakt:")) currentInstrumentKey="kontakt-engine";
        currentInstrumentChineseName=currentInstrumentKey=="kontakt-kensa"?utf8("肯萨"):utf8("Kontakt音源");
    }
    if (currentPluginBrand != "sf2" && currentPluginBrand != "kontakt" && (currentPluginBrand == "swam" || currentInstrumentKey.isEmpty()
        || (! currentInstrumentKey.startsWith("kong-") && ! hasContainerInstrumentIdentity
            && currentInstrumentKey != "container-draft")))
    {
        currentInstrumentKey = currentPluginBrand == "swam"
            ? utf8(fengyin::SwamPluginClassifier::instrumentKey(pluginName.toStdString())) : "kong-engine";
        currentInstrumentChineseName = currentPluginBrand == "swam"
            ? utf8(fengyin::SwamPluginClassifier::instrumentChineseName(pluginName.toStdString())) : utf8("空音 Qin Engine");
    }
    pluginHost.setKongExpressionMode(currentPluginBrand == "kong");
    pluginHost.configureKontaktControls(currentPluginBrand=="kontakt" && currentInstrumentKey=="kontakt-kensa");
    pluginHost.setMusicTempoMode(midi.getMusicTempoMode());masterOutput.setReverbPreDelay(fengyin::MusicTempoPolicy::forMode(midi.getMusicTempoMode()).predelayMs);
    pluginHost.configureKongTechniqueProfile(currentPluginBrand == "kong" ? currentInstrumentKey : juce::String(),kongProfile);
    if (currentPluginBrand == "swam" && configureRoutes)
        pluginHost.applyStandardSwamExpressionCurve(applyDefaults, swamBreathGrowl);
    // Complete all plugin-state changes before the real-time callback begins.
    pluginHost.attachTo(audio.getDeviceManager());
    juce::Logger::writeToLog("Plugin output attached");
    midi.setTechniqueContext(currentInstrumentKey);
    // DJ output is enabled by the complete effect-chain callback, never halfway through restoration.
    midi.setPerformanceSink(recordingPerformancePaused || pluginHost.usesDjSource()?nullptr:&pluginHost);
    configureTechniqueDefaults();
    if (currentPluginBrand == "kong")
    {
        if (const auto* definition = fengyin::KongInstrumentCatalog::find(currentInstrumentKey))
            masterOutput.setInstrumentProfile(definition->profile);
        else
            masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::generic);
    }
    else switch (family)
    {
        case fengyin::SwamFamily::saxophone: masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::saxophone); break;
        case fengyin::SwamFamily::brass:     masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::brass); break;
        case fengyin::SwamFamily::woodwind:  masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::woodwind); break;
        case fengyin::SwamFamily::strings:   masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::strings); break;
        case fengyin::SwamFamily::notSwam:
        case fengyin::SwamFamily::other:     masterOutput.setInstrumentProfile(fengyin::InstrumentMixProfile::generic); break;
    }
    auto defaultStyle = fengyin::ToneStyleCatalog::find(currentInstrumentKey, "natural");
    if (currentPluginBrand == "sf2") {
        defaultStyle.settings = {};
        defaultStyle.settings.warmth=0;defaultStyle.settings.reverbMix=0;
        defaultStyle.settings.compressionThreshold=1;defaultStyle.settings.compressionRatio=1;
        defaultStyle.settings.saturation=0;defaultStyle.settings.harshControl=0;
    }
    currentToneStyleId = defaultStyle.id;
    currentBaseToneSettings = defaultStyle.settings;
    masterOutput.setToneStyle(defaultStyle.settings);
    currentSwamToneParameterCount = currentPluginBrand == "swam" && applyDefaults
        ? pluginHost.applySwamToneProfile(defaultStyle.swam) : 0;
    applyInstrumentBendRange(!applyDefaults);
    pluginStatus.setText(utf8("当前音源：") + pluginName, juce::dontSendNotification);
    juce::Logger::writeToLog("Plugin output activation complete");
    if (! pluginHost.hasEffect())
        effectStatus.setText(utf8("效果器：未使用"), juce::dontSendNotification);
}


void MainComponent::applyCurrentSwamToneStyle()
{
    if (currentPluginBrand != "swam" || ! pluginHost.hasPlugin())
    {
        currentSwamToneParameterCount = 0;
        return;
    }
    const auto style = fengyin::ToneStyleCatalog::find(currentInstrumentKey, currentToneStyleId);
    currentSwamToneParameterCount = pluginHost.applySwamToneProfile(style.swam, false);
    applyInstrumentBendRange();
}

namespace
{
juce::File bendPreferencesFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("FengYin").getChildFile("bend-ranges.json");
}
juce::var readBendPreferences()
{
    auto values = juce::JSON::parse(bendPreferencesFile().loadFileAsString());
    return values.isObject() ? values : juce::var(new juce::DynamicObject());
}
}

juce::String MainComponent::bendPreferenceKey() const
{
    return pluginHost.getPluginIdentifier() + "|" + currentInstrumentKey;
}

void MainComponent::applyInstrumentBendRange(bool preservePluginState)
{
    // Called after preset/state restoration and style/model changes, including
    // old user presets. Never apply this SWAM-only policy to Kong or effects.
    if (currentPluginBrand == "swam") pluginHost.applyExpressionAttackControl();
    bendRangeApplied = false;
    bendRangeRemembered = false;
    bendRange = currentPluginBrand == "kong" ? 3 : currentPluginBrand == "sf2" ? 2 : 1;
    if (! pluginHost.hasPlugin() || currentInstrumentKey.isEmpty()) return;
    if(currentPluginBrand=="sf2") {
        // SF2 range belongs to the saved preset, not a shared player preference.
        const auto bytes=pluginHost.captureInstrumentState();
        if(const auto state=fengyin::sf2::State::decode(bytes.getData(),int(bytes.getSize()))) {
            bendRange=state->bend;bendRangeApplied=bendRange>=1 && bendRange<=4;
        }
        return;
    }
    if (preservePluginState)
    {
        const auto savedRange = pluginHost.getBendRange();
        if (savedRange > 0) { bendRange = savedRange; bendRangeApplied = true; }
        return; // Loading a scheme must not replace its native range with a global default.
    }
    const auto values = readBendPreferences();
    const auto saved = static_cast<int>(values.getProperty(bendPreferenceKey(), 0));
    if (saved >= 1 && saved <= 4) { bendRange = saved; bendRangeRemembered = true; }
    bendRangeApplied = pluginHost.setBendRange(bendRange);
}

void MainComponent::changeInstrumentBendRange(const juce::var& payload)
{
    auto reply = [this](bool success, const juce::String& message)
    {
        auto result = std::make_unique<juce::DynamicObject>();
        result->setProperty("success", success);
        result->setProperty("message", message);
        result->setProperty("value", bendRange);
        if (webInterface != nullptr)
            webInterface->emitEventIfBrowserIsVisible("bendRangeResult", juce::var(result.release()));
    };
    if(auto bank=stage.current()){
        const int index=stage.selected();
        if(payload["key"].toString()!=bank->id+"|"+juce::String(index)){reply(false,utf8("音色组已切换，请重新设置"));return;}
        auto& layers=bank->groups.at(size_t(index))->layers;
        const auto& brand=layers[0]->preset.pluginBrand;
        const int value=bool(payload["reset"])?(brand=="kong"?3:brand=="sf2"?2:1):int(payload["value"]);
        if(value<1 || value>4 || !layers[0]->host.setBendRange(value)){reply(false,utf8("主音色未提供可调弯音范围"));return;}
        bank->groups.at(size_t(index))->bendSemitones=value;
        for(size_t i=1;i<layers.size();++i)if(layers[i])layers[i]->host.setBendRange(value);
        lastWebStateAtMs=0;
        auto result=std::make_unique<juce::DynamicObject>();
        result->setProperty("success",true);result->setProperty("value",value);
        result->setProperty("message",utf8("已调整当前音色组弯音范围"));
        result->setProperty("stageId",bank->id);result->setProperty("stageGroup",index);
        if(webInterface)webInterface->emitEventIfBrowserIsVisible("bendRangeResult",juce::var(result.release()));
        return;
    }
    if (! pluginHost.hasPlugin() || payload.getProperty("key", {}).toString() != bendPreferenceKey())
    { reply(false, utf8("当前乐器已切换，请重新设置。")); return; }
    const bool reset = static_cast<bool>(payload.getProperty("reset", false));
    const auto desired = reset ? (currentPluginBrand == "kong" ? 3 : currentPluginBrand == "sf2" ? 2 : 1)
                              : static_cast<int>(payload.getProperty("value", 0));
    if (desired < 1 || desired > 4) return;
    if (! pluginHost.setBendRange(desired))
    { reply(false, utf8("当前音源未提供可验证的弯音范围参数，未保存修改；请在原厂界面设置。")); return; }
    if(currentPluginBrand=="sf2") {
        bendRange=desired;bendRangeApplied=true;bendRangeRemembered=false;
        reply(true,utf8("已调整弯音范围，请保存音色方案以保留修改"));return;
    }
    auto values = readBendPreferences();
    if (reset) values.getDynamicObject()->removeProperty(bendPreferenceKey());
    else values.getDynamicObject()->setProperty(bendPreferenceKey(), desired);
    const auto file = bendPreferencesFile();
    juce::TemporaryFile temporary(file);
    const bool saved = file.getParentDirectory().createDirectory()
        && temporary.getFile().replaceWithText(juce::JSON::toString(values))
        && temporary.overwriteTargetFileWithTemporary();
    if (! saved)
    {
        applyInstrumentBendRange();
        reply(false, utf8("无法保存弯音设置，已尝试恢复原设置。"));
        return;
    }
    bendRange = desired;
    bendRangeApplied = true;
    bendRangeRemembered = ! reset;
    reply(true, reset ? utf8("已恢复推荐弯音范围") : utf8("已保存此乐器的弯音范围"));
}

void MainComponent::configureTechniqueDefaults()
{
    if (! pluginHost.hasPlugin() || ! midi.getTechniqueMappings().isEmpty()) return;
    juce::Array<fengyin::TechniqueMapping> defaults;
    for (const auto [role, strength] : {
            std::pair { fengyin::PerformanceTechnique::vibrato, 0.55f },
            std::pair { fengyin::PerformanceTechnique::growl, 0.50f },
            std::pair { fengyin::PerformanceTechnique::portamento, 0.45f },
            std::pair { fengyin::PerformanceTechnique::mute, 0.50f },
            std::pair { fengyin::PerformanceTechnique::alternateFingering, 0.50f },
            std::pair { fengyin::PerformanceTechnique::halfValve, 0.50f } })
    {
        fengyin::TechniqueMapping mapping;
        mapping.technique = role;
        // Only the user's explicit mappings should add playing techniques.
        mapping.mode = fengyin::TechniqueControlMode::off;
        mapping.strength = strength;
        defaults.add(mapping);
    }
    midi.setTechniqueMappings(defaults);
}

fengyin::SwamFamily MainComponent::currentTechniqueFamily() const
{
    if (! pluginHost.hasPlugin()) return fengyin::SwamFamily::notSwam;
    if (currentPluginBrand != "kong")
        return fengyin::SwamPluginClassifier::classify(pluginHost.getPluginName().toStdString(), {});

    if (const auto* definition = fengyin::KongInstrumentCatalog::find(currentInstrumentKey))
        switch (definition->profile)
        {
            case fengyin::InstrumentMixProfile::saxophone: return fengyin::SwamFamily::saxophone;
            case fengyin::InstrumentMixProfile::strings:  return fengyin::SwamFamily::strings;
            case fengyin::InstrumentMixProfile::brass:    return fengyin::SwamFamily::brass;
            case fengyin::InstrumentMixProfile::woodwind: return fengyin::SwamFamily::woodwind;
            case fengyin::InstrumentMixProfile::generic:  break;
        }
    return fengyin::SwamFamily::other;
}

void MainComponent::refreshLicenseUi()
{
    currentLicenseStatus = license.getStatus();
    isPermanent = currentLicenseStatus.activated;
    isActivated = currentLicenseStatus.canUseFeatures();

    if (isPermanent)
        licenseButton.setButtonText(utf8("✓ 永久版"));
    else if (currentLicenseStatus.trialActive)
    {
        const auto minutes = juce::jmax<juce::int64>(1, (currentLicenseStatus.trialRemainingSeconds + 59) / 60);
        licenseButton.setButtonText(utf8("试用剩余 ") + juce::String(minutes) + utf8(" 分钟"));
    }
    else if (currentLicenseStatus.trialExpired)
        licenseButton.setButtonText(utf8("试用已到期 · 去激活"));
    else
        licenseButton.setButtonText(utf8("开始1小时试用"));
    licenseButton.setColour(juce::TextButton::buttonColourId,
                            isPermanent ? juce::Colour(0xff176b57)
                                        : currentLicenseStatus.trialActive ? juce::Colour(0xff17617a)
                                                                           : juce::Colour(0xff7a4d16));

    if (featureAudioEnabled != isActivated)
    {
        if(!isActivated)leaveStage();
        if (! isActivated)
        {
            if (recorder.isRecording()) recorder.stop();
            windowRecorder.stop();
            pauseAccompaniment();
            videoPlaybackActive = false;
            midi.setPerformanceSink(nullptr);
            pluginHost.detach();
            audio.getDeviceManager().removeAudioCallback(&testSynth);
        }
        else if (pluginHost.hasPlugin())
        {
            // Resuming entitlement restores output only, not a fresh instrument's defaults.
            pluginHost.attachTo(audio.getDeviceManager());
            midi.setPerformanceSink(recordingPerformancePaused?nullptr:&pluginHost);
        }
        else
        {
            audio.getDeviceManager().addAudioCallback(&testSynth);
            midi.setPerformanceSink(recordingPerformancePaused?nullptr:&testSynth);
        }
        featureAudioEnabled = isActivated;
    }
}

void MainComponent::emitLicenseState(const fengyin::LicenseStatus& status)
{
    if (webInterface == nullptr) return;
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty("activated", status.activated);
    result->setProperty("featuresUnlocked", status.canUseFeatures());
    result->setProperty("trialActive", status.trialActive);
    result->setProperty("trialExpired", status.trialExpired);
    result->setProperty("trialRemainingSeconds", status.trialRemainingSeconds);
    result->setProperty("message", status.message);
    webInterface->emitEventIfBrowserIsVisible("licenseStateResult", juce::var(result.release()));
}

void MainComponent::showActivationDialog()
{
    const auto current = license.getStatus();
    if (current.activated)
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                                               utf8("风吟已永久激活"),
                                               utf8("授权编号：") + current.licenseId + "\n" + utf8("本机码：") + license.getMachineCode());
        return;
    }

    auto explanation = current.trialExpired
        ? utf8("1小时完整试用已经结束。请输入永久激活码后继续使用。")
        : current.trialActive
            ? utf8("当前正在完整试用。您也可以随时输入永久激活码。")
            : utf8("您可以立即开始1小时完整试用，或输入永久激活码。试用开始后会连续计算1小时。 ");
    activationDialog = std::make_unique<juce::AlertWindow>(utf8("试用与激活风吟"),
        explanation + utf8("\n\n本机码：") + license.getMachineCode(),
        juce::MessageBoxIconType::QuestionIcon);
    activationDialog->addTextEditor("code", {}, utf8("唯一激活码"));
    activationDialog->addButton(utf8("确认激活"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    if (! current.trialActive && ! current.trialExpired)
        activationDialog->addButton(utf8("开始1小时完整试用"), 2);
    activationDialog->addButton(utf8("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    activationDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        if (result == 1 && activationDialog != nullptr)
        {
            const auto status = license.activate(activationDialog->getTextEditorContents("code"));
            refreshLicenseUi();
            emitLicenseState(status);
            juce::AlertWindow::showMessageBoxAsync(status.activated ? juce::MessageBoxIconType::InfoIcon
                                                                    : juce::MessageBoxIconType::WarningIcon,
                                                   status.activated ? utf8("激活成功") : utf8("无法激活"), status.message);
        }
        else if (result == 2)
        {
            const auto status = license.startTrial();
            refreshLicenseUi();
            emitLicenseState(status);
            juce::AlertWindow::showMessageBoxAsync(status.trialActive ? juce::MessageBoxIconType::InfoIcon
                                                                       : juce::MessageBoxIconType::WarningIcon,
                                                   status.trialActive ? utf8("完整试用已开始") : utf8("无法开始试用"),
                                                   status.trialActive ? utf8("从现在起1小时内，风吟全部功能均可使用。")
                                                                      : status.message);
        }
        activationDialog.reset();
    }), false);
}

void MainComponent::chooseRecordingLocation()
{
    if (recordingLocationChooser.isPending() || checkingRecordingLocation || windowRecorder.busy() || recorder.isRecording())
        return;

    auto start = fengyin::RecordingPaths::root();
    if (!start.isDirectory()) start = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto safe = juce::Component::SafePointer<MainComponent>(this);
    recordingLocationChooser.open(
        [safe](juce::File selected)
        {
            if (!safe || selected == juce::File() || selected == fengyin::RecordingPaths::root()) return;
            safe->checkingRecordingLocation = true;
            safe->lastWebStateAtMs = 0;
            juce::Thread::launch([safe, selected]
            {
                const auto writable = fengyin::RecordingPaths::canSaveTo(selected);
                juce::MessageManager::callAsync([safe, selected, writable]
                {
                    if (!safe) return;
                    safe->checkingRecordingLocation = false;
                    safe->lastWebStateAtMs = 0;
                    const auto notify = [safe](const juce::String& message)
                    {
                        if (safe->webInterface) safe->webInterface->emitEventIfBrowserIsVisible("editorResult", message);
                    };
                    if (safe->windowRecorder.busy() || safe->recorder.isRecording())
                    {
                        notify(utf8("请在录制保存完成后更改位置。"));
                        return;
                    }
                    if (!writable)
                    {
                        notify(utf8("无法写入这个文件夹，请选择其他位置。"));
                        return;
                    }
                    auto& settings = *safe->performanceSettings;
                    const auto oldLocation = settings.getValue("recordingLocation");
                    const auto oldPrevious = settings.getValue("previousRecordingLocation");
                    settings.setValue("recordingLocation", selected.getFullPathName());
                    settings.setValue("previousRecordingLocation", fengyin::RecordingPaths::root().getFullPathName());
                    if (!settings.saveIfNeeded())
                    {
                        settings.setValue("recordingLocation", oldLocation);
                        settings.setValue("previousRecordingLocation", oldPrevious);
                        notify(utf8("未能保存录制位置，请重试。"));
                        return;
                    }
                    fengyin::RecordingPaths::setRoot(selected);
                    notify(utf8("录制保存位置已更新"));
                });
            });
        },
        [safe](const juce::String& message)
        {
            if (safe && safe->webInterface) safe->webInterface->emitEventIfBrowserIsVisible("editorResult", message);
        }, start);
}

void MainComponent::resumeScreenRecording()
{
    if(!isActivated || windowRecorder.busy() || recorder.isRecording())return;
    recordingFolderChooser=std::make_unique<juce::FileChooser>(utf8("选择需要恢复的录屏临时会话文件夹"),fengyin::RecordingPaths::temporary());
    auto safe=juce::Component::SafePointer<MainComponent>(this);
    recordingFolderChooser->launchAsync(juce::FileBrowserComponent::openMode|juce::FileBrowserComponent::canSelectDirectories,
        [safe](const juce::FileChooser& chooser){if(!safe)return;const auto folder=chooser.getResult();if(!folder.isDirectory())return;
            if(safe->windowRecorder.resumeScreenSession(folder)){safe->windowRecorder.generateVideo();safe->updateRecordingPerformanceGate();}
            else if(safe->webInterface)safe->webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",safe->windowRecorder.error());
            safe->lastWebStateAtMs=0;
        });
}
void MainComponent::startRecordingPrompt()
{
    recordingPromptError.clear();
    voicePrompts.stop();recordingPromptPhase=recordingAnnouncementsEnabled?1:2;
    recordingBeginAfterMs=juce::Time::getMillisecondCounterHiRes()+45000;
    if(recordingAnnouncementsEnabled){
        int size=0;const auto* data=BinaryData::getNamedResource(windowRecorder.isAudioOnly()?"REC_PREP_AUDIO_wav":"REC_PREP_SCREEN_wav",size);
        if(!data||!voicePrompts.play(data,size,700000001,recordingPromptVolume)){
            recordingPromptError=utf8("准备提示音不可用，未开始录制");
            recordingPromptPhase=0;windowRecorder.stop();
            if(webInterface)webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",utf8("准备提示音不可用，未开始录制"));
        }
    }
    lastWebStateAtMs=0;
}
void MainComponent::advanceRecordingPrompt(int token)
{
    if(token==700000001&&recordingPromptPhase==1)recordingPromptPhase=2;
    else if(token==700000002&&recordingPromptPhase==3){
        recordingPromptPhase=4;
        // Prompt completion is the output callback, not the physical speaker.
        // Allow the device/loopback tail to drain before opening the start gate.
        recordingBeginAfterMs=juce::Time::getMillisecondCounterHiRes()+juce::jmax(150.0,audio.getStatus().estimatedBufferLatencyMs*2+60.0);
    }else if(token!=0&&token!=700000001&&token!=700000002&&webInterface)
        webInterface->emitEventIfBrowserIsVisible("voiceFinished",token);
    if(!windowRecorder.preparing()){if(recordingPromptPhase>0)voicePrompts.stop();recordingPromptPhase=0;return;}
    if(recordingPromptPhase==2&&windowRecorder.prepared()){
        int size=0;const auto* data=BinaryData::getNamedResource("REC_BEGIN_BEEP_wav",size);
        if(data&&voicePrompts.play(data,size,700000002,juce::jmax(.15f,recordingPromptVolume)))recordingPromptPhase=3;
        else{recordingPromptError=utf8("开始提示音不可用，未开始录制");recordingPromptPhase=0;windowRecorder.stop();}
    }
    if(recordingPromptPhase==4&&juce::Time::getMillisecondCounterHiRes()>=recordingBeginAfterMs){
        windowRecorder.beginCapture();recordingPromptPhase=0;lastWebStateAtMs=0;
    }else if(recordingPromptPhase>0&&recordingPromptPhase<4&&juce::Time::getMillisecondCounterHiRes()>recordingBeginAfterMs){
        recordingPromptError=utf8("录制准备超时，未开始录制");
        voicePrompts.stop();windowRecorder.stop();recordingPromptPhase=0;
    }
}
void MainComponent::updateRecordingPerformanceGate()
{
    const bool pause=windowRecorder.stopping()&&!windowRecorder.wasCancelled();
    if(pause==recordingPerformancePaused)return;
    recordingPerformancePaused=pause;
    if(pause){
        if(stage.active())stage.resetPerformance();
        midi.setPerformanceSink(nullptr);
        if(pluginHost.hasPlugin())pluginHost.resetPerformance();else testSynth.resetPerformance();
    }else if(isActivated&&!pluginLoading&&!effectLoading){
        if(stage.active())midi.setPerformanceSink(&stage);else if(pluginHost.hasPlugin())midi.setPerformanceSink(&pluginHost);else midi.setPerformanceSink(&testSynth);
    }
    lastWebStateAtMs=0;
}
void MainComponent::toggleScreenRecording()
{
    auto tell=[this](const juce::String& message){if(webInterface)webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",message);};
    if(windowRecorder.needsVideoGeneration()){
        windowRecorder.generateVideo();updateRecordingPerformanceGate();return;
    }
    if(windowRecorder.busy()){
        if(!windowRecorder.isAudioOnly()){voicePrompts.stop();recordingPromptPhase=0;windowRecorder.stop();updateRecordingPerformanceGate();}
        else tell(utf8("请先停止录音，再开始录屏"));
        lastWebStateAtMs=0;return;
    }
    if(!isActivated){tell(utf8("请先激活或开启试用"));return;}
    if(recorder.isRecording()){tell(utf8("请先停止录音，再开始录屏"));return;}
    const auto type=audio.getStatus().deviceType;
    if(superLowLatencyRunning || type.containsIgnoreCase("ASIO") || type.containsIgnoreCase("Exclusive")){
        tell(utf8("录屏采集系统扬声器，请使用Windows共享输出，并让吹奏和伴奏从同一默认扬声器播放"));return;
    }
    interruptIdleVideoPreparation();voicePrompts.stop();
    const auto* peer=getPeer();const auto handle=peer?reinterpret_cast<std::uintptr_t>(peer->getNativeHandle()):0;
    if(windowRecorder.startScreen(handle,true))startRecordingPrompt();else tell(windowRecorder.error());
    lastWebStateAtMs=0;
}
void MainComponent::toggleRecording()
{
    interruptIdleVideoPreparation();
   #if JUCE_WINDOWS
    if(windowRecorder.busy()) {
        if(windowRecorder.isAudioOnly()){voicePrompts.stop();recordingPromptPhase=0;windowRecorder.stop();updateRecordingPerformanceGate();}
        lastWebStateAtMs=0;return;
    }
    auto tell=[this](const juce::String& message){if(webInterface)webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",message);};
    if(!isActivated){tell(utf8("请先激活或开启试用"));return;}
    const auto type=audio.getStatus().deviceType;
    if(superLowLatencyRunning || type.containsIgnoreCase("ASIO") || type.containsIgnoreCase("Exclusive")) {
        tell(utf8("录音固定采集系统扬声器，请先切换Windows共享或共享低延迟模式，并让伴奏从同一默认扬声器播放"));return;
    }
    voicePrompts.stop();
    if(windowRecorder.startAudio(true))startRecordingPrompt();else tell(windowRecorder.error());
    lastWebStateAtMs=0;
    return;
   #endif
    if(windowRecorder.busy())return;
    if (recorder.isRecording())
    {
        recorder.stop();
        recordButton.setButtonText(utf8("● 开始录音"));
        recordButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff253b52));
        recordingStatus.setText(utf8("已保存：") + recorder.getLastFile().getFullPathName(), juce::dontSendNotification);
        if(webInterface)webInterface->emitEventIfBrowserIsVisible("recordingSaved",
            recorder.getLastError().isEmpty() && recorder.getLastFile().existsAsFile());
        return;
    }

    const auto status = audio.getStatus();
    auto* device = audio.getDeviceManager().getCurrentAudioDevice();
    const auto channels = device != nullptr ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
    const auto recordingName = pluginHost.hasPlugin()
        ? utf8(fengyin::SwamPluginClassifier::instrumentChineseName(pluginHost.getPluginName().toStdString()))
        : utf8("测试音源");
    if (! recorder.start(status.sampleRate, juce::jmax(1, channels), recordingName))
    {
        recordingStatus.setText(recorder.getLastError(), juce::dontSendNotification);
        return;
    }
    recordButton.setButtonText(utf8("■ 停止并保存"));
    recordButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xffa73545));
    recordingStatus.setText(utf8("正在录音  00:00"), juce::dontSendNotification);
}

void MainComponent::emitAudioSettingsState(bool success, const juce::String& message)
{
    if (webInterface == nullptr || ! webInterfaceReady) return;

    const auto status = audio.getStatus();
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty("success", success && status.ready);
    result->setProperty("message", message.isNotEmpty() ? message : status.error.isNotEmpty()
        ? status.error : !status.ready ? utf8("音频尚未启动，请检查启动诊断信息") : juce::String());
    result->setProperty("type", status.deviceType);
    result->setProperty("output", status.deviceName);
    result->setProperty("sampleRate", status.sampleRate);
    result->setProperty("bufferSize", status.bufferSize);
    result->setProperty("actualEnginePeriod", status.actualEnginePeriod);
    result->setProperty("latency", status.estimatedBufferLatencyMs);
    result->setProperty("xruns", status.xRunCount);
    result->setProperty("cpuUsage", status.cpuUsage);
    result->setProperty("droppedMidiEvents", static_cast<juce::int64>(pluginHost.getDroppedMidiEventCount()));
    result->setProperty("automatic", audio.isAutomaticMode());
    result->setProperty("callbackOverruns", static_cast<juce::int64>(pluginHost.getCallbackOverruns()));
    result->setProperty("lowLatencyMode", status.deviceType.containsIgnoreCase("Low Latency Mode")
                                              || status.deviceType.containsIgnoreCase("RAW Test Mode")
                                              || status.deviceType.containsIgnoreCase(utf8("低延迟"))
                                              || audio.isSharedAsioModeActive());
    result->setProperty("sharedAsioAvailable", audio.isSharedAsioModeAvailable());
    result->setProperty("sharedAsioActive", audio.isSharedAsioModeActive());

    juce::Array<juce::var> types;
    for (const auto& item : audio.getAvailableDeviceTypes()) types.add(item);
    result->setProperty("types", juce::var(types));

    juce::Array<juce::var> outputs;
    for (const auto& item : audio.getAvailableOutputDevices(status.deviceType)) outputs.add(item);
    result->setProperty("outputs", juce::var(outputs));

    juce::Array<juce::var> rates;
    for (const auto item : audio.getAvailableSampleRates()) rates.add(item);
    result->setProperty("sampleRates", juce::var(rates));

    juce::Array<juce::var> buffers;
    for (const auto item : audio.getAvailableBufferSizes()) buffers.add(item);
    result->setProperty("bufferSizes", juce::var(buffers));
    webInterface->emitEventIfBrowserIsVisible("audioSettingsState", juce::var(result.release()));
}

void MainComponent::applyAudioSettingsFromWeb(const juce::var& payload)
{
    if(windowRecorder.busy()) {
        emitAudioSettingsState(false,utf8("请先停止并保存录制，再更改音频设备"));return;
    }
    const auto previous = audio.getStatus();
    const auto previousWasSharedAsio = previous.deviceType.equalsIgnoreCase("ASIO")
        && previous.deviceName.containsIgnoreCase("KoordASIO");
    if (recorder.isRecording()) toggleRecording();

    const auto requestedType = payload.getProperty("type", previous.deviceType).toString();
    const auto requestedOutput = payload.getProperty("output", previous.deviceName).toString();
    const auto requestedRate = static_cast<double>(payload.getProperty("sampleRate", previous.sampleRate));
    const auto requestedBuffer = static_cast<int>(payload.getProperty("bufferSize", previous.bufferSize));

   #if JUCE_WINDOWS
    if (requestedType.containsIgnoreCase("ASIO4ALL") && !fengyin::AudioDeviceService::bridgeDependenciesAvailable())
    {
        juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle(utf8("安装可选低延迟组件"))
            .withMessage(utf8("此模式需要ASIO4ALL和VB-CABLE。现在打开随包安装向导？安装过程中可能要求管理员确认和重启。安装完成前保持Windows共享输出。"))
            .withButton(utf8("安装")).withButton(utf8("取消")),
            [safe=juce::Component::SafePointer<MainComponent>(this)](int result)
            {
                if (!safe || result != 1) return;
                const auto folder=juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory().getChildFile("components");
                juce::Thread::launch([safe,folder]
                {
                    bool success=true;
                    for (const auto& relative : {"ASIO4ALL/ASIO4ALL_2_22.exe","VB-CABLE/VBCABLE_Setup_x64.exe"})
                    {
                        const auto file=folder.getChildFile(relative);
                        if (!file.existsAsFile()) {success=false;break;}
                        const auto path=file.getFullPathName();
                        const auto directory=file.getParentDirectory().getFullPathName();
                        SHELLEXECUTEINFOW info{};info.cbSize=sizeof(info);info.fMask=SEE_MASK_NOCLOSEPROCESS;
                        info.lpVerb=L"runas";info.lpFile=path.toWideCharPointer();info.lpDirectory=directory.toWideCharPointer();info.nShow=SW_SHOWNORMAL;
                        if (!ShellExecuteExW(&info) || !info.hProcess) {success=false;break;}
                        // Bound the worker without killing a vendor installer.
                        const auto waited=WaitForSingleObject(info.hProcess,20 * 60 * 1000);
                        DWORD code=1;const bool exited=GetExitCodeProcess(info.hProcess,&code)!=0;CloseHandle(info.hProcess);
                        if(waited!=WAIT_OBJECT_0 || !exited || (code!=0 && code!=3010)) {success=false;break;}
                    }
                    juce::MessageManager::callAsync([safe,success]
                    {
                        if(!safe)return;
                        safe->pluginStatus.setText(success ? utf8("组件安装向导已结束，请重启电脑后再选择风吟低延迟模式；重启后会重新检测组件是否可用。")
                            : utf8("组件安装未完成或已取消，继续使用Windows共享输出。"),juce::dontSendNotification);
                    });
                });
            });
        emitAudioSettingsState();
        return;
    }
   #endif

    auto error = requestedType == previous.deviceType ? juce::String() : audio.selectDeviceType(requestedType);
    if (error.isEmpty())
    {
        const auto outputs = audio.getAvailableOutputDevices(requestedType);
        auto output = outputs.contains(requestedOutput) ? requestedOutput : audio.getStatus().deviceName;
        if (! outputs.contains(output) && ! outputs.isEmpty()) output = outputs[0];

        auto sampleRate = requestedRate > 0.0 ? requestedRate : 48000.0;
        const auto rates = audio.getAvailableSampleRates();
        if (! rates.isEmpty() && ! rates.contains(sampleRate))
        {
            sampleRate = rates[0];
            for (const auto candidate : rates)
                if (std::abs(candidate - requestedRate) < std::abs(sampleRate - requestedRate)) sampleRate = candidate;
        }

        auto bufferSize = requestedBuffer > 0 ? requestedBuffer : 128;
        const auto buffers = audio.getAvailableBufferSizes();
        if (! buffers.isEmpty() && ! buffers.contains(bufferSize))
        {
            bufferSize = buffers[0];
            for (const auto candidate : buffers)
                if (std::abs(candidate - requestedBuffer) < std::abs(bufferSize - requestedBuffer)) bufferSize = candidate;
        }
        error = output.isEmpty() ? utf8("没有可用的声音输出设备")
                                 : audio.applyOutputSetup(output, sampleRate, bufferSize);
    }

    // KoordASIO 的 buffer 切换由 AudioDeviceService 在同一驱动内恢复。
    // 这里不重复切换设备类型，避免一次失败触发第二次驱动重启。
    bool restoredPrevious = false;
    if (error.isNotEmpty() && ! previousWasSharedAsio && previous.ready && previous.deviceType.isNotEmpty()
        && !audio.getStatus().ready)
    {
        const auto restoreTypeError = audio.selectDeviceType(previous.deviceType);
        if (restoreTypeError.isEmpty())
            restoredPrevious = audio.applyOutputSetup(previous.deviceName, previous.sampleRate,
                                                      previous.bufferSize).isEmpty()
                && audio.getStatus().ready;
    }

    emitAudioSettingsState(error.isEmpty(), error.isEmpty()
        ? utf8("设置已保存并立即生效")
        : (restoredPrevious ? utf8("无法应用，已恢复上一个可用设置：") + error : error));
}

void MainComponent::showDeviceSettings()
{
    if(windowRecorder.busy()){if(webInterface)webInterface->emitEventIfBrowserIsVisible("screenRecordingMessage",utf8("请先停止并保存录屏，再更改音频设备"));return;}
    const auto current = audio.getStatus();
    const auto types = audio.getAvailableDeviceTypes();
    deviceDialog = std::make_unique<juce::AlertWindow>(utf8("声音设备设置"),
        utf8("Windows 模式使用共享输出；风吟低延迟模式使用 ASIO4ALL，并通过虚拟扬声器接收系统声音。"),
        juce::MessageBoxIconType::QuestionIcon);
    deviceDialog->addComboBox("type", types, utf8("声音驱动"));
    auto* typeBox = deviceDialog->getComboBoxComponent("type");
    typeBox->setText(current.deviceType, juce::dontSendNotification);
    deviceDialog->addComboBox("output", audio.getAvailableOutputDevices(current.deviceType), utf8("输出设备"));
    auto* outputBox = deviceDialog->getComboBoxComponent("output");
    outputBox->setText(current.deviceName, juce::dontSendNotification);
    juce::StringArray rateLabels;
    int selectedRate = 1;
    const auto availableRates = audio.getAvailableSampleRates();
    for (int index = 0; index < availableRates.size(); ++index)
    {
        const auto rate = juce::roundToInt(availableRates[index]);
        rateLabels.add(juce::String(rate) + (rate == 48000 ? utf8(" Hz（推荐）") : " Hz"));
        if (std::abs(availableRates[index] - current.sampleRate) < 1.0) selectedRate = index + 1;
    }
    if (rateLabels.isEmpty()) rateLabels.add(juce::String(juce::roundToInt(current.sampleRate)) + " Hz");
    deviceDialog->addComboBox("rate", rateLabels, utf8("采样率"));
    auto* rateBox = deviceDialog->getComboBoxComponent("rate");
    rateBox->setSelectedId(selectedRate, juce::dontSendNotification);
    juce::StringArray bufferLabels;
    int selectedBuffer = 1;
    const auto availableBuffers = audio.getAvailableBufferSizes();
    for (int index = 0; index < availableBuffers.size(); ++index)
    {
        const auto size = availableBuffers[index];
        bufferLabels.add(juce::String(size) + (size == 128 ? utf8("（低延迟）")
                                               : size == 256 ? utf8("（更稳定）") : juce::String()));
        if (size == current.bufferSize) selectedBuffer = index + 1;
    }
    if (bufferLabels.isEmpty()) bufferLabels.add(juce::String(current.bufferSize));
    deviceDialog->addComboBox("buffer", bufferLabels, utf8("共享缓冲周期"));
    auto* bufferBox = deviceDialog->getComboBoxComponent("buffer");
    bufferBox->setSelectedId(selectedBuffer, juce::dontSendNotification);
    typeBox->onChange = [this, typeBox, outputBox]
    {
        outputBox->clear(juce::dontSendNotification);
        outputBox->addItemList(audio.getAvailableOutputDevices(typeBox->getText()), 1);
        if (outputBox->getNumItems() > 0) outputBox->setSelectedId(1, juce::dontSendNotification);
    };
    deviceDialog->addButton(utf8("应用设置"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    deviceDialog->addButton(utf8("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    deviceDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        if (result == 1 && deviceDialog != nullptr)
        {
            if (recorder.isRecording()) toggleRecording();
            const auto type = deviceDialog->getComboBoxComponent("type")->getText();
            const auto output = deviceDialog->getComboBoxComponent("output")->getText();
            auto error = audio.selectDeviceType(type);
            if (error.isEmpty())
            {
                const auto rate = deviceDialog->getComboBoxComponent("rate")->getText().getDoubleValue();
                const auto buffer = deviceDialog->getComboBoxComponent("buffer")->getText().getIntValue();
                error = audio.applyOutputSetup(output, rate, buffer);
            }
            juce::AlertWindow::showMessageBoxAsync(error.isEmpty() ? juce::MessageBoxIconType::InfoIcon
                                                                    : juce::MessageBoxIconType::WarningIcon,
                error.isEmpty() ? utf8("设置已应用") : utf8("无法应用设置"),
                error.isEmpty() ? utf8("声音设备设置已保存，下次启动会自动使用。") : error);
        }
        deviceDialog.reset();
    }), false);
}

void MainComponent::showMidiSetup()
{
    midiDialogDevices = midi.getAvailableDevices();
    if (midiDialogDevices.empty())
    {
        juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, utf8("没有发现电吹管"),
            utf8("请用 USB 线连接电吹管并打开电源，然后点击“连接向导”重试。"));
        return;
    }
    juce::StringArray names;
    for (const auto& device : midiDialogDevices) names.add(device.name);
    midiDialog = std::make_unique<juce::AlertWindow>(utf8("电吹管连接向导"),
        utf8("选择设备。常见电吹管会自动匹配；如果吹奏时气息没有变化，请使用“吹长音自动识别”。"),
        juce::MessageBoxIconType::QuestionIcon);
    midiDialog->addComboBox("midiDevice", names, utf8("电吹管设备"));
    auto* deviceBox = midiDialog->getComboBoxComponent("midiDevice");
    deviceBox->setSelectedId(1, juce::dontSendNotification);
    for (int i = 0; i < static_cast<int>(midiDialogDevices.size()); ++i)
        if (midiDialogDevices[static_cast<size_t>(i)].name == midi.getConnectedDeviceName())
            deviceBox->setSelectedId(i + 1, juce::dontSendNotification);
    midiDialog->addComboBox("breathCC", { utf8("CC2（大多数电吹管）"), utf8("CC11（表情）"), utf8("CC1（调制）") }, utf8("气息控制器"));
    auto* ccBox = midiDialog->getComboBoxComponent("breathCC");
    const auto currentCc = midi.getBreathController();
    ccBox->setSelectedId(currentCc == 11 ? 2 : currentCc == 1 ? 3 : 1, juce::dontSendNotification);
    midiDialog->addButton(utf8("连接并保存"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    midiDialog->addButton(utf8("吹长音自动识别"), 2);
    midiDialog->addButton(utf8("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    midiDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        if ((result == 1 || result == 2) && midiDialog != nullptr)
        {
            const auto index = midiDialog->getComboBoxComponent("midiDevice")->getSelectedId() - 1;
            if (juce::isPositiveAndBelow(index, static_cast<int>(midiDialogDevices.size())))
            {
                const auto identifier = midiDialogDevices[static_cast<size_t>(index)].identifier;
                if (! midi.connect(identifier))
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, utf8("连接失败"),
                                                           utf8("请重新插拔设备后再试。"));
                else if (result == 2)
                    startBreathDetection(identifier);
                else
                {
                    const int controllers[] { 2, 11, 1 };
                    const auto selected = juce::jlimit(1, 3, midiDialog->getComboBoxComponent("breathCC")->getSelectedId());
                    midi.setBreathController(controllers[selected - 1]);
                }
            }
        }
        midiDialog.reset();
    }), false);
}

void MainComponent::startBreathDetection(const juce::String&, bool webOnly)
{
    if (!midi.getSnapshot().deviceConnected) return;
    breathDetectionConnectionGeneration = midi.getConnectionGeneration();
    breathDetectionActive = true;
    webBreathDetectionActive = webOnly;
    if (webOnly)
    {
        midi.beginGuidedBreathMatch();
        guidedMatchPhase = fengyin::GuidedBreathMatch::Phase::waiting;
        emitGuidedMatch("waiting");
    }
    else
    {
        midi.beginBreathDetection();
        breathDetectionEndsAtMs = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    }
}

void MainComponent::emitGuidedMatch(const char* phase)
{
    guidedMatchWebPhase = phase;
    if (webInterface == nullptr) return;
    auto result = std::make_unique<juce::DynamicObject>();
    result->setProperty("request", guidedMatchRequest);
    result->setProperty("phase", juce::String(phase));
    webInterface->emitEventIfBrowserIsVisible("guidedBreathMatch", juce::var(result.release()));
}

void MainComponent::showExpressionSettings()
{
    const auto current = midi.getExpressionSettings();
    expressionDialog = std::make_unique<juce::AlertWindow>(utf8("吹奏手感调节"),
        utf8("推荐先使用“自然、均衡”。气息抖动时调得更稳定，轻吹不响时调得更灵敏。弯音信号由风吟原样传给音源。"),
        juce::MessageBoxIconType::QuestionIcon);
    expressionDialog->addComboBox("response", { utf8("灵敏（轻吹更容易响）"), utf8("自然（推荐）"), utf8("稳重（强吹变化更明显）") }, utf8("气息响应"));
    expressionDialog->getComboBoxComponent("response")->setSelectedId(current.curve < 0.8f ? 1 : current.curve > 1.2f ? 3 : 2,
                                                                        juce::dontSendNotification);
    expressionDialog->addComboBox("smooth", { utf8("快速（变化最灵敏）"), utf8("均衡（推荐）"), utf8("稳定（减少气息抖动）") }, utf8("平滑程度"));
    expressionDialog->getComboBoxComponent("smooth")->setSelectedId(current.smoothing > 0.38f ? 1 : current.smoothing < 0.2f ? 3 : 2,
                                                                      juce::dontSendNotification);
    expressionDialog->addComboBox("threshold", { utf8("灵敏（适合轻吹）"), utf8("均衡（推荐）"), utf8("防误触（过滤微弱气流）") }, utf8("起音门槛"));
    expressionDialog->getComboBoxComponent("threshold")->setSelectedId(current.threshold < 0.018f ? 1 : current.threshold > 0.045f ? 3 : 2,
                                                                         juce::dontSendNotification);
    expressionDialog->addButton(utf8("应用"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    expressionDialog->addButton(utf8("恢复推荐"), 2);
    expressionDialog->addButton(utf8("取消"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    expressionDialog->enterModalState(true, juce::ModalCallbackFunction::create([this](int result)
    {
        if ((result == 1 || result == 2) && expressionDialog != nullptr)
        {
            fengyin::ExpressionSettings next;
            if (result == 1)
            {
                const float curves[] { 0.65f, 0.9f, 1.45f };
                const float smoothing[] { 0.48f, 0.28f, 0.14f };
                const float thresholds[] { 0.008f, 0.02f, 0.06f };
                const auto selected = [this](const char* name)
                { return juce::jlimit(1, 3, expressionDialog->getComboBoxComponent(name)->getSelectedId()) - 1; };
                next = { thresholds[selected("threshold")], curves[selected("response")],
                         smoothing[selected("smooth")], 1.0f };
            }
            midi.setExpressionSettings(next);
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon, utf8("吹奏手感已更新"),
                                                   utf8("设置已保存，您现在可以直接试吹。"));
        }
        expressionDialog.reset();
    }), false);
}

juce::String MainComponent::midiNoteName(int note)
{
    static constexpr const char* names[] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String(names[note % 12]) + juce::String(note / 12 - 1);
}

void MainComponent::emitMidiConnectionState()
{
    if (!webInterface || !webInterfaceReady) return;
    auto state = bluetoothMidi.snapshot();
    auto* object = state.getDynamicObject();
    object->setProperty("inputConnected", midi.getSnapshot().deviceConnected);
    object->setProperty("connectedId", activeBluetoothId);
    object->setProperty("inputName", midi.getConnectedDeviceName());
    object->setProperty("inputGeneration", static_cast<juce::int64>(midi.getConnectionGeneration()));
    if (midiConnectionNotice.isNotEmpty()) object->setProperty("notice", midiConnectionNotice);
    object->setProperty("inputId", midi.getConnectedDeviceIdentifier());
    object->setProperty("inputTransport", midi.isExternalConnected() ? "bluetooth" : "usb");
    juce::Array<juce::var> usb;
    for (const auto& device : midi.getLastAvailableDevices())
    {
        auto* row = new juce::DynamicObject();
        row->setProperty("id", device.identifier); row->setProperty("name", device.name);
        usb.add(juce::var(row));
    }
    object->setProperty("usbDevices", juce::var(usb));
    webInterface->emitEventIfBrowserIsVisible("midiConnectionState", state);
}

void MainComponent::handleMidiConnectionAction(const juce::var& payload)
{
    const auto action = payload["action"].toString(), id = payload["id"].toString();
    if (action == "state") { emitMidiConnectionState(); return; }
    if (action == "usb")
    {
        bluetoothMidi.setReceiver({}); bluetoothMidi.command("disconnect");
        activeBluetoothId.clear(); desiredBluetoothId.clear(); midi.suspendAutomaticConnection(false);
        midi.connect(id); lastWebStateAtMs = 0; emitMidiConnectionState(); return;
    }
    if (action == "connect" || action == "repair")
    {
        reconcileMidiInputs();
        if (midi.getSnapshot().deviceConnected && !midi.isExternalConnected())
        {
            midiConnectionNotice = utf8("当前已通过USB连接电吹管，请拔掉USB数据线再使用蓝牙连接");
            emitMidiConnectionState(); return;
        }
    }
    midiConnectionNotice.clear();
    if (action == "connect" || action == "repair" || action == "forget")
    {
        bool known = false;
        const auto state = bluetoothMidi.snapshot();
        if (const auto* rows = state["devices"].getArray())
            for (const auto& row : *rows) known |= row["id"].toString() == id;
        if (!known) { emitMidiConnectionState(); return; }
    }
    if (action == "repair" && bluetoothMidi.snapshot()["repairId"].toString() != id) { emitMidiConnectionState(); return; }
    if (action == "connect" || action == "repair") desiredBluetoothId = id;
    if (action == "disconnect" || action == "cancel" || (action == "forget" && id == desiredBluetoothId)) desiredBluetoothId.clear();
    if (action == "connect" || action == "repair" || action == "disconnect" || action == "cancel" || action == "forget")
    {
        midi.suspendAutomaticConnection(false);
        if (action == "disconnect" || action == "cancel" || (action == "forget" && id == activeBluetoothId))
        {
            bluetoothMidi.setReceiver({});
            if (midi.isExternalConnected() || action == "disconnect") midi.disconnect();
            activeBluetoothId.clear(); lastWebStateAtMs = 0;
        }
    }
    if (action == "connect" || action == "repair" || action == "disconnect" || action == "cancel" || action == "forget"
        || action == "scan" || action == "stopScan") bluetoothMidi.command(action, id);
    emitMidiConnectionState();
}

void MainComponent::reconcileMidiInputs()
{
    midi.suspendAutomaticConnection(false);
    midi.pollConnection();
    const bool usbPresent = !midi.getLastAvailableDevices().empty();
    if (!usbPresent) midiConnectionNotice.clear();
    if (usbPresent && (midi.isExternalConnected() || activeBluetoothId.isNotEmpty() || desiredBluetoothId.isNotEmpty()))
    {
        // Stop delivery and invalidate the BLE request before opening USB.
        juce::Logger::writeToLog("Bluetooth MIDI: USB/system MIDI takeover; available inputs="+juce::String(static_cast<int>(midi.getLastAvailableDevices().size())));
        bluetoothMidi.setReceiver({});
        bluetoothMidi.command("disconnect");
        desiredBluetoothId.clear(); activeBluetoothId.clear();
        if (midi.isExternalConnected()) midi.disconnect();
        midi.refreshAndConnectFirstAvailable();
        lastWebStateAtMs = 0;
    }
}

std::optional<fengyin::SoundPreset> MainComponent::stagePreset(const juce::String& key)
{
    if(key.startsWith("custom:")){
        auto preset=presetStore.findById(key.substring(7));
        if(preset && preset->published && !preset->studioDraft)return preset;
        return {};
    }
    const auto id=key.fromFirstOccurrenceOf("builtin:",false,false);
    for(const auto& item:fengyin::publishedToneCatalog)if(id==utf8(item.id.data())){
        if(auto it=publishedPresetCache.find(id);it!=publishedPresetCache.end())return it->second;
        auto bytes=embeddedToneAsset(item.assetName);
        juce::TemporaryFile tmp(".fytonepack");
        if(!bytes.data || !tmp.getFile().replaceWithData(bytes.data,size_t(bytes.size)))return {};
        juce::String error;
        auto preset=fengyin::TonePackage::read(tmp.getFile(),error);
        if(preset)publishedPresetCache[id]=*preset;
        return preset;
    }
    return {};
}
void MainComponent::sendStageResult(uint64_t request,bool ok,const juce::String& message)
{
    if(!webInterface || (request && request!=stageRequest))return;
    juce::DynamicObject::Ptr info=new juce::DynamicObject();
    info->setProperty("ok",ok);info->setProperty("message",message);
    info->setProperty("id",stage.planId());info->setProperty("group",stage.selected());
    webInterface->emitEventIfBrowserIsVisible("stageResult",juce::var(info.get()));lastWebStateAtMs=0;
}
void MainComponent::leaveStage()
{
    ++stageRequest;
    if(!stage.active())return;
    midi.setPerformanceSink(nullptr);stage.resetPerformance();
    if(auto old=stage.detachBank(audio.getDeviceManager())) retiringStageBanks.push_back(std::move(old));
    applyGlobalReverb();
    midi.setTechniqueContext(currentInstrumentKey);
    if(isActivated && !recordingPerformancePaused){
        if(pluginHost.hasPlugin())midi.setPerformanceSink(&pluginHost);
        else {pluginHost.detach();audio.getDeviceManager().addAudioCallback(&testSynth);midi.setPerformanceSink(&testSynth);}
    }
    lastWebStateAtMs=0;
}
void MainComponent::setPerformanceVolume(float value)
{
    const auto volume = unitControl(value, masterOutput.getGain());
    masterOutput.setGain(volume);
    masterVolume.setValue(volume, juce::dontSendNotification);
    performanceSettings->setValue("performanceVolume", double(volume));
}

void MainComponent::applyGlobalReverb()
{
    // The native reverb's full performance range is 0 to 60% wet.
    // Keep the authored tone value separate from the user's playback control.
    masterOutput.setPlaybackReverbOverride(editingReturnValid ? -1.0f : .6f * globalReverb);
    if (stage.active())
        stage.setMix(globalReverb);
    else if (!editingReturnValid && !pluginLoading && !effectLoading && pluginHost.usesPerformanceReverb())
        pluginHost.setPerformanceReverbMix(globalReverb);
}

void MainComponent::applyStageControls(const juce::var& payload)
{
    auto live=stage.current();if(!live)return;
    const auto plan=payload["plan"];const auto groups=plan["groups"];
    for(int g=0;g<groups.size();++g){
        auto& group=*live->groups[size_t(g)];group.key.store(fengyin::PitchKey::normalise(int(groups[g]["key"])));
        const auto layers=groups[g]["layers"];
        for(int i=0;i<layers.size();++i)if(auto* l=group.layers[size_t(i)].get()){
            const int oct=int(layers[i]["octave"]);
            l->octave.store(oct >= -48 && oct <= 48 && oct % 12 == 0 ? oct : 0);
            l->delayMs.store(i?juce::jlimit(0,50,int(layers[i]["delay"])):0);
            l->gain.store(i?juce::jlimit(0,100,int(layers[i].getProperty("gain",100)))*.01f:1.f);
        }
    }
    // Global control mode survives plan loads and editor previews.
    stage.select(int(payload["group"]));
    applyGlobalReverb();
    stage.setTempo(midi.getMusicTempoMode());
}
void MainComponent::loadStagePlan(const juce::var& payload)
{
    const auto ticket=++stageRequest;
    const auto plan=payload["plan"];const auto groups=plan["groups"];
    if(!groups.isArray() || groups.size()<1 || groups.size()>16 || plan["id"].toString().isEmpty()){
        sendStageResult(ticket,false,utf8("请先添加主音色"));return;
    }
    auto bank=std::make_shared<fengyin::StageBank>();bank->id=plan["id"].toString();
    juce::Array<juce::var> layout;
    for(int g=0;g<groups.size();++g){
        const auto layers=groups[g]["layers"];juce::Array<juce::var> ids;
        if(!layers.isArray() || layers.size()<1 || layers.size()>3){sendStageResult(ticket,false,utf8("请先选择主音色"));return;}
        for(int i=0;i<layers.size();++i)ids.add(layers[i]["tone"].toString());
        layout.add(juce::var(ids));
    }
    bank->layout=juce::JSON::toString(juce::var(layout),true);
    if(auto active=stage.current();active && active->id==bank->id && active->layout==bank->layout){
        applyStageControls(payload);sendStageResult(ticket,true,{});return;
    }
    for(int g=0;g<groups.size();++g){
        auto group=std::make_unique<fengyin::StageGroup>();const auto layers=groups[g]["layers"];
        for(int i=0;i<layers.size();++i){
            auto preset=stagePreset(layers[i]["tone"].toString());
            if(!preset){sendStageResult(ticket,false,utf8("音色组")+juce::String(g+1)+utf8("尚未选择有效音色"));return;}
            auto layer=std::make_unique<fengyin::StageLayer>();auto& p=layer->preset=*preset;
            auto xml=juce::parseXML(p.instrumentDescriptionXml);juce::PluginDescription saved;
            const bool valid=xml && saved.loadFromXml(*xml);
            for(const auto& candidate:cachedInstrumentPlugins){
                if(candidate.createIdentifierString()!=p.pluginIdentifier &&
                   !(valid && candidate.uniqueId==saved.uniqueId && candidate.pluginFormatName==saved.pluginFormatName &&
                     candidate.manufacturerName.trim().equalsIgnoreCase(saved.manufacturerName.trim())))continue;
                layer->instrument=candidate;break;
            }
            auto fail=[&](const juce::String& reason){sendStageResult(ticket,false,p.name+utf8("：")+reason);};
            if(layer->instrument.name.isEmpty()){if(!pluginCatalog.getProgress().scanning)startPluginScan();fail(utf8("未找到音源，请在扫描完成后重试"));return;}
            if(valid && p.pluginBrand=="swam" && saved.version!=layer->instrument.version){
                if(saved.version!="3.8.2" || layer->instrument.version!="3.9.4"){fail(utf8("SWAM 版本与方案不兼容"));return;}
                layer->verifyMigration=true;
            }
            std::erase_if(p.effects,[](const auto& fx){
                auto x=juce::parseXML(fx.descriptionXml);juce::PluginDescription d;
                return x && d.loadFromXml(*x) && ((d.name=="Pro-R 2" && d.manufacturerName.containsIgnoreCase("FabFilter")) ||
                    (d.name=="KeySpace" && d.manufacturerName.equalsIgnoreCase("KeySolutions")));
            });
            auto resolved=fengyin::resolvePresetEffects(p.effects,cachedEffectPlugins,true);
            if(!resolved.success){fail(utf8("缺少效果器 ")+resolved.required.name);return;}
            if(p.pluginBrand=="sf2"){
                auto sf=fengyin::sf2::State::decode(p.instrumentState.getData(),int(p.instrumentState.getSize()));
                if(!sf || !fengyin::sf2::resourceFile(sf->hash).existsAsFile()){fail(utf8("缺少方案引用的 SF2 文件"));return;}
                layer->setSoundFontRange(fengyin::sf2::resourceFile(sf->hash),sf->bank,sf->program);
            }
            if(p.pluginBrand!="sf2"){layer->playable=fengyin::stageDeclaredNotes(p);layer->rangeKnown=layer->playable.any();}
            group->layers[size_t(i)]=std::move(layer);
        }
        bank->groups.push_back(std::move(group));
    }
    buildStageLayer(bank,0,0,payload,ticket);
}
void MainComponent::buildStageLayer(std::shared_ptr<fengyin::StageBank> bank,int group,int slot,juce::var payload,uint64_t ticket)
{
    if(ticket!=stageRequest || !isActivated)return;
    if(slot==0 && webInterface){
        juce::DynamicObject::Ptr progress=new juce::DynamicObject();
        progress->setProperty("done",group);
        progress->setProperty("total",int(bank->groups.size()));
        webInterface->emitEventIfBrowserIsVisible("stageProgress",juce::var(progress.get()));
    }
    const auto device=audio.getStatus();const double rate=device.sampleRate>0?device.sampleRate:48000;
    const int block=device.bufferSize>0?device.bufferSize:128;
    const juce::Component::SafePointer<MainComponent> safe(this);
    if(group==int(bank->groups.size())){
        for(const auto& effect:cachedEffectPlugins)if(effect.name=="Pro-R 2" && effect.manufacturerName.containsIgnoreCase("FabFilter")){
            stageFormats.createPluginInstanceAsync(effect,rate,block,[safe,bank,payload,ticket](auto fx,const juce::String& error){
                if(!safe || safe->stageRequest!=ticket || !safe->isActivated)return;
                if(!fx || !(bank->mix=fengyin::proR2MixParameter(*fx))){safe->sendStageResult(ticket,false,utf8("共享混响未就绪 ")+error);return;}
                bank->reverb=std::move(fx);auto& devices=safe->audio.getDeviceManager();
                if(!devices.getCurrentAudioDevice()){safe->sendStageResult(ticket,false,utf8("请先选择可用的声音输出"));return;}
                safe->midi.setPerformanceSink(nullptr);
                devices.removeAudioCallback(&safe->testSynth);
                safe->pluginHost.resetPerformance();safe->pluginHost.attachTo(devices);
                safe->lastStageGroup=-1;safe->stage.install(bank,int(payload["group"]),devices);
                safe->applyStageControls(payload);
                if(!safe->recordingPerformancePaused)safe->midi.setPerformanceSink(&safe->stage);
                safe->sendStageResult(ticket,true,{});
            });
            return;
        }
        sendStageResult(ticket,false,utf8("未找到共享混响 Pro-R 2，请安装并完成扫描"));return;
    }
   #if JUCE_WINDOWS
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory) && (memory.ullAvailPhys < 256ull*1024*1024 ||
                                         memory.ullAvailPageFile < 384ull*1024*1024)) {
        sendStageResult(ticket,false,utf8("内存不足，请减少音色组或辅助音色后重试"));return;
    }
   #endif
    auto& layer=*bank->groups[size_t(group)]->layers[size_t(slot)];auto& p=layer.preset;
    const bool kong=p.containerInstrument || p.pluginBrand=="kong";
    const auto& saved=kong?p.samplerState:p.instrumentState;
    if(kong && !saved.getSize()){sendStageResult(ticket,false,utf8("民乐音源状态不完整"));return;}
    auto advance=[safe,bank,group,slot,payload,ticket](bool ok,const juce::String& error){
        if(!safe || ticket!=safe->stageRequest)return;
        if(!ok){safe->sendStageResult(ticket,false,error);return;}
        auto& loaded=*bank->groups[size_t(group)];
        auto& host=loaded.layers[size_t(slot)]->host;
        if(slot==0){
            const int configured=int(payload["plan"]["groups"][group].getProperty("bendSemitones",0));
            if(configured>=1 && configured<=4)host.setBendRange(configured);
            loaded.bendSemitones=host.getBendRange();
        }else if(loaded.bendSemitones>0){
            host.setBendRange(loaded.bendSemitones);
        }
        int next=slot+1;int g=group;
        if(next==3 || !bank->groups[size_t(g)]->layers[size_t(next)]){next=0;++g;}
        juce::MessageManager::callAsync([safe,bank,g,next,payload,ticket]{if(safe)safe->buildStageLayer(bank,g,next,payload,ticket);});
    };
    auto advanceWithRange=[safe,bank,&layer,advance,ticket,slot](bool ok,const juce::String& message){
        if(!safe || ticket!=safe->stageRequest)return;
        if(!ok || !slot || layer.rangeKnown || layer.preset.pluginBrand=="sf2"){advance(ok,message);return;}
        const auto& bytes=layer.preset.pluginBrand=="kong"?layer.preset.samplerState:layer.preset.instrumentState;
        const auto cacheKey=layer.instrument.createIdentifierString()+layer.instrument.version+juce::SHA256(bytes).toHexString();
        if(auto i=safe->stageRangeCache.find(cacheKey);i!=safe->stageRangeCache.end()){
            layer.playable=i->second;layer.rangeKnown=layer.playable.any();advance(true,{});return;
        }
        safe->stageFormats.createPluginInstanceAsync(layer.instrument,48000,256,
            [safe,bank,&layer,advance,ticket,cacheKey,bytes](auto clone,const juce::String&){
                if(!safe || safe->stageRequest!=ticket)return;
                if(!clone){advance(true,{});return;}
                fengyin::StagePitchProbe::start(std::move(clone),bytes,[safe,ticket]{return safe && safe->stageRequest==ticket;},
                    [safe,bank,&layer,advance,cacheKey](auto notes){
                        layer.playable=notes;layer.rangeKnown=notes.any();
                        if(notes.any())safe->stageRangeCache[cacheKey]=notes;
                        advance(true,{});
                    });
            });
    };
    std::optional<fengyin::PluginHostEngine::Sf2LoadOptions> sf;
    if(p.pluginBrand=="sf2")sf.emplace(fengyin::PluginHostEngine::Sf2LoadOptions{p.effects,false,0.f});
    layer.host.loadAsync(layer.instrument,rate,block,saved,
        [safe,bank,&layer,advance=advanceWithRange,rate,block,ticket](bool ok,const juce::String& error){
            if(!safe || safe->stageRequest!=ticket)return;
            if(!ok){advance(false,error);return;}
            auto& p=layer.preset;auto& h=layer.host;
            if(p.djSource.enabled && !h.configureDjSource(p.djSource)){advance(false,utf8("无法恢复原方案的控制映射"));return;}
            h.setKongExpressionMode(p.pluginBrand=="kong");h.configureKongTechniqueProfile(p.pluginBrand=="kong"?p.instrumentKey:juce::String(),p.kongTechniques);
            h.configureKontaktControls(p.pluginBrand=="kontakt" && p.instrumentKey=="kontakt-kensa");
            if(!p.instrumentState.getSize() && !p.samplerState.getSize()){
                if(p.instrumentModelName.isNotEmpty())h.selectInstrumentModel(h.getInstrumentModelNames().indexOf(p.instrumentModelName));
                else if(p.instrumentModelIndex>=0)h.selectInstrumentModel(p.instrumentModelIndex);
                if(h.restoreToneParameters(p.toneParameters)!=p.toneParameters.size()){advance(false,utf8("无法恢复音色参数"));return;}
            }
            if(p.pluginBrand=="swam" && !p.djSource.enabled)h.applyStandardSwamExpressionCurve(false,p.swamBreathGrowl);
            auto s=fengyin::ToneStyleCatalog::find(p.instrumentKey,p.baseToneStyleId).settings;
            s.tone=p.eqTone;s.warmth=p.warmth;s.bass=p.bass;s.air=p.air;s.outputGain=p.outputGain;
            s.compressionThreshold=p.compressionThreshold;s.compressionRatio=p.compressionRatio;s.saturation=p.saturation;s.harshControl=p.harshControl;s.reverbMix=0;
            layer.output.setToneStyle(s);layer.output.setSourceEffectsBypassed(p.djSource.enabled);
            if(p.pluginBrand=="sf2"){advance(true,{});return;}
            h.configurePerformanceReverb(false);h.restoreEffectChain(p.effects,rate,block,advance);
        },layer.verifyMigration,p.djSource.enabled,sf);
}

