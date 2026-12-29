#include "MidiInputService.h"
#include "TechniqueSignal.h"
#include "SimpleTechniquePolicy.h"
#include <cmath>
#include <optional>
#if JUCE_WINDOWS
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#endif

namespace fengyin
{
namespace
{
#if JUCE_WINDOWS
// Use the physical USB parent rather than a name, vendor ID or list position.
juce::String physicalUsbParent(const juce::String& endpoint)
{
    if (!endpoint.startsWith("\\\\?\\") && !endpoint.startsWith("\\\\.\\")) return {};
    const auto devices = SetupDiCreateDeviceInfoList(nullptr, nullptr);
    if (devices == INVALID_HANDLE_VALUE) return {};
    struct DeviceList
    {
        HDEVINFO handle;
        ~DeviceList() { SetupDiDestroyDeviceInfoList(handle); }
    } list { devices };
    SP_DEVICE_INTERFACE_DATA interfaceData {};
    interfaceData.cbSize = sizeof(interfaceData);
    if (!SetupDiOpenDeviceInterfaceW(devices, endpoint.toWideCharPointer(), 0, &interfaceData)) return {};
    SP_DEVINFO_DATA deviceData {};
    deviceData.cbSize = sizeof(deviceData);
    // SetupAPI populates deviceData when called for the required buffer size.
    DWORD bytes = 0;
    SetupDiGetDeviceInterfaceDetailW(devices, &interfaceData, nullptr, 0, &bytes, &deviceData);
    if (bytes < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) || bytes > 65536) return {};
    juce::HeapBlock<std::byte> storage(bytes);
    auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(storage.getData());
    detail->cbSize = sizeof(*detail);
    if (!SetupDiGetDeviceInterfaceDetailW(devices, &interfaceData, detail, bytes, nullptr, &deviceData)) return {};
    auto node = deviceData.DevInst;
    for (int depth = 0; depth < 12; ++depth)
    {
        wchar_t value[MAX_DEVICE_ID_LEN] {};
        if (CM_Get_Device_IDW(node, value, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) break;
        const auto id = juce::String(value).toUpperCase();
        if (id.startsWith("USB\\VID_") && id.contains("&PID_") && !id.upToLastOccurrenceOf("\\", false, false).contains("&MI_"))
            return id;
        DEVINST parent {};
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) break;
        node = parent;
    }
    return {};
}
#endif

void replaceTechnique(juce::Array<TechniqueMapping>& mappings, const TechniqueMapping& replacement)
{
    for (int index = mappings.size(); --index >= 0;)
        if (mappings.getReference(index).technique == replacement.technique)
            mappings.remove(index);
    mappings.add(replacement);
}
}

MidiInputService::MidiInputService(bool persistSettings)
{
    activeOutputNotes.fill(-1);
    techniqueHardwareInput.fill(0.0f);
    techniqueBreathInput.fill(0.0f);
    TechniqueMapping defaultVibrato;
    defaultVibrato.technique=PerformanceTechnique::vibrato;
    defaultVibrato.mode=TechniqueControlMode::breath;
    defaultVibrato.strength=1.0f;
    techniqueMappings.add(defaultVibrato);
    if (!persistSettings) return;
    juce::PropertiesFile::Options options;
    options.applicationName = "FengYinMidi";
    options.filenameSuffix = ".settings";
    options.folderName = "FengYin";
    options.osxLibrarySubFolder = "Application Support";
    properties.setStorageParameters(options);
    if (auto* settingsFile = properties.getUserSettings()) {
        targetKey.store(PitchKey::normalise(settingsFile->getIntValue("performanceKeyV3", 0)));
        musicTempoMode.store(MusicTempoPolicy::valid(settingsFile->getIntValue("musicTempoV1",1)));
    }
    loadTechniqueMappings();
    updateEffectiveTranspose();
}

MidiInputService::~MidiInputService()
{
    disconnect();
}

std::vector<juce::MidiDeviceInfo> MidiInputService::getAvailableDevices() const
{
    const auto devices = juce::MidiInput::getAvailableDevices();
    std::vector<juce::MidiDeviceInfo> usable;
    for(const auto& d:devices)if(d.identifier!=excludedPedal)usable.push_back(d);
    return usable;
}

bool MidiInputService::connect(const juce::String& identifier)
{
    if(identifier==excludedPedal && identifier.isNotEmpty())return false;
    disconnect();
    failedPortIdentifier.clear(); portRecoveryAttempts = 0; nextPortRecoveryMs = 0;
    for (const auto& device : juce::MidiInput::getAvailableDevices())
    {
        if (device.identifier != identifier)
            continue;

        input = juce::MidiInput::openDevice(identifier, this);
       #if JUCE_WINDOWS
        if (input == nullptr)
        {
            // Do not substitute an unrelated keyboard or the reserved pedal.
            const auto parent = physicalUsbParent(identifier);
            if (parent.isNotEmpty())
                for (const auto& alternate : getAvailableDevices())
                {
                    if (alternate.identifier == identifier || physicalUsbParent(alternate.identifier) != parent) continue;
                    input = juce::MidiInput::openDevice(alternate.identifier, this);
                    if (input != nullptr) break;
                }
        }
       #endif
        if (input == nullptr) return false;
        prepareDevice(input->getName(), input->getIdentifier());
        if (auto* sink = performanceSink.load(std::memory_order_acquire))
            sink->resetPerformance();
        input->start(); // A fresh note must never precede the connection reset.
        savePreferences();
        return true;
    }
    return false;
}

void MidiInputService::prepareDevice(const juce::String& name, const juce::String& identifier)
{
    connectedName = name;
    connectedIdentifier = identifier;
    activeProfile = DeviceProfileMatcher::match(name.toStdString());
    const auto model = name.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789");
    ewiSolo.store(model.contains("ewisolo") || model.contains("akaisolo"), std::memory_order_relaxed);
    restoreBreathController();
    breathSensitivity.store(0, std::memory_order_relaxed);
    updateEffectiveTranspose();
    if (auto* settingsFile = properties.getUserSettings())
    {
        breathSensitivity.store(BreathSensitivity::valid(settingsFile->getIntValue(
            controllerSettingKey() + ".sensitivityV1", 0)), std::memory_order_relaxed);
        pitchSensitivity.store(static_cast<float>(settingsFile->getDoubleValue(controllerSettingKey() + ".pitch", 1.0)));
        const auto savedSensitivity = juce::jlimit(0, 2,
        settingsFile->getIntValue(controllerSettingKey() + ".growlSensitivity", 1));
        growlSensitivity.store(savedSensitivity, std::memory_order_relaxed);
        if (savedSensitivity == 0) intelligentTechniques.setGrowlThresholds(0.82f, 0.74f);
        else if (savedSensitivity == 2) intelligentTechniques.setGrowlThresholds(0.94f, 0.86f);
        else intelligentTechniques.setGrowlThresholds(0.89f, 0.80f);
    }
    loadTechniqueMappings();
    intelligentTechniques.reset();
    activeNoteCount = 0;
}

void MidiInputService::attachExternal(const juce::String& identifier, const juce::String& name)
{
    disconnect();
    prepareDevice(name, identifier);
    externalConnected = true;
    if(!identifier.startsWith("lan:")) savePreferences();
}

void MidiInputService::acceptExternalMessage(const juce::MidiMessage& message)
{
    // The BLE service serialises delivery and stops it before lifecycle changes.
    if (externalConnected) handleIncomingMidiMessage(nullptr, message);
}

void MidiInputService::disconnect()
{
    closeGuidedUsbPorts();
    if (input != nullptr)
        input->stop();
    input.reset();
    externalConnected = false;
    const juce::SpinLock::ScopedLockType incomingLock(incomingMessageLock);
    activeSensingSeen = false;
    lastMessageAtMs.store(-1);
    cancelTechniqueLearn();
    if (ewiSolo.exchange(false))
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        ewiSoloGlideGate.reset();
    }
    cancelBreathDetection();
    if (guidedBreathActive.exchange(false))
        guidedOutcome = "disconnected";
    trialNotesToRelease.reset();
    trialChannel = 0;
    ++connectionGeneration;
    {
        const juce::SpinLock::ScopedLockType lock(noteMapLock);
        if (auto* sink = performanceSink.load(std::memory_order_acquire))
            for (auto& outputNote : activeOutputNotes)
                if (outputNote >= 0) sink->noteOff(outputNote);
        activeOutputNotes.fill(-1);
        activeSourceChannels.fill(0);
    }
    if (auto* sink = performanceSink.load(std::memory_order_acquire))
        sink->resetPerformance();
    { const juce::SpinLock::ScopedLockType lock(breathFamilyLock); breathFamily.reset(getBreathController()); }
    connectedName.clear();
    connectedIdentifier.clear();
    activeProfile = DeviceProfileMatcher::match("");
    breathController.store(activeProfile.breathController, std::memory_order_relaxed);
    lastNote.store(-1, std::memory_order_relaxed);
    velocity.store(0.0f, std::memory_order_relaxed);
    breath.store(0.0f, std::memory_order_relaxed);
    breathSensitivity.store(0, std::memory_order_relaxed);
    pitchBend.store(0.0f, std::memory_order_relaxed);
    intelligentTechniques.reset();
    activeNoteCount = 0;
}

void MidiInputService::refreshAndConnectFirstAvailable()
{
    if (input != nullptr || externalConnected || automaticConnectionSuspended)
        return;
    const auto devices = getAvailableDevices();
    availableDeviceCache=devices;
    if (devices.empty()) return;
    if (auto* settingsFile = properties.getUserSettings())
    {
        const auto preferred = settingsFile->getValue("preferredDevice");
        for (const auto& device : devices)
            if (device.identifier == preferred && connect(preferred)) return;
    }
    connect(devices.front().identifier);
}

void MidiInputService::pollConnection()
{
    const auto devices = getAvailableDevices();
    availableDeviceCache=devices;
    // Refresh the selectable USB list even while BLE owns the active input.
    if (externalConnected) return;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (input != nullptr)
    {
        // An enumerated device can have a dead backend connection. This is an
        // explicit lifetime signal, never a timeout based on unchanged breath.
        if (! input->isFengYinConnectionAlive())
        {
            const auto id = connectedIdentifier;
            if (failedPortIdentifier != id) portRecoveryAttempts = 0;
            failedPortIdentifier = id;
            disconnect();
            juce::Logger::writeToLog("MIDI backend disconnected; releasing performance, retry=" + juce::String(portRecoveryAttempts));
        }
        else
        {
            if (lastMessageAtMs.load() >= 0 && now - lastMessageAtMs.load() < 1000)
                { failedPortIdentifier.clear(); portRecoveryAttempts = 0; }
        for (const auto& device : devices)
            if (device.identifier == connectedIdentifier)
                return;
        disconnect();
        }
    }

    if (automaticConnectionSuspended) return;
    if (failedPortIdentifier.isNotEmpty())
    {
        const auto id = failedPortIdentifier;
        const bool present = std::any_of(devices.begin(), devices.end(), [&](const auto& d) { return d.identifier == id; });
        if (! present) { failedPortIdentifier.clear(); portRecoveryAttempts = 0; }
        else
        {
            if (now < nextPortRecoveryMs || portRecoveryAttempts >= 3) return;
            const auto attempt = portRecoveryAttempts + 1;
            connect(id);
            failedPortIdentifier = id; portRecoveryAttempts = attempt;
            nextPortRecoveryMs = now + 1000.0 * attempt;
            return;
        }
    }
    const auto preferred = properties.getUserSettings() != nullptr
        ? properties.getUserSettings()->getValue("preferredDevice") : juce::String();
    if (preferred.isNotEmpty())
    {
        for (const auto& device : devices)
            if (device.identifier == preferred)
            {
                connect(preferred);
                return;
            }
    }
    // 上次使用的设备不在时仍应接入当前唯一/首个电吹管，避免换品牌后界面一直显示未连接。
    if (! devices.empty())
        connect(devices.front().identifier);
}

MidiSnapshot MidiInputService::getSnapshot() const noexcept
{
    const auto raw = breath.load(std::memory_order_relaxed);
    return {
        input != nullptr || externalConnected,
        lastNote.load(std::memory_order_relaxed),
        velocity.load(std::memory_order_relaxed),
        BreathSensitivity::apply(raw, getBreathSensitivity()),
        pitchBend.load(std::memory_order_relaxed),
        messageCount.load(std::memory_order_relaxed),
        raw,
        lastMessageAtMs.load() < 0 ? -1 : juce::jmax(0.0, juce::Time::getMillisecondCounterHiRes() - lastMessageAtMs.load()),
        noteOnCount.load(), noteOffCount.load(), controllerCount.load(), sensingTimeouts.load()
    };
}

juce::String MidiInputService::getConnectedDeviceName() const
{
    return connectedName;
}

juce::String MidiInputService::getConnectedDeviceIdentifier() const
{
    return connectedIdentifier;
}

bool MidiInputService::hasCompletedBreathMatch()
{
    return storedMatchedBreathController() >= 0;
}

int MidiInputService::storedMatchedBreathController()
{
    auto* settings = properties.getUserSettings();
    if (connectedIdentifier.isEmpty() || settings == nullptr) return -1;
    if (!settings->getBoolValue(controllerSettingKey() + ".matched", false)) return -1;
    const auto saved = settings->getValue(controllerSettingKey()).trim();
    const auto value = saved.getIntValue();
    return saved == juce::String(value) && value >= 0 && value <= 127 ? value : -1;
}

void MidiInputService::restoreBreathController()
{
    const auto saved = storedMatchedBreathController();
    if (saved < 0 && connectedIdentifier.isNotEmpty())
    {
        if (auto* settings = properties.getUserSettings())
        {
            // Older versions could save a provisional CC at connection even
            // when the match never completed. Keep the device's other settings.
            const auto key = controllerSettingKey();
            settings->removeValue(key);
            settings->removeValue(key + ".matched");
            settings->saveIfNeeded();
        }
    }
    updateBreathController(saved >= 0 ? saved : activeProfile.breathController);
}

DeviceProfile MidiInputService::getActiveProfile() const
{
    return activeProfile;
}

void MidiInputService::setBreathController(int controllerNumber)
{
    const auto value = juce::jlimit(0, 127, controllerNumber);
    updateBreathController(value);
    if (connectedIdentifier.isNotEmpty())
    {
        if (auto* settings = properties.getUserSettings())
        {
            const auto key = controllerSettingKey();
            settings->setValue(key, value);
            settings->setValue(key + ".matched", true);
        }
    }
    savePreferences();
}

void MidiInputService::updateBreathController(int controllerNumber) noexcept
{
    const auto previous = breathController.exchange(controllerNumber);
    { const juce::SpinLock::ScopedLockType lock(breathFamilyLock); breathFamily.reset(controllerNumber); }
    activeProfile.breathController = controllerNumber;
    if (isEwiSolo() && previous != controllerNumber)
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        const bool conflictsWithGlide = ewiSoloGlideGate.usesController(controllerNumber);
        if (conflictsWithGlide)
            if (auto* sink = performanceSink.load(std::memory_order_acquire))
                sink->techniqueChanged(targetForRole(PerformanceTechnique::mute), 0.0f);
        if (conflictsWithGlide || !ewiSoloGlideGate.isConfigured()) refreshEwiSoloGlideGate();
    }
}

juce::String MidiInputService::controllerSettingKey() const
{
    return "breathCC." + juce::String::toHexString(connectedIdentifier.hashCode64());
}

void MidiInputService::setBreathSensitivity(int strength, bool persist)
{
    // UI messages must be tied to the currently connected device. No global
    // fallback is saved for an unplugged controller or for a different pipe.
    if (connectedIdentifier.isEmpty()) return;
    strength = BreathSensitivity::valid(strength);
    {
        // Without serialization an in-flight CC computed with the old curve can
        // arrive after this update and leave a held note at the wrong expression.
        // Only bounded arithmetic/event delivery is protected, never settings IO.
        const juce::SpinLock::ScopedLockType lock(breathEventLock);
        breathSensitivity.store(strength, std::memory_order_relaxed);
        if (auto* sink = performanceSink.load(std::memory_order_acquire))
            sink->breathChanged(BreathSensitivity::apply(breath.load(std::memory_order_relaxed), strength),
                                juce::Time::getMillisecondCounterHiRes() * .001);
    }
    if (persist)
    {
        savePreferences();
        juce::Logger::writeToLog("Breath sensitivity saved: strength=" + juce::String(strength)
            + " inputCC=" + juce::String(getBreathController()));
    }
}

juce::String MidiInputService::techniqueSettingKey() const
{
    return "technique.roles.v2." + juce::String::toHexString(connectedIdentifier.hashCode64());
}

void MidiInputService::savePreferences()
{
    if (connectedIdentifier.isEmpty()) return;
    if (auto* settingsFile = properties.getUserSettings())
    {
        if (!connectedIdentifier.startsWith("lan:")) settingsFile->setValue("preferredDevice", connectedIdentifier);
        settingsFile->setValue(controllerSettingKey() + ".sensitivityV1", getBreathSensitivity());
        settingsFile->setValue(controllerSettingKey() + ".pitch", pitchSensitivity.load(std::memory_order_relaxed));
        settingsFile->setValue(controllerSettingKey() + ".growlSensitivity", growlSensitivity.load(std::memory_order_relaxed));
        settingsFile->setValue("performanceKeyV3", targetKey.load(std::memory_order_relaxed));
        settingsFile->saveIfNeeded();
    }
}

ExpressionSettings MidiInputService::getExpressionSettings() const
{
    return { 0.0f, 1.0f, 1.0f, pitchSensitivity.load(std::memory_order_relaxed) };
}

void MidiInputService::setExpressionSettings(ExpressionSettings settings)
{
    pitchSensitivity.store(juce::jlimit(0.25f, 2.0f, settings.pitchSensitivity), std::memory_order_relaxed);
    savePreferences();
}

void MidiInputService::setPerformanceSink(MidiPerformanceSink* sink) noexcept
{
    if (isEwiSolo())
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        refreshEwiSoloGlideGate();
        performanceSink.store(sink, std::memory_order_release);
        if (sink != nullptr) sink->resetPerformance();
        return;
    }
    performanceSink.store(sink, std::memory_order_release);
    if (sink != nullptr)
        sink->resetPerformance();
}

void MidiInputService::beginBreathDetection() noexcept
{
    const juce::SpinLock::ScopedLockType lock(detectorLock);
    controllerDetector.reset();
    mappedUsbBreathDetector.reset();
    breathMatchNotes.reset();
    breathMatchNoteChannel = 0;
    detectingBreath.store(true, std::memory_order_release);
}

void MidiInputService::cancelBreathDetection() noexcept
{
    const juce::SpinLock::ScopedLockType lock(detectorLock);
    detectingBreath.store(false, std::memory_order_release);
    controllerDetector.reset();
}

int MidiInputService::finishBreathDetection(bool markCompleted) noexcept
{
    const juce::SpinLock::ScopedLockType lock(detectorLock);
    const auto wasDetecting = detectingBreath.exchange(false, std::memory_order_acq_rel);
    // Only an explicit, still-active user match may replace the saved controller.
    // A cancelled/disconnected or background observation must never commit.
    if (!wasDetecting || !markCompleted)
    {
        controllerDetector.reset();
        return -1;
    }
    auto detected = controllerDetector.bestContinuousController();
    if (detected < 0 && !externalConnected)
        detected = mappedUsbBreathDetector.bestContinuousController(4);
    if (detected >= 0) setBreathController(detected);
    return detected;
}

void MidiInputService::beginGuidedBreathMatch()
{
    closeGuidedUsbPorts();
    {
        const juce::SpinLock::ScopedLockType incoming(incomingMessageLock);
        const juce::SpinLock::ScopedLockType detector(detectorLock);
        guidedBreathMatch = {};
        guidedDeviceName = connectedName;
        guidedTransport = externalConnected ? "BLE" : "USB";
        guidedOutcome = "waiting";
        guidedResultController = -1;
        guidedBreathActive.store(true, std::memory_order_release);
    }
    openGuidedUsbPorts();
}

void MidiInputService::openGuidedUsbPorts()
{
   #if JUCE_WINDOWS
    if (!input || externalConnected) return;
    const auto parent = physicalUsbParent(connectedIdentifier);
    if (parent.isEmpty()) return;
    for (const auto& device : getAvailableDevices())
    {
        if (device.identifier == connectedIdentifier || physicalUsbParent(device.identifier) != parent) continue;
        if (auto candidate = juce::MidiInput::openDevice(device.identifier, this))
        {
            auto* port = candidate.get();
            {
                const juce::SpinLock::ScopedLockType incoming(incomingMessageLock);
                guidedUsbPorts.push_back({std::move(candidate), {}});
            }
            port->start();
            juce::Logger::writeToLog("MIDI guided match also listening on " + device.name);
        }
    }
   #endif
}

void MidiInputService::closeGuidedUsbPorts()
{
    std::vector<GuidedUsbPort> ports;
    {
        const juce::SpinLock::ScopedLockType incoming(incomingMessageLock);
        ports.swap(guidedUsbPorts);
    }
    for (auto& port : ports) if (port.port) port.port->stop();
}

void MidiInputService::releaseGuidedTrial() noexcept
{
    trialNotesToRelease = guidedBreathMatch.notes;
    trialChannel = guidedBreathMatch.phraseChannel;
    clearStalledPerformance();
}

void MidiInputService::stopGuidedBreathMatch()
{
    closeGuidedUsbPorts();
    const juce::SpinLock::ScopedLockType incoming(incomingMessageLock);
    if (!guidedBreathActive.exchange(false)) return;
    releaseGuidedTrial();
    guidedOutcome = "cancelled";
}

GuidedBreathMatch::Result MidiInputService::pollGuidedBreathMatch(double now)
{
    GuidedBreathMatch::Result result;
    std::unique_ptr<juce::MidiInput> previousPort;
    {
        const juce::SpinLock::ScopedTryLockType incoming(incomingMessageLock);
        if (!incoming.isLocked() || !guidedBreathActive.load()) return {};
        result = guidedBreathMatch.result(now, getBreathController(), !externalConnected);
        // Compare the whole physical device before moving any port. Keep
        // the active endpoint on ties and never mix notes across endpoints.
        GuidedUsbPort* winner = nullptr;
        for (auto& candidate : guidedUsbPorts)
        {
            const auto match = candidate.evidence.result(now, 2, true);
            if (match.rank > result.rank)
            {
                result = match;
                winner = &candidate;
            }
            else if (result.phase == GuidedBreathMatch::Phase::waiting
                     && match.phase == GuidedBreathMatch::Phase::listening)
                result = match;
        }
        if (winner)
        {
            previousPort = std::move(input);
            input = std::move(winner->port);
            prepareDevice(input->getName(), input->getIdentifier());
            guidedDeviceName = connectedName;
            guidedBreathMatch = std::move(winner->evidence);
        }
        if (result.phase == GuidedBreathMatch::Phase::matched)
        {
            guidedBreathActive.store(false, std::memory_order_release);
            releaseGuidedTrial();
        }
    }
    if (result.phase == GuidedBreathMatch::Phase::matched)
    {
        if (previousPort) previousPort->stop();
        closeGuidedUsbPorts();
        setBreathController(result.controller);
        guidedResultController = result.controller;
        guidedOutcome = "matched";
    }
    else if (result.phase == GuidedBreathMatch::Phase::ambiguous) guidedOutcome = "ambiguous";
    else if (result.phase == GuidedBreathMatch::Phase::listening) guidedOutcome = "listening";
    return result;
}

void MidiInputService::observeGuidedBreathMatch(GuidedBreathMatch& evidence, const juce::MidiMessage& message, bool mapped, double now)
{
    using Event = GuidedBreathMatch::Event;
    const auto channel = message.getChannel();
    if (message.isController() && !message.isAllSoundOff() && !message.isAllNotesOff())
        evidence.observe(Event::controller, channel, message.getControllerNumber(), message.getControllerValue(), mapped, now);
    else if (message.isNoteOn() || message.isNoteOff())
        evidence.observe(message.isNoteOn() ? Event::noteOn : Event::noteOff, channel,
                                 message.getNoteNumber(), message.getVelocity(), false, now);
    else if (message.isChannelPressure() || message.isAftertouch())
        evidence.observe(Event::pressure, channel, 0, message.isChannelPressure()
                                  ? message.getChannelPressureValue() : message.getAfterTouchValue(), false, now);
    else if (message.isPitchWheel())
        evidence.observe(Event::bend, channel, 0, message.getPitchWheelValue(), false, now);
    else if (message.isAllSoundOff() || message.isAllNotesOff())
        evidence.observe(Event::reset, channel, 0, 0, false, now);
}

juce::String MidiInputService::breathMatchReport()
{
    GuidedBreathMatch::History history;
    {
        const juce::SpinLock::ScopedLockType incoming(incomingMessageLock);
        history = guidedBreathMatch.history;
    }
    const auto snapshot = getSnapshot();
    juce::String report;
    report << "FengYin " << FENGYIN_RELEASE_VERSION << " MIDI breath diagnostic v1\n"
           << "Connected: " << (snapshot.deviceConnected ? "yes" : "no") << "\n"
           << "Active device: " << connectedName.replaceCharacters("\r\n", "  ") << "\n"
           << "Trial device: " << guidedDeviceName.replaceCharacters("\r\n", "  ") << " " << guidedTransport << "\n"
           << "Result: " << guidedOutcome << ", matched CC: " << guidedResultController
           << ", current CC: " << getBreathController() << "\n"
           << "Received totals: note-on=" << juce::String(static_cast<juce::int64>(noteOnCount.load()))
           << ", note-off=" << juce::String(static_cast<juce::int64>(noteOffCount.load()))
           << ", CC=" << juce::String(static_cast<juce::int64>(controllerCount.load())) << "\n"
           << "Trial packets: " << juce::String(history.total) << "\n"
           << "ms,channel,type,controller,value,assigned_technique\n";
    const auto first = history.total > history.packets.size() ? history.total - history.packets.size() : 0;
    constexpr const char* types[] { "note-on", "note-off", "cc", "pressure", "bend", "reset" };
    for (auto i = first; i < history.total; ++i)
    {
        const auto& packet = history.packets[i % history.packets.size()];
        report << packet.ms << "," << packet.channel << "," << types[static_cast<int>(packet.type)]
               << "," << packet.controller << "," << packet.value << "," << int(packet.mapped) << "\n";
    }
    return report;
}

void MidiInputService::setMusicTempoMode(int mode)
{
    musicTempoMode.store(MusicTempoPolicy::valid(mode));
    if(auto* settings=properties.getUserSettings()) {settings->setValue("musicTempoV1",musicTempoMode.load());settings->saveIfNeeded();}
}

void MidiInputService::setTargetKey(int pitchClass)
{
    targetKey.store(PitchKey::normalise(pitchClass), std::memory_order_relaxed);
    updateEffectiveTranspose();
    if (auto* settingsFile = properties.getUserSettings())
    {
        settingsFile->setValue("performanceKeyV3", targetKey.load(std::memory_order_relaxed));
        settingsFile->saveIfNeeded();
    }
}

void MidiInputService::setTransposeSemitones(int semitones)
{
    setTargetKey(semitones);
}

void MidiInputService::updateEffectiveTranspose()
{
    // Offset applies to future Note On only. Keep the original note-off map
    // intact so held notes end at their original pitch, without a forced cut.
    transposeSemitones.store(PitchKey::transposeFromTo(0, targetKey.load(std::memory_order_relaxed)), std::memory_order_relaxed);
}

void MidiInputService::setGrowlSensitivity(int level)
{
    const auto safeLevel = juce::jlimit(0, 2, level);
    growlSensitivity.store(safeLevel, std::memory_order_relaxed);
    if (safeLevel == 0) intelligentTechniques.setGrowlThresholds(0.82f, 0.74f);
    else if (safeLevel == 2) intelligentTechniques.setGrowlThresholds(0.94f, 0.86f);
    else intelligentTechniques.setGrowlThresholds(0.89f, 0.80f);
    savePreferences();
}

void MidiInputService::setTechniquePreference(PerformanceTechnique role, TechniqueControlMode mode, float strength)
{
    if (connectedIdentifier.isEmpty()) return;
    auto mappings = getTechniqueMappings();
    auto* mapping = std::find_if(mappings.begin(), mappings.end(), [role](const auto& item){ return item.technique == role; });
    if (mapping == mappings.end())
    {
        TechniqueMapping newMapping;
        newMapping.technique = role;
        mappings.add(newMapping);
        mapping = &mappings.getReference(mappings.size() - 1);
    }
    mapping->mode = mode;
    mapping->strength = std::isfinite(strength) ? juce::jlimit(0.0f, 1.0f, strength) : 0.5f;
    setTechniqueMappings(mappings);
}

void MidiInputService::setTechniqueBinding(const TechniqueMapping& mapping)
{
    if (connectedIdentifier.isEmpty()) return;
    auto mappings = getTechniqueMappings();
    replaceTechnique(mappings, mapping);
    setTechniqueMappings(mappings);
}

void MidiInputService::setTechniqueMappings(const juce::Array<TechniqueMapping>& mappings)
{
    const auto previous = getTechniqueMappings();
    const bool ewiSoloConnected = isEwiSolo();
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        if (ewiSoloConnected)
            if (auto* sink = performanceSink.load(std::memory_order_acquire))
                for (const auto& mapping : previous)
                    if (mapping.technique == PerformanceTechnique::mute)
                        sink->techniqueChanged(targetForRole(mapping.technique), 0.0f);
        techniqueMappings.clear();
        for (auto mapping : mappings)
        {
            if (mapping.sourceType == TechniqueSourceType::pitchWheel)
            {
                pitchMappingRemap.store(true);
                mapping.sourceType = TechniqueSourceType::none;
                mapping.sourceNumber = -1;
                mapping.mode = TechniqueControlMode::off;
            }
            techniqueMappings.add(mapping);
        }
        refreshTechniqueNoteMasks();
        if (ewiSoloConnected) refreshEwiSoloGlideGate();
        techniquePreviousInput.fill(0.0f);
        techniqueToggleState.fill(false);
        techniqueHardwareInput.fill(0.0f);
        techniqueBreathInput.fill(0.0f);
    }
    if (auto* sink = performanceSink.load(std::memory_order_acquire))
        for (const auto& mapping : previous)
            if (!ewiSoloConnected || mapping.technique != PerformanceTechnique::mute)
                sink->techniqueChanged(targetForRole(mapping.technique), 0.0f);
    saveTechniqueMappings();
}

void MidiInputService::refreshEwiSoloGlideGate() noexcept
{
    EwiSoloGlideCalibration calibration;
    if (simpleRoleSupported(techniqueContext.toRawUTF8(), PerformanceTechnique::mute))
        for (const auto& mapping : techniqueMappings)
            if (mapping.technique == PerformanceTechnique::mute && mapping.mode == TechniqueControlMode::hardware
                && mapping.sourceType == TechniqueSourceType::controller && !mapping.toggle
                && mapping.sourceNumber != getBreathController())
            {
                calibration = {mapping.sourceNumber, mapping.ewiSoloGlidePressed, mapping.ewiSoloGlideReleased};
                break;
            }
    ewiSoloGlideGate.reset(calibration);
}

void MidiInputService::dispatchEwiSoloGlideState() noexcept
{
    const auto state = ewiSoloGlideGate.consume();
    if (state >= 0)
        if (auto* sink = performanceSink.load(std::memory_order_acquire))
            sink->techniqueChanged(targetForRole(PerformanceTechnique::mute), static_cast<float>(state) / 127.0f);
}

void MidiInputService::refreshTechniqueNoteMasks() noexcept
{
    uint64_t masks[2] {};
    for (const auto& mapping : techniqueMappings)
        if (mapping.sourceType == TechniqueSourceType::note && mapping.sourceNumber >= 0 && mapping.sourceNumber < 128)
            masks[mapping.sourceNumber / 64] |= uint64_t(1) << (mapping.sourceNumber % 64);
    for (size_t i=0;i<2;++i) techniqueNoteMasks[i].store(masks[i], std::memory_order_release);
}

juce::Array<TechniqueMapping> MidiInputService::getTechniqueMappings() const
{
    const juce::SpinLock::ScopedLockType lock(techniqueLock);
    return techniqueMappings;
}

void MidiInputService::setTechniqueContext(const juce::String& instrumentFamily)
{
    const auto next = instrumentFamily.isNotEmpty() ? instrumentFamily : juce::String("other");
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        if (auto* sink=performanceSink.load(std::memory_order_acquire))
            for (const auto& mapping:techniqueMappings)
                if (simpleRoleSupported(techniqueContext.toRawUTF8(),mapping.technique)
                    || (mapping.technique == PerformanceTechnique::vibrato && sink->hasVibratoRoute()))
                    sink->techniqueChanged(targetForRole(mapping.technique),0.0f);
        techniqueContext = next;
        if (isEwiSolo()) refreshEwiSoloGlideGate();
    }
    if (next.startsWith("kong-")) onsetTrace.begin();
}

PerformanceTechnique MidiInputService::targetForRole(PerformanceTechnique role) const noexcept
{
    if (role == PerformanceTechnique::mute) return simpleOther(techniqueContext.toRawUTF8());
    if (role == PerformanceTechnique::vibrato) return PerformanceTechnique::vibrato;
    if (role == PerformanceTechnique::portamento) return PerformanceTechnique::portamento;
    if (role == PerformanceTechnique::growl)
    {
        if (techniqueContext == "kong-suona" || techniqueContext == "kong-dizi"
            || techniqueContext == "kong-sheng") return PerformanceTechnique::flutter;
        if (techniqueContext == "kong-guzheng" || techniqueContext == "kong-liuqin"
            || techniqueContext == "kong-pipa" || techniqueContext == "kong-sanxian")
            return PerformanceTechnique::tremolo;
        if (techniqueContext == "woodwind") return PerformanceTechnique::flutter;
        if (techniqueContext == "strings") return PerformanceTechnique::tremolo;
        return PerformanceTechnique::growl;
    }
    if (role == PerformanceTechnique::mute)
    {
        if (techniqueContext == "kong-dizi") return PerformanceTechnique::tremolo;
        if (techniqueContext == "kong-matouqin") return PerformanceTechnique::pizzicato;
        if (techniqueContext == "strings") return PerformanceTechnique::pizzicato;
        if (techniqueContext == "woodwind" || techniqueContext == "saxophone")
            return PerformanceTechnique::alternateFingering;
        return PerformanceTechnique::mute;
    }
    return role;
}

void MidiInputService::saveTechniqueMappings()
{
    if (connectedIdentifier.isEmpty() || properties.getUserSettings() == nullptr)
        return;
    juce::String serialised;
    for (const auto& mapping : getTechniqueMappings())
    {
        if (serialised.isNotEmpty()) serialised += ";";
        serialised += juce::String(static_cast<int>(mapping.technique)) + ","
                   + juce::String(static_cast<int>(mapping.sourceType)) + ","
                   + juce::String(mapping.sourceNumber) + ","
                   + juce::String(mapping.toggle ? 1 : 0) + ","
                   + juce::String(static_cast<int>(mapping.mode)) + ","
                   + juce::String(mapping.strength, 4);
        if (isEwiSolo() && mapping.technique == PerformanceTechnique::mute
            && mapping.sourceType == TechniqueSourceType::controller
            && mapping.ewiSoloGlidePressed >= 0 && mapping.ewiSoloGlideReleased >= 0)
            serialised += "," + juce::String(mapping.ewiSoloGlidePressed) + "," + juce::String(mapping.ewiSoloGlideReleased);
    }
    properties.getUserSettings()->setValue(techniqueSettingKey(), serialised);
    properties.getUserSettings()->saveIfNeeded();
}

void MidiInputService::loadTechniqueMappings()
{
    pitchMappingRemap.store(false);
    juce::Array<TechniqueMapping> loaded;
    if (connectedIdentifier.isNotEmpty() && properties.getUserSettings() != nullptr)
    {
        juce::StringArray entries;
        // A product name is shared by multiple instruments. Restore the exact input's settings.
        entries.addTokens(properties.getUserSettings()->getValue(techniqueSettingKey()), ";", "");
        for (const auto& entry : entries)
        {
            juce::StringArray fields;
            fields.addTokens(entry, ",", "");
            if (fields.size() != 4 && fields.size() != 6 && !(isEwiSolo() && fields.size() == 8)) continue;
            TechniqueMapping mapping;
            mapping.technique = static_cast<PerformanceTechnique>(juce::jlimit(0, static_cast<int>(PerformanceTechnique::count) - 1, fields[0].getIntValue()));
            mapping.sourceType = static_cast<TechniqueSourceType>(juce::jlimit(0, static_cast<int>(TechniqueSourceType::note), fields[1].getIntValue()));
            mapping.sourceNumber = fields[2].getIntValue();
            mapping.toggle = fields[3].getIntValue() != 0;
            if (fields.size() >= 6)
            {
                mapping.mode = static_cast<TechniqueControlMode>(juce::jlimit(0, static_cast<int>(TechniqueControlMode::off), fields[4].getIntValue()));
                mapping.strength = juce::jlimit(0.0f, 1.0f, fields[5].getFloatValue());
            }
            else
                mapping.mode = TechniqueControlMode::hardware;
            if (fields.size() == 8 && mapping.technique == PerformanceTechnique::mute
                && mapping.sourceType == TechniqueSourceType::controller)
            {
                const EwiSoloGlideCalibration calibration {mapping.sourceNumber, fields[6].getIntValue(), fields[7].getIntValue()};
                if (calibration.valid())
                {
                    mapping.ewiSoloGlidePressed = calibration.pressed;
                    mapping.ewiSoloGlideReleased = calibration.released;
                }
            }
            if (mapping.sourceType == TechniqueSourceType::pitchWheel)
            {
                pitchMappingRemap.store(true);
                mapping.sourceType = TechniqueSourceType::none;
                mapping.sourceNumber = -1;
                mapping.mode = TechniqueControlMode::off;
                juce::Logger::writeToLog("Pitch Bend technique mapping disabled: remap to CC, pressure or button");
            }
            loaded.add(mapping);
        }
    }
    if(std::none_of(loaded.begin(),loaded.end(),[](const auto& mapping){return mapping.technique==PerformanceTechnique::vibrato;})) {
        TechniqueMapping mapping;
        mapping.technique=PerformanceTechnique::vibrato;
        mapping.mode=TechniqueControlMode::breath;
        mapping.strength=1.0f;
        loaded.add(mapping);
    }
    {
        const juce::SpinLock::ScopedLockType lock(techniqueLock);
        techniqueMappings = loaded;
        refreshTechniqueNoteMasks();
        if (isEwiSolo()) refreshEwiSoloGlideGate();
        techniquePreviousInput.fill(0.0f);
        techniqueToggleState.fill(false);
        techniqueHardwareInput.fill(0.0f);
        techniqueBreathInput.fill(0.0f);
    }
    if (pitchMappingRemap.load())
        saveTechniqueMappings();
    if (auto* sink = performanceSink.load(std::memory_order_acquire))
        for (const auto& mapping : loaded)
            if (mapping.mode != TechniqueControlMode::off)
                sink->techniqueChanged(targetForRole(mapping.technique), 0.0f);
}

void MidiInputService::beginTechniqueLearn(PerformanceTechnique technique) noexcept
{
    std::optional<juce::SpinLock::ScopedLockType> lock;
    if (isEwiSolo())
    {
        lock.emplace(ewiSoloLearnLock);
        ewiSoloGlideLearning = {};
        if (technique == PerformanceTechnique::mute)
        {
            const juce::SpinLock::ScopedLockType mappingLock(techniqueLock);
            if (simpleRoleSupported(techniqueContext.toRawUTF8(), technique))
                if (auto* sink = performanceSink.load(std::memory_order_acquire))
                    sink->techniqueChanged(targetForRole(technique), 0.0f);
            refreshEwiSoloGlideGate();
        }
    }
    learnedSourceReady.store(false, std::memory_order_relaxed);
    learnedSourceNumber.store(-1, std::memory_order_relaxed);
    learningTechniqueId.store(static_cast<int>(technique), std::memory_order_relaxed);
    learningTechnique.store(true, std::memory_order_release);
}

void MidiInputService::cancelTechniqueLearn() noexcept
{
    std::optional<juce::SpinLock::ScopedLockType> lock;
    if (isEwiSolo()) lock.emplace(ewiSoloLearnLock);
    learningTechnique.store(false, std::memory_order_release);
    learnedSourceReady.store(false, std::memory_order_relaxed);
}

TechniqueLearnResult MidiInputService::consumeTechniqueLearnResult() noexcept
{
    if (isEwiSolo() && learningTechniqueId.load(std::memory_order_relaxed) == static_cast<int>(PerformanceTechnique::mute))
    {
        const juce::SpinLock::ScopedLockType lock(ewiSoloLearnLock);
        if (learningTechnique.load(std::memory_order_acquire))
        {
            const auto calibration = ewiSoloGlideLearning.result(juce::Time::getMillisecondCounterHiRes());
            if (calibration.valid())
            {
                learningTechnique.store(false, std::memory_order_release);
                TechniqueLearnResult result;
                result.ready = true;
                result.mapping.technique = PerformanceTechnique::mute;
                result.mapping.sourceType = TechniqueSourceType::controller;
                result.mapping.sourceNumber = calibration.controller;
                result.mapping.ewiSoloGlidePressed = calibration.pressed;
                result.mapping.ewiSoloGlideReleased = calibration.released;
                return result;
            }
        }
    }
    if (learnedSourceReady.load(std::memory_order_acquire)
        && learnedSourceType.load() == static_cast<int>(TechniqueSourceType::controller))
    {
        const auto now = juce::Time::getMillisecondCounterHiRes() * .001;
        if (now - learnedSourceAt.load() < .025) return {};
        if (isBreathFamily(learnedSourceChannel.load(), learnedSourceNumber.load(), now))
        {
            learnedSourceReady.store(false); learningTechnique.store(true); return {};
        }
    }
    if (! learnedSourceReady.exchange(false, std::memory_order_acq_rel))
        return {};
    TechniqueLearnResult result;
    result.ready = true;
    result.mapping.technique = static_cast<PerformanceTechnique>(learningTechniqueId.load(std::memory_order_relaxed));
    result.mapping.sourceType = static_cast<TechniqueSourceType>(learnedSourceType.load(std::memory_order_relaxed));
    result.mapping.sourceNumber = learnedSourceNumber.load(std::memory_order_relaxed);
    return result;
}

float MidiInputService::techniqueMessageValue(const juce::MidiMessage& message) noexcept
{
    if (message.isController()) return static_cast<float>(message.getControllerValue()) / 127.0f;
    if (message.isChannelPressure()) return static_cast<float>(message.getChannelPressureValue()) / 127.0f;
    if (message.isPitchWheel()) return techniquePitchAmount(message.getPitchWheelValue());
    if (message.isNoteOn()) return message.getFloatVelocity();
    if (message.isNoteOff()) return 0.0f;
    return 0.0f;
}

bool MidiInputService::isBreathFamily(int channel, int cc, double now) noexcept
{
    const juce::SpinLock::ScopedLockType lock(breathFamilyLock);
    return breathFamily.probableBreath(channel, cc, now);
}

bool MidiInputService::handleTechniqueMessage(const juce::MidiMessage& message, MidiPerformanceSink* sink,
                                             bool& mappedContinuousController)
{
    if (message.isPitchWheel()) return false; // Reserved for pitch, even during learning or lock contention.
    TechniqueSourceType sourceType = TechniqueSourceType::none;
    int sourceNumber = -1;
    if (message.isController())
    {
        sourceType = TechniqueSourceType::controller;
        sourceNumber = message.getControllerNumber();
    }
    else if (message.isChannelPressure()) sourceType = TechniqueSourceType::channelPressure;
    else if (message.isPitchWheel()) sourceType = TechniqueSourceType::pitchWheel;
    else if (message.isNoteOnOrOff())
    {
        sourceType = TechniqueSourceType::note;
        sourceNumber = message.getNoteNumber();
    }

    if (sourceType == TechniqueSourceType::none)
        return false;

    bool capturedByLearn = false;
    const auto inputValue = techniqueMessageValue(message);
    // Globally learned technique notes remain reserved even when a role is
    // unsupported/disabled/automatic. Otherwise they become audible notes.
    const bool reservedNote = sourceType == TechniqueSourceType::note
        && (techniqueNoteMasks[static_cast<size_t>(sourceNumber / 64)].load(std::memory_order_acquire)
            & (uint64_t(1) << (sourceNumber % 64))) != 0;
    const auto ordinaryPlayedNote = sourceType == TechniqueSourceType::note
        && breath.load(std::memory_order_relaxed) > 0.03f;
    const auto meaningfulContinuousSignal = sourceType == TechniqueSourceType::pitchWheel
        ? inputValue > 0.36f : inputValue > 0.55f;
    const auto validLearningSignal = sourceType == TechniqueSourceType::note
        ? message.isNoteOn() && ! ordinaryPlayedNote : meaningfulContinuousSignal;
    const bool nonBreathController = sourceType == TechniqueSourceType::controller && !isBreathFamily(message.getChannel(), sourceNumber, juce::Time::getMillisecondCounterHiRes() * .001);
    const bool ewiSoloConnected = isEwiSolo();
    bool learningGlideMessage = false;
    bool waitingForGlideRelease = false;
    if (ewiSoloConnected && learningTechnique.load(std::memory_order_acquire)
        && learningTechniqueId.load(std::memory_order_relaxed) == static_cast<int>(PerformanceTechnique::mute))
    {
        const juce::SpinLock::ScopedLockType lock(ewiSoloLearnLock);
        if (learningTechnique.load(std::memory_order_relaxed)
            && learningTechniqueId.load(std::memory_order_relaxed) == static_cast<int>(PerformanceTechnique::mute))
        {
            learningGlideMessage = nonBreathController && ewiSoloGlideLearning.observe(message.getChannel(),
                sourceNumber, message.getControllerValue(), juce::Time::getMillisecondCounterHiRes());
            waitingForGlideRelease = learningGlideMessage || ewiSoloGlideLearning.started();
        }
    }
    if (learningTechnique.load(std::memory_order_acquire) && !waitingForGlideRelease && validLearningSignal
        && (sourceType != TechniqueSourceType::controller || nonBreathController))
    {
        learnedSourceType.store(static_cast<int>(sourceType), std::memory_order_relaxed);
        learnedSourceNumber.store(sourceNumber, std::memory_order_relaxed);
        learnedSourceChannel.store(message.getChannel(), std::memory_order_relaxed);
        learnedSourceAt.store(juce::Time::getMillisecondCounterHiRes() * .001, std::memory_order_relaxed);
        learningTechnique.store(false, std::memory_order_release);
        learnedSourceReady.store(true, std::memory_order_release);
        capturedByLearn = true;
    }

    const bool glideMessage = ewiSoloConnected && nonBreathController && !learningGlideMessage
        && ewiSoloGlideGate.observe(sourceNumber, message.getControllerValue());
    bool consumedMessage = glideMessage || learningGlideMessage;
    const juce::SpinLock::ScopedTryLockType lock(techniqueLock);
    if (! lock.isLocked())
    {
        // Never let a potentially mapped wheel escape as an audible pitch bend
        // merely because the UI is updating its mapping. Notes still pass.
        return consumedMessage || capturedByLearn || reservedNote;
    }
    if (ewiSoloConnected) dispatchEwiSoloGlideState();
    for (const auto& mapping : techniqueMappings)
    {
        if (mapping.mode != TechniqueControlMode::hardware) continue;
        const bool routedVibrato = mapping.technique == PerformanceTechnique::vibrato && sink && sink->hasVibratoRoute();
        if (!routedVibrato && !simpleRoleSupported(techniqueContext.toRawUTF8(), mapping.technique)) continue;
        if (mapping.sourceType != sourceType || (sourceType == TechniqueSourceType::controller && mapping.sourceNumber != sourceNumber)
            || (sourceType == TechniqueSourceType::note && mapping.sourceNumber != sourceNumber))
            continue;
        if (ewiSoloConnected && sourceType == TechniqueSourceType::controller
            && mapping.technique == PerformanceTechnique::mute
            && (!nonBreathController || learningGlideMessage || ewiSoloGlideGate.usesController(sourceNumber)))
            continue;
        const auto index = static_cast<size_t>(mapping.technique);
        if (sourceType == TechniqueSourceType::controller && !nonBreathController)
        {
            // A legacy false match must not continuously retrigger a technique.
            techniqueHardwareInput[index] = 0; techniquePreviousInput[index] = 0;
            techniqueToggleState[index] = false;
            if (sink) sink->techniqueChanged(targetForRole(mapping.technique), 0);
            continue;
        }
        auto outputValue = inputValue;
        if (mapping.toggle)
        {
            if (inputValue > 0.5f && techniquePreviousInput[index] <= 0.5f)
                techniqueToggleState[index] = ! techniqueToggleState[index];
            outputValue = techniqueToggleState[index] ? 1.0f : 0.0f;
        }
        techniquePreviousInput[index] = inputValue;
        techniqueHardwareInput[index] = outputValue;
        if (sink != nullptr && mapping.mode != TechniqueControlMode::off && mapping.mode != TechniqueControlMode::breath)
        {
            const auto scaled = outputValue;
            sink->techniqueChanged(targetForRole(mapping.technique),
                mapping.mode == TechniqueControlMode::hybrid ? scaled * techniqueBreathInput[index] : scaled);
        }
        consumedMessage = true;
        mappedContinuousController |= sourceType == TechniqueSourceType::controller && !mapping.toggle;
    }
    return consumedMessage || capturedByLearn || reservedNote;
}

void MidiInputService::observeBreathMatch(const juce::MidiMessage& message, bool consumed,
                                        bool knownBreath, bool mappedContinuousController)
{
    const juce::SpinLock::ScopedTryLockType lock(detectorLock);
    if (!lock.isLocked() || !detectingBreath.load(std::memory_order_acquire)) return;
    if (message.isController() && (!consumed || knownBreath))
        controllerDetector.observe(message.getControllerNumber(), message.getControllerValue(), message.getChannel());

    // Only recover an intercepted USB CC during an explicit breath match.
    // A held note on the same channel and four distinct values reject switches
    // and idle gestures. The ordinary detector always gets first choice.
    if (externalConnected || (consumed && !mappedContinuousController)) return;
    if (!consumed && message.isNoteOn() && breathMatchNoteChannel == 0)
        breathMatchNoteChannel = message.getChannel();
    if (message.getChannel() != breathMatchNoteChannel) return;
    if (message.isAllNotesOff() || message.isAllSoundOff())
        breathMatchNotes.reset();
    else if (!consumed && (message.isNoteOn() || message.isNoteOff()))
        breathMatchNotes.set(static_cast<std::size_t>(message.getNoteNumber()), message.isNoteOn());
    else if (mappedContinuousController && !knownBreath && breathMatchNotes.any())
    {
        const auto cc = message.getControllerNumber();
        if (cc != 0 && cc != 32 && cc < 120)
            mappedUsbBreathDetector.observe(cc, message.getControllerValue(), message.getChannel());
    }
}

void MidiInputService::updateBreathDrivenTechniques(float mappedBreath, MidiPerformanceSink* sink, double)
{
    if (sink == nullptr) return;
    const juce::SpinLock::ScopedTryLockType lock(techniqueLock);
    if (! lock.isLocked()) return;
    for (const auto& mapping : techniqueMappings)
    {
        if (!simpleRoleSupported(techniqueContext.toRawUTF8(), mapping.technique)) continue;
        if (mapping.technique != PerformanceTechnique::growl) continue;
        if (mapping.mode == TechniqueControlMode::off || mapping.mode == TechniqueControlMode::hardware)
            continue;
        if (! IntelligentTechniqueProcessor::canUseBreath(mapping.technique)) continue;
        const auto index = static_cast<size_t>(mapping.technique);
        const auto value = juce::jlimit(0.0f, 1.0f, mappedBreath);
        techniqueBreathInput[index] = value;
        sink->techniqueChanged(targetForRole(mapping.technique),
            mapping.mode == TechniqueControlMode::hybrid ? value * techniqueHardwareInput[index] : value);
    }
}

void MidiInputService::releaseChannelNotes(int channel, bool immediately, double timestampSeconds)
{
    auto* sink = performanceSink.load(std::memory_order_acquire);
    int remaining = -1, count = 0;
    {
        const juce::SpinLock::ScopedLockType lock(noteMapLock);
        const auto mask = uint16_t(1u << (channel - 1));
        for (size_t i = 0; i < activeOutputNotes.size(); ++i)
        {
            if ((activeSourceChannels[i] & mask) != 0)
            {
                activeSourceChannels[i] &= uint16_t(~mask);
                if (activeSourceChannels[i] == 0 && activeOutputNotes[i] >= 0)
                {
                    if (sink) sink->noteOff(activeOutputNotes[i], timestampSeconds);
                    activeOutputNotes[i] = -1;
                }
            }
            if (activeOutputNotes[i] >= 0) { remaining = activeOutputNotes[i]; ++count; }
        }
    }
    lastNote.store(remaining); activeNoteCount = count;
    if (remaining < 0)
    {
        velocity.store(0); intelligentTechniques.noteEnded();
        // Folded input channels share the instrument: don't silence a note
        // still held by a different channel. CC123 keeps its normal release.
        if (immediately && sink) sink->allSoundOff(timestampSeconds);
    }
}

void MidiInputService::clearStalledPerformance()
{
    { const juce::SpinLock::ScopedLockType lock(noteMapLock);
      activeOutputNotes.fill(-1); activeSourceChannels.fill(0); }
    { const juce::SpinLock::ScopedLockType lock(techniqueLock);
      intelligentTechniques.reset(); activeNoteCount = 0;
      techniquePreviousInput.fill(0); techniqueToggleState.fill(false);
      techniqueHardwareInput.fill(0); techniqueBreathInput.fill(0);
      refreshEwiSoloGlideGate(); }
    { const juce::SpinLock::ScopedLockType lock(breathFamilyLock); breathFamily.reset(getBreathController()); }
    { const juce::SpinLock::ScopedLockType lock(breathEventLock);
      breath.store(0); velocity.store(0); lastNote.store(-1); pitchBend.store(0);
      latestNoteStartedMs.store(-1);
      if (auto* sink = performanceSink.load(std::memory_order_acquire)) sink->resetPerformance(); }
}

bool MidiInputService::checkActiveSensing(double nowMs)
{
    const juce::SpinLock::ScopedTryLockType lock(incomingMessageLock);
    if (! lock.isLocked() || ! activeSensingSeen || nowMs - lastMessageAtMs.load() < 350.0) return false;
    activeSensingSeen = false; // One release per lost heartbeat, not repeated panic.
    clearStalledPerformance();
    sensingTimeouts.fetch_add(1);
    return true;
}

void MidiInputService::handleIncomingMidiMessage(juce::MidiInput* source, const juce::MidiMessage& message)
{
    const juce::SpinLock::ScopedLockType incomingLock(incomingMessageLock);
    if (source && source != input.get())
    {
        if (guidedBreathActive.load(std::memory_order_acquire))
            for (auto& candidate : guidedUsbPorts)
                if (source == candidate.port.get())
                {
                    observeGuidedBreathMatch(candidate.evidence, message, false, juce::Time::getMillisecondCounterHiRes());
                    break;
                }
        return;
    }
    lastMessageAtMs.store(juce::Time::getMillisecondCounterHiRes());
    messageCount.fetch_add(1, std::memory_order_relaxed);
    if (message.isActiveSense()) { activeSensingSeen = true; return; }
    if (message.isNoteOn()) noteOnCount.fetch_add(1);
    if (message.isNoteOff()) noteOffCount.fetch_add(1);
    if (message.isController()) controllerCount.fetch_add(1);
    if (trialNotesToRelease.any() && message.getChannel() == trialChannel)
    {
        if (message.isAllNotesOff() || message.isAllSoundOff()
            || (message.isController() && message.getControllerNumber() == getBreathController()
                && message.getControllerValue() == 0))
            trialNotesToRelease.reset();
        else if (message.isNoteOn() || message.isNoteOff())
            trialNotesToRelease.set(static_cast<std::size_t>(message.getNoteNumber()), message.isNoteOn());
        return;
    }
    auto* sink = performanceSink.load(std::memory_order_acquire);
    // JUCE MIDI backends provide a monotonic arrival timestamp. Preserve it all the
    // way to the audio callback so the collector can place the event at the correct
    // sample offset instead of quantising every event to the next block boundary.
    const auto timestampSeconds = message.getTimeStamp() > 0.0
        ? message.getTimeStamp() : juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (message.isAllNotesOff() || message.isAllSoundOff())
    {
        if (guidedBreathActive.load(std::memory_order_acquire))
            observeGuidedBreathMatch(guidedBreathMatch, message, false, juce::Time::getMillisecondCounterHiRes());
        if (detectingBreath.load(std::memory_order_acquire) && !externalConnected)
            observeBreathMatch(message, false, false, false);
        releaseChannelNotes(message.getChannel(), message.isAllSoundOff(), timestampSeconds);
        return; // Channel mode messages must not be learned as a technique.
    }
    if(message.isController() && message.getControllerNumber()<120 && studioMeter.load()!=-2)
        studioMeter.store((message.getControllerNumber()<<8)|message.getControllerValue());
    if(message.isController() && message.getControllerNumber()<120 && studioLearn.load()==-2) {
        int armed=-2;
        studioLearn.compare_exchange_strong(armed,message.getControllerNumber());
    }
    onsetTrace.record(message, timestampSeconds);
    BreathControllerFamily::Result familyBreath;
    if (message.isController())
    {
        const juce::SpinLock::ScopedLockType lock(breathFamilyLock);
        familyBreath = breathFamily.observe(message.getChannel(), message.getControllerNumber(),
            message.getControllerValue(), juce::Time::getMillisecondCounterHiRes() * .001);
    }
    // A coarse byte can arrive after its candidate fine/parallel controller.
    // Invalidate a pending learn as soon as the second message proves the pair;
    // do not depend on when the UI next polls its result.
    if (learnedSourceReady.load(std::memory_order_acquire)
        && learnedSourceType.load() == static_cast<int>(TechniqueSourceType::controller)
        && isBreathFamily(learnedSourceChannel.load(), learnedSourceNumber.load(), juce::Time::getMillisecondCounterHiRes()*.001))
    {
        learnedSourceReady.store(false); learningTechnique.store(true);
    }
    if (sink != nullptr && message.isChannelPressure())
        sink->channelPressureChanged(message.getChannelPressureValue(), timestampSeconds);
    bool mappedContinuousController = false;
    const bool techniqueConsumed = handleTechniqueMessage(message, sink, mappedContinuousController);
    if (guidedBreathActive.load(std::memory_order_acquire)
        && (!techniqueConsumed || message.isController()))
        observeGuidedBreathMatch(guidedBreathMatch, message, techniqueConsumed, juce::Time::getMillisecondCounterHiRes());
    bool releaseExistingMusicalNote = false;
    if (techniqueConsumed && message.isNoteOff())
    {
        const juce::SpinLock::ScopedLockType lock(noteMapLock);
        releaseExistingMusicalNote = activeOutputNotes[static_cast<size_t>(message.getNoteNumber())] >= 0;
    }
    if (detectingBreath.load(std::memory_order_acquire))
        observeBreathMatch(message, techniqueConsumed && !releaseExistingMusicalNote,
                           familyBreath.breath, mappedContinuousController);
    if (techniqueConsumed && ! releaseExistingMusicalNote
        && !familyBreath.breath)
        return;

    if (message.isNoteOn())
    {
        const auto sourceNote = message.getNoteNumber();
        if (sink && !sink->incomingNoteChannel(message.getChannel())) return;
        auto outputNote = sourceNote;
        if (!sink || !sink->usesGroupKeys())
        {
            const auto keyedNote = sourceNote + transposeSemitones.load(std::memory_order_relaxed);
            auto octaves = octaveShift.load(std::memory_order_relaxed);
            outputNote = keyedNote + 12 * octaves;
            if (!juce::isPositiveAndBelow(outputNote, 128))
            {
                if (octaves != 0 && octaveShift.compare_exchange_strong(octaves, 0))
                    octaveWarning.store(true);
                outputNote = juce::jlimit(0, 127, keyedNote);
            }
        }
        { const juce::SpinLock::ScopedLockType lock(noteMapLock);
          if (activeOutputNotes[static_cast<size_t>(sourceNote)] < 0) ++activeNoteCount;
          activeOutputNotes[static_cast<size_t>(sourceNote)] = outputNote;
          auto& sources = activeSourceChannels[static_cast<size_t>(sourceNote)];
          if (sink && sink->usesGroupKeys()) sources = 0;
          sources |= uint16_t(1u << (message.getChannel()-1)); }
        lastNote.store(outputNote, std::memory_order_relaxed);
        const auto currentBreath = breath.load(std::memory_order_relaxed);
        auto safeVelocity = message.getFloatVelocity();
        if (sink != nullptr)
        {
            const juce::SpinLock::ScopedLockType lock(breathEventLock);
            sink->breathChanged(BreathSensitivity::apply(currentBreath, getBreathSensitivity()), timestampSeconds);
        }
        velocity.store(safeVelocity, std::memory_order_relaxed);
        latestNoteStartedMs.store(juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
        intelligentTechniques.noteStarted(juce::Time::getMillisecondCounterHiRes());
        if (sink != nullptr) sink->noteOn(outputNote, safeVelocity, timestampSeconds);
    }
    else if (message.isNoteOff())
    {
        auto outputNote = juce::jlimit(0, 127, message.getNoteNumber() + transposeSemitones.load(std::memory_order_relaxed));
        { const juce::SpinLock::ScopedLockType lock(noteMapLock);
          const auto sourceNote = static_cast<size_t>(message.getNoteNumber());
          const auto channelMask = uint16_t(1u << (message.getChannel()-1));
          if (sink && sink->usesGroupKeys() && !(activeSourceChannels[sourceNote] & channelMask)) return;
          activeSourceChannels[sourceNote] &= uint16_t(~channelMask);
          if (activeSourceChannels[sourceNote] != 0) return;
          if (activeOutputNotes[sourceNote] >= 0) outputNote = activeOutputNotes[sourceNote];
          activeOutputNotes[sourceNote] = -1;
          if (lastNote.load(std::memory_order_relaxed) == outputNote)
          {
              int remainingNote = -1;
              for (const auto activeNote : activeOutputNotes)
                  if (activeNote >= 0) remainingNote = activeNote;
              lastNote.store(remainingNote, std::memory_order_relaxed);
          }
        }
        velocity.store(0.0f, std::memory_order_relaxed);
        if (activeNoteCount > 0 && --activeNoteCount == 0)
            intelligentTechniques.noteEnded();
        if (sink != nullptr) sink->noteOff(outputNote, timestampSeconds);
    }
    else if (familyBreath.breath)
    {
        const auto rawBreath = familyBreath.value;
        {
            const juce::SpinLock::ScopedLockType lock(breathEventLock);
            breath.store(rawBreath, std::memory_order_relaxed);
            if (sink != nullptr)
                sink->breathChanged(BreathSensitivity::apply(rawBreath, getBreathSensitivity()), timestampSeconds);
        }
        if (sink != nullptr)
            updateBreathDrivenTechniques(rawBreath, sink, juce::Time::getMillisecondCounterHiRes());
    }
    else if (sink && message.isController() && !mappedContinuousController && !techniqueConsumed
             && message.getControllerNumber()<120 && message.getControllerNumber()!=getBreathController())
        sink->spareController(message.getControllerNumber(),message.getControllerValue(),timestampSeconds);
    else if (message.isPitchWheel())
    {
        const auto raw = message.getPitchWheelValue();
        const auto centred = static_cast<float>(raw - 8192) / (raw < 8192 ? 8192.0f : 8191.0f);
        pitchBend.store(juce::jlimit(-1.0f, 1.0f, centred), std::memory_order_relaxed);
        if (sink != nullptr) sink->pitchBendChanged(juce::jlimit(-1.0f, 1.0f, centred), timestampSeconds);
    }
}
void MidiInputService::tickTechniqueAutomation()
{
    // GATT owns BLE lifetime/recovery; no USB watchdog is applied to BLE.
    if (input != nullptr && checkActiveSensing(juce::Time::getMillisecondCounterHiRes()))
        juce::Logger::writeToLog("MIDI Active Sensing timeout; performance released, waiting for input");
    auto* sink = performanceSink.load(std::memory_order_acquire);
    if (!sink) return;
    const juce::SpinLock::ScopedTryLockType lock(techniqueLock);
    if (!lock.isLocked()) return;
    if (isEwiSolo()) dispatchEwiSoloGlideState();
    const auto key = techniqueContext.toRawUTF8();
    for (const auto& mapping : techniqueMappings)
    {
        if (mapping.mode != TechniqueControlMode::breath && mapping.mode != TechniqueControlMode::automatic) continue;
        const bool routedVibrato = mapping.technique == PerformanceTechnique::vibrato && sink->hasVibratoRoute();
        if (!routedVibrato && !simpleRoleSupported(key, mapping.technique)) continue;
        const auto b = breath.load(std::memory_order_relaxed);
        const bool playing = lastNote.load(std::memory_order_relaxed) >= 0 && b > 0.0f;
        if (mapping.technique == PerformanceTechnique::vibrato)
        {
            const auto elapsed = juce::Time::getMillisecondCounterHiRes() - latestNoteStartedMs.load(std::memory_order_relaxed);
            sink->automaticVibratoChanged(playing?b:0.0f,playing?MusicTempoPolicy::forMode(musicTempoMode.load()).fade(elapsed):0.0f);
        }
        else if (mapping.technique == PerformanceTechnique::growl)
            sink->techniqueChanged(mapping.technique, playing ? b : 0.0f);
    }
}
}
