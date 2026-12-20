#include "AudioDeviceService.h"
#include "WindowsSharedPeriodPolicy.h"
#include <algorithm>
#if JUCE_WINDOWS
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#endif

namespace
{
#if JUCE_WINDOWS
constexpr int currentAudioSetupRevision = fengyin::windowsSharedSetupRevision;
#else
constexpr int currentAudioSetupRevision = 13;
#endif
const juce::String lowLatencySharedType("Windows Audio (Low Latency Mode)");
const juce::String rawSharedType("Windows Audio (RAW Test Mode)");

bool isWindowsSharedType(const juce::String& typeName)
{
   #if JUCE_WINDOWS
    return typeName == "Windows Audio"
        || typeName == lowLatencySharedType
        || typeName == rawSharedType;
   #else
    return ! typeName.containsIgnoreCase("Exclusive") && ! typeName.containsIgnoreCase("ASIO");
   #endif
}

bool isAsioType(const juce::String& typeName)
{
    return typeName.equalsIgnoreCase("ASIO");
}

#if JUCE_WINDOWS
bool isVirtualAudioOutput(const juce::String& name)
{
    return name.containsIgnoreCase("cable") || name.containsIgnoreCase("vb-audio")
        || name.containsIgnoreCase("fengyin") || name.containsIgnoreCase("voicemeeter")
        || name.contains(juce::String::fromUTF8("风吟共享"));
}

bool savedStateIsSelectableAsio(const juce::XmlElement& state)
{
    if (! isAsioType(state.getStringAttribute("deviceType"))) return false;
    const auto output = state.getStringAttribute("audioOutputDeviceName",
                        state.getStringAttribute("audioDeviceName"));
    return output.isNotEmpty();
}
#endif

juce::Array<int> sortedLegalBuffers(juce::Array<int> sizes)
{
    sizes.removeAllInstancesOf(0);
    std::sort(sizes.begin(), sizes.end());
    for (int index = sizes.size() - 1; index > 0; --index)
        if (sizes[index] == sizes[index - 1]) sizes.remove(index);
    return sizes;
}

int minimumLegalBuffer(juce::Array<int> sizes, int driverDefault)
{
    sizes = sortedLegalBuffers(std::move(sizes));
    return sizes.isEmpty() ? driverDefault : sizes.getFirst();
}

double sharedMixRate(juce::AudioIODevice& device)
{
    const auto current = device.getCurrentSampleRate();
    const auto rates = device.getAvailableSampleRates();
    if (current > 0.0 && (rates.isEmpty() || rates.contains(current)))
        return current;
    if (rates.contains(48000.0))
        return 48000.0;
    return rates.isEmpty() ? 0.0 : rates.getFirst();
}
}

namespace fengyin
{
AudioDeviceService::AudioDeviceService()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "FengYin";
    options.filenameSuffix = ".settings";
    options.folderName = "FengYin";
    options.osxLibrarySubFolder = "Application Support";
    properties.setStorageParameters(options);
}

AudioDeviceService::~AudioDeviceService()
{
    manager.closeAudioDevice();
}

juce::String AudioDeviceService::initialise()
{
    std::unique_ptr<juce::XmlElement> saved;
    if (auto* settings = properties.getUserSettings())
        saved = juce::parseXML(settings->getValue("audioDevice"));
   #if JUCE_WINDOWS
    auto* settings = properties.getUserSettings();
    if (settings != nullptr && settings->getBoolValue("audioEngineEnabled", false))
    {
        settings->removeValue("audioEngineEnabled");
        settings->removeValue("audioEngineBuffer");
        settings->setValue("audioSetupMode", "automatic");
        settings->removeValue("audioDevice");
        settings->saveIfNeeded();
        saved.reset();
    }
    const auto restoringAsio = saved != nullptr && savedStateIsSelectableAsio(*saved);
    if (saved != nullptr && ! isWindowsSharedType(saved->getStringAttribute("deviceType"))
        && ! restoringAsio)
        saved.reset();
    if (saved != nullptr && !restoringAsio && isVirtualAudioOutput(saved->getStringAttribute("audioOutputDeviceName")))
        saved.reset();
    // An earlier installation or another application may leave a virtual
    // cable as the Windows default. Select a physical shared output yourself.
    lastError = saved != nullptr ? manager.initialise(0, 2, saved.get(), false)
                                : restorePhysicalSharedOutput();
    if (lastError.isNotEmpty() && saved != nullptr && saved->getStringAttribute("deviceType") == rawSharedType)
        lastError = openLowLatencySharedOutput(saved->getStringAttribute("audioOutputDeviceName"), 0, SharedOutputMode::standardOnly);
    if (lastError.isNotEmpty() || manager.getCurrentAudioDevice() == nullptr)
    {
        lastError = restorePhysicalSharedOutput();
        if (restoringAsio && lastError.isEmpty() && settings != nullptr)
        {
            settings->setValue("audioSetupMode", "automatic");
            saveSettings();
        }
    }
   #else
    lastError = manager.initialise(0, 2, saved.get(), true);
   #endif
    return lastError;
}

juce::String AudioDeviceService::restorePhysicalSharedOutput()
{
    manager.closeAudioDevice();
   #if JUCE_WINDOWS
    juce::String failure = juce::String::fromUTF8("未找到可用的实际扬声器或耳机");
    for (const auto& typeName : { juce::String("Windows Audio (Low Latency Mode)"), juce::String("Windows Audio") })
    {
        auto* type = findType(typeName);
        if (type == nullptr) continue;
        type->scanForDevices();
        auto names = type->getDeviceNames(false);
        const auto defaultIndex = type->getDefaultDeviceIndex(false);
        if (juce::isPositiveAndBelow(defaultIndex, names.size()))
            names.move(defaultIndex, 0);
        for (const auto& name : names)
        {
            if (isVirtualAudioOutput(name)) continue;
            if (typeName == "Windows Audio (Low Latency Mode)")
            {
                failure = openLowLatencySharedOutput(name);
                if (failure.isEmpty()) return {};
                continue;
            }
            juce::XmlElement state("DEVICESETUP");
            state.setAttribute("deviceType", typeName);
            state.setAttribute("audioOutputDeviceName", name);
            state.setAttribute("audioInputDeviceName", juce::String());
            state.setAttribute("audioDeviceOutChans", "11");
            failure = manager.initialise(0, 2, &state, false);
            if (failure.isEmpty() && manager.getCurrentAudioDevice() != nullptr)
            {
                failure = selectAutomaticBuffer(false);
                if (failure.isEmpty() && manager.getCurrentAudioDevice() != nullptr) return {};
            }
            juce::Logger::writeToLog("WASAPI output open failed: " + typeName + " " + name + " " + failure);
            manager.closeAudioDevice();
        }
    }
    return failure.isNotEmpty() ? failure : juce::String::fromUTF8("实际音频设备未启动");
   #else
    return manager.initialise(0, 2, nullptr, true);
   #endif
}

AudioDeviceStatus AudioDeviceService::getStatus()
{
    AudioDeviceStatus status;
    status.error = lastError;
    if (auto* device = manager.getCurrentAudioDevice())
    {
        status.ready = device->isOpen() && device->isFengYinStreamHealthy();
        status.streamDiagnostic = device->getFengYinStreamDiagnostic();
        if (! device->isFengYinStreamHealthy())
            status.error = juce::String::fromUTF8("音频输出暂时中断；若未恢复，请重新选择声音输出。") + " " + status.streamDiagnostic;
        status.deviceType = device->getTypeName();
        status.deviceName = device->getName();
        status.sampleRate = device->getCurrentSampleRate();
        status.bufferSize = device->getCurrentBufferSizeSamples();
        status.actualEnginePeriod = device->getFengYinWasapiEnginePeriod();
        if (status.sampleRate > 0.0)
        {
            // JUCE/WASAPI 报告的 output latency 通常已包含当前输出周期，
            // 不能再把 bufferSize 相加，否则 512 会被错显示为约 22 ms。
            const auto reported = device->getOutputLatencyInSamples();
            status.estimatedBufferLatencyMs = juce::jmax(status.bufferSize, reported) * 1000.0 / status.sampleRate;
        }
        status.cpuUsage = manager.getCpuUsage();
        status.xRunCount = manager.getXRunCount();
    }
    return status;
}

juce::StringArray AudioDeviceService::getAvailableDeviceTypes()
{
    juce::StringArray names;
    for (auto* type : manager.getAvailableDeviceTypes())
    {
        if (isWindowsSharedType(type->getTypeName()))
            names.add(type->getTypeName());
        else if (isAsioType(type->getTypeName()) && !getAvailableOutputDevices(type->getTypeName()).isEmpty())
            names.add(type->getTypeName());
    }
    return names;
}

juce::StringArray AudioDeviceService::getAvailableOutputDevices(const juce::String& typeName)
{
    if (auto* type = findType(typeName))
    {
        type->scanForDevices();
        auto devices = type->getDeviceNames(false);
       #if JUCE_WINDOWS
        if (isWindowsSharedType(typeName))
            for (int index = devices.size() - 1; index >= 0; --index)
                if (isVirtualAudioOutput(devices[index])) devices.remove(index);
       #endif
        return devices;
    }
    return {};
}

juce::Array<double> AudioDeviceService::getAvailableSampleRates()
{
    if (auto* device = manager.getCurrentAudioDevice())
        return device->getAvailableSampleRates();
    return {};
}

juce::Array<int> AudioDeviceService::getAvailableBufferSizes()
{
    if (auto* device = manager.getCurrentAudioDevice())
        return device->getAvailableBufferSizes();
    return {};
}

juce::String AudioDeviceService::selectDeviceType(const juce::String& typeName, const juce::String& outputName)
{
    if (isAsioType(typeName))
    {
        const auto devices = getAvailableOutputDevices(typeName);
        if (!devices.contains(outputName))
            return juce::String::fromUTF8("请选择已安装的声卡 ASIO 驱动");

        auto previousState = manager.createStateXml();
        juce::XmlElement state("DEVICESETUP");
        state.setAttribute("deviceType", typeName);
        state.setAttribute("audioOutputDeviceName", outputName);
        state.setAttribute("audioInputDeviceName", juce::String());
        state.setAttribute("audioDeviceInChans", juce::String());
        state.setAttribute("audioDeviceOutChans", "11");
        manager.closeAudioDevice();
        const auto error = manager.initialise(0, 2, &state, false);
        const auto opened = getStatus();
        if (error.isNotEmpty() || !opened.ready || opened.deviceType != typeName || opened.deviceName != outputName)
        {
            manager.closeAudioDevice();
            const auto restoreError = previousState != nullptr ? manager.initialise(0, 2, previousState.get(), false)
                                                              : restorePhysicalSharedOutput();
            if (restoreError.isNotEmpty() || !getStatus().ready) (void) restorePhysicalSharedOutput();
            lastError = error.isNotEmpty() ? error : juce::String::fromUTF8("无法启动所选声卡 ASIO 驱动");
            return lastError;
        }
        lastError.clear();
        return {};
    }

   #if JUCE_WINDOWS
    if (typeName == rawSharedType)
    {
        const auto outputs = getAvailableOutputDevices(typeName);
        if (outputs.isEmpty()) return juce::String::fromUTF8("没有可用的 RAW 低延迟输出设备");
        const auto previousOutput = manager.getAudioDeviceSetup().outputDeviceName;
        const auto selected = outputs.contains(outputName) ? outputName
            : outputs.contains(previousOutput) ? previousOutput : outputs.getFirst();
        const auto error = openLowLatencySharedOutput(selected, 0, SharedOutputMode::rawOnly);
        if (error.isEmpty()) { lastError.clear(); return {}; }

        lastError = getStatus().ready ? juce::String{} : restorePhysicalSharedOutput();
        return juce::String::fromUTF8("无法启用 RAW 低延迟：") + error;
    }
   #endif

    if (!isWindowsSharedType(typeName) || findType(typeName) == nullptr)
        return juce::String::fromUTF8("所选声音驱动不可用");
    manager.setCurrentAudioDeviceType(typeName, true);
    lastError = manager.getCurrentAudioDeviceType() == typeName
        ? juce::String()
        : juce::String::fromUTF8("无法启用所选声音驱动");
    return lastError;
}

juce::String AudioDeviceService::applyOutputSetup(const juce::String& outputName,
                                                   double sampleRate,
                                                   int bufferSize)
{
   #if JUCE_WINDOWS
    if (!isAsioType(manager.getCurrentAudioDeviceType()) && isVirtualAudioOutput(outputName))
        return juce::String::fromUTF8("请选择实际扬声器、耳机或声卡。");
   #endif
    const auto previousSetup = manager.getAudioDeviceSetup();
    auto setup = previousSetup;
    setup.outputDeviceName = outputName;
    setup.inputDeviceName.clear();
    setup.sampleRate = sampleRate;
    setup.bufferSize = bufferSize;
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();
    setup.useDefaultOutputChannels = true;
    lastError = manager.setAudioDeviceSetup(setup, true);
    if (lastError.isNotEmpty())
    {
        const auto requestedError = lastError;
        manager.closeAudioDevice();
        const auto restoreError = manager.setAudioDeviceSetup(previousSetup, true);
        if (restoreError.isEmpty())
        {
            lastError.clear();
            return juce::String::fromUTF8("新缓冲区 ") + juce::String(bufferSize)
                + juce::String::fromUTF8(" 无法启动，已恢复原缓冲区。驱动返回：") + requestedError;
        }
        lastError = requestedError + juce::String::fromUTF8("；恢复原声音设置失败：") + restoreError;
        return lastError;
    }
    if (lastError.isEmpty())
    {
        if (auto* settings = properties.getUserSettings())
        {
            settings->setValue("audioSetupMode", "manual");
            settings->setValue("audioSetupRevision", currentAudioSetupRevision);
        }
        saveSettings();
    }
    return lastError;
}

juce::String AudioDeviceService::applyBestInitialSetup()
{
    auto* settings = properties.getUserSettings();
    const auto current = getStatus();
    const auto revision = settings != nullptr ? settings->getIntValue("audioSetupRevision", 0) : 0;
   #if JUCE_WINDOWS
    // A saved 240-frame SST minimum also needs the same-endpoint RAW probe.
    // A deliberate larger period above the ordinary minimum retains priority.
    const auto runningPeriod = current.actualEnginePeriod > 0 ? current.actualEnginePeriod : current.bufferSize;
    if (revision < currentAudioSetupRevision && settings != nullptr
        && settings->getValue("audioSetupMode") == "manual" && current.ready
        && (current.deviceType == "Windows Audio" || current.deviceType == lowLatencySharedType)
        && !isVirtualAudioOutput(current.deviceName)
        && shouldRecheckLegacySharedPeriod(revision, current.sampleRate, manager.getAudioDeviceSetup().bufferSize,
                                           runningPeriod, minimumLegalBuffer(getAvailableBufferSizes(), 0)))
    {
        juce::Logger::writeToLog("WASAPI rechecking saved shared minimum: endpoint=" + current.deviceName
            + " revision=" + juce::String(revision) + " running=" + juce::String(runningPeriod));
        const auto previous = manager.createStateXml();
        const auto error = openLowLatencySharedOutput(current.deviceName, runningPeriod - 1);
        if (error.isEmpty())
        {
            settings->setValue("audioSetupRevision", currentAudioSetupRevision);
            saveSettings();
            return juce::String::fromUTF8("已在原输出设备启用 Windows 低延迟共享");
        }
        if (manager.getCurrentAudioDevice() == nullptr)
            lastError = previous != nullptr ? manager.initialise(0, 2, previous.get(), false)
                                            : restorePhysicalSharedOutput();
        juce::Logger::writeToLog("WASAPI legacy shared setup migration: " + error
            + " restored=" + juce::String(manager.getCurrentAudioDevice() != nullptr ? 1 : 0));
        if (manager.getCurrentAudioDevice() != nullptr)
        {
            settings->setValue("audioSetupRevision", currentAudioSetupRevision);
            settings->saveIfNeeded();
            return juce::String::fromUTF8("已保留原 Windows 共享输出");
        }
        return lastError.isNotEmpty() ? lastError : error;
    }
   #endif
    // 升级后迁移旧版误判的固定大缓冲，并强制废弃任何已保存的
    // 独占路径，保留用户手动选择的共享输出和声卡 ASIO。
    const auto legacyFixedBuffer = revision < currentAudioSetupRevision
        && current.deviceType.equalsIgnoreCase("Windows Audio")
        && current.bufferSize >= 512;
    const auto legacyExclusiveMode = revision < currentAudioSetupRevision
        && !isWindowsSharedType(current.deviceType) && !isAsioType(current.deviceType);
    if (settings != nullptr && settings->getValue("audioSetupMode") == "manual"
        && ! legacyFixedBuffer && ! legacyExclusiveMode)
    {
        juce::Logger::writeToLog("WASAPI retained manual setup: " + current.deviceType
            + " endpoint=" + current.deviceName + " revision=" + juce::String(revision)
            + " hostBlock=" + juce::String(current.bufferSize)
            + " enginePeriod=" + juce::String(current.actualEnginePeriod));
        settings->setValue("audioSetupRevision", currentAudioSetupRevision);
        settings->saveIfNeeded();
        return juce::String::fromUTF8("已保留用户的声音设置");
    }

    auto preferredType = preferredLiveDeviceType();
    if (preferredType.isEmpty())
        preferredType = manager.getCurrentAudioDeviceType();

    // Restore a healthy route only after this revision's endpoint probe.
    juce::String desiredSignature;
    if (auto* type = findType(preferredType))
    {
        type->scanForDevices();
        const auto outputs = type->getDeviceNames(false);
        const auto defaultIndex = type->getDefaultDeviceIndex(false);
        if (juce::isPositiveAndBelow(defaultIndex, outputs.size()))
            desiredSignature = preferredType + "|" + outputs[defaultIndex];
    }
    const auto currentSignature = currentDeviceSignature();
    const bool retainedRaw = current.deviceType == rawSharedType && current.actualEnginePeriod > 0
        && desiredSignature == preferredType + "|" + current.deviceName;
    if (revision >= currentAudioSetupRevision && settings != nullptr && desiredSignature.isNotEmpty()
        && settings->getValue("automaticAudioDevice") == currentSignature
        && (currentSignature == desiredSignature || retainedRaw) && current.ready)
        return juce::String::fromUTF8("已恢复声音设置");

    const auto fallbackType = manager.getCurrentAudioDeviceType();
    auto result = configureAutomaticType(preferredType);
    if (result.isNotEmpty() && fallbackType.isNotEmpty() && preferredType != fallbackType)
    {
        juce::Logger::writeToLog("Automatic audio route retry: " + preferredType + " " + result);
        result = configureAutomaticType(fallbackType);
    }
   #if JUCE_WINDOWS
    if (result.isNotEmpty())
    {
        juce::Logger::writeToLog("Automatic audio route physical shared fallback: " + result);
        result = restorePhysicalSharedOutput();
    }
   #endif
    if (result.isNotEmpty())
        return result;

    if (settings != nullptr)
    {
        settings->setValue("audioSetupMode", "automatic");
        settings->setValue("automaticAudioDevice", currentDeviceSignature());
        settings->setValue("audioSetupRevision", currentAudioSetupRevision);
    }
    saveSettings();
    const auto status = getStatus();
    return juce::String::fromUTF8("已自动选择：") + status.deviceType + "、"
         + juce::String(juce::roundToInt(status.sampleRate)) + " Hz、"
         + juce::String(status.bufferSize) + juce::String::fromUTF8(" 采样");
}

juce::String AudioDeviceService::preferredLiveDeviceType()
{
    const auto types = getAvailableDeviceTypes();
   #if JUCE_WINDOWS
    for (const auto& type : types)
        if (type == lowLatencySharedType)
            return type;
   #endif
    return {};
}

juce::String AudioDeviceService::configureAutomaticType(const juce::String& typeName)
{
    if (typeName.isEmpty())
        return juce::String::fromUTF8("没有可用的声音驱动");

    auto* type = findType(typeName);
    if (type == nullptr)
        return juce::String::fromUTF8("无法读取声音驱动");
    type->scanForDevices();
    const auto outputs = type->getDeviceNames(false);
    const auto defaultIndex = type->getDefaultDeviceIndex(false);
    if (! juce::isPositiveAndBelow(defaultIndex, outputs.size()))
        return juce::String::fromUTF8("没有可用的声音输出设备");

   #if JUCE_WINDOWS
    if (!isWindowsSharedType(typeName) || isVirtualAudioOutput(outputs[defaultIndex]))
        return juce::String::fromUTF8("自动模式需要实际 Windows 共享输出");
    if (typeName == lowLatencySharedType)
        return openLowLatencySharedOutput(outputs[defaultIndex]);
   #endif
    manager.setCurrentAudioDeviceType(typeName, true);
    if (manager.getCurrentAudioDeviceType() != typeName)
        return juce::String::fromUTF8("无法启用声音驱动：") + typeName;

    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = outputs[defaultIndex];
    setup.inputDeviceName.clear();
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = true;

    // Open this endpoint with its own Windows shared defaults before asking it
    // for legal periods. Capabilities from the previously-open speaker are not
    // valid for a newly inserted headset or USB interface.
    setup.sampleRate = 0.0;
    setup.bufferSize = 0;
    lastError = manager.setAudioDeviceSetup(setup, true);
    if (lastError.isNotEmpty())
        return lastError;
    lastError = selectAutomaticBuffer(true);
    return lastError;
}

juce::String AudioDeviceService::openLowLatencySharedOutput(const juce::String& outputName, int maximumFrames,
                                                           SharedOutputMode mode)
{
  #if JUCE_WINDOWS
    const auto previous = manager.createStateXml();
    juce::String error = juce::String::fromUTF8("原输出没有更小的共享周期");
    const auto open = [&](const juce::String& typeName, int limit)
    {
        auto* type = findType(typeName);
        if (type == nullptr) return 0;
        type->scanForDevices();
        std::unique_ptr<juce::AudioIODevice> probe(type->createDevice(outputName, {}));
        if (probe == nullptr) return 0;
        const auto rate = probe->getFengYinWasapiMixSampleRate();
        const auto defaultFrames = probe->getDefaultBufferSize();
        const auto legal = sortedLegalBuffers(probe->getAvailableBufferSizes());
        probe.reset();
        if (rate <= 0.0 || legal.isEmpty()) return 0;

        juce::Array<int> attempts;
        if (legal.contains(128)) attempts.add(128);
        attempts.addIfNotAlreadyThere(legal.getFirst());
        if (legal.contains(defaultFrames)) attempts.addIfNotAlreadyThere(defaultFrames);
        for (const auto frames : attempts)
        {
            if (frames <= 0 || (limit > 0 && frames > limit)) continue;
            manager.closeAudioDevice();
            juce::XmlElement state("DEVICESETUP");
            state.setAttribute("deviceType", typeName);
            state.setAttribute("audioOutputDeviceName", outputName);
            state.setAttribute("audioDeviceOutChans", "11");
            state.setAttribute("audioDeviceRate", rate);
            state.setAttribute("audioDeviceBufferSize", frames);
            error = manager.initialise(0, 2, &state, false);
            auto* active = manager.getCurrentAudioDevice();
            const auto actual = active != nullptr ? active->getFengYinWasapiEnginePeriod() : 0;
            juce::Logger::writeToLog("WASAPI same-endpoint validation: " + typeName + " endpoint=" + outputName
                + " requested=" + juce::String(frames) + " actual=" + juce::String(actual) + " error=" + error);
            if (error.isEmpty() && active != nullptr && active->isOpen() && active->getTypeName() == typeName
                && active->getName() == outputName && active->isFengYinStreamHealthy()
                && (limit == 0 || (actual > 0 && actual <= limit)))
                return actual > 0 ? actual : -1;
            manager.closeAudioDevice();
        }
        return 0;
    };

    if (mode == SharedOutputMode::rawOnly)
    {
        error = juce::String::fromUTF8("此输出不支持 RAW 低延迟");
        if (open(rawSharedType, maximumFrames) != 0) return {};
    }
    else
    {
        const int ordinary = open(lowLatencySharedType, 0);
        const auto ordinaryState = ordinary != 0 ? manager.createStateXml() : nullptr;
        if (mode == SharedOutputMode::automatic && ordinary > 128 && rawRejectedOutput != outputName)
        {
            const auto rawLimit = maximumFrames > 0 ? std::min(maximumFrames, ordinary - 1) : ordinary - 1;
            if (open(rawSharedType, rawLimit) > 0) return {};
            juce::Logger::writeToLog("WASAPI RAW fallback: no verified improvement on " + outputName);
        }
        if (ordinary != 0 && (maximumFrames == 0 || (ordinary > 0 && ordinary <= maximumFrames)))
        {
            if (auto* active = manager.getCurrentAudioDevice(); active == nullptr || active->getTypeName() != lowLatencySharedType)
                if (ordinaryState != nullptr)
                    error = manager.initialise(0, 2, ordinaryState.get(), false);
            if (auto* active = manager.getCurrentAudioDevice(); active != nullptr && active->isOpen()
                && active->getTypeName() == lowLatencySharedType && active->getName() == outputName)
                return {};
        }
    }
    if (previous != nullptr)
    {
        const auto restore = manager.initialise(0, 2, previous.get(), false);
        juce::Logger::writeToLog("WASAPI previous-output restore: " + restore);
    }
    if (error.isNotEmpty()) return error;
    return juce::String::fromUTF8(mode == SharedOutputMode::rawOnly
        ? "此输出不支持 RAW 低延迟" : "原输出没有更小的共享周期");
  #else
    juce::ignoreUnused(outputName, maximumFrames, mode);
    return {};
  #endif
}

bool AudioDeviceService::recoverUnstableRawOutput()
{
  #if JUCE_WINDOWS
    const auto current = getStatus();
    if (current.deviceType != rawSharedType || current.deviceName.isEmpty()) return false;
    rawRejectedOutput = current.deviceName;
    juce::Logger::writeToLog("WASAPI RAW fallback after stream instability: " + current.deviceName);
    lastError = openLowLatencySharedOutput(current.deviceName, 0, SharedOutputMode::standardOnly);
    if (lastError.isNotEmpty()) return false;
    if (auto* settings = properties.getUserSettings())
        settings->setValue("automaticAudioDevice", currentDeviceSignature());
    saveSettings();
    return true;
  #else
    return false;
  #endif
}

juce::String AudioDeviceService::selectAutomaticBuffer(bool rememberChoice)
{
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr) return juce::String::fromUTF8("未能打开声音输出");

    auto setup = manager.getAudioDeviceSetup();
    setup.sampleRate = sharedMixRate(*device);
    const auto type = device->getTypeName();
    const auto opened = device->getCurrentBufferSizeSamples();
    const auto sizes = device->getAvailableBufferSizes();
    const auto minimum = minimumLegalBuffer(sizes, opened);
    const auto preferred = sizes.contains(128) ? 128 : minimum;
    juce::Array<int> attempts;
    attempts.addIfNotAlreadyThere(preferred);
    attempts.addIfNotAlreadyThere(minimum);
    attempts.addIfNotAlreadyThere(opened);
    juce::String error;
    for (const auto frames : attempts)
    {
        if (frames <= 0) continue;
        setup.bufferSize = frames;
        error = manager.setAudioDeviceSetup(setup, rememberChoice);
        auto* active = manager.getCurrentAudioDevice();
        juce::Logger::writeToLog("WASAPI setup type=" + type + " requested=" + juce::String(frames)
            + " hostBlock=" + juce::String(active != nullptr ? active->getCurrentBufferSizeSamples() : 0)
            + (error.isEmpty() ? juce::String{} : " error=" + error));
        if (error.isEmpty() && active != nullptr) return {};
        if (error.isEmpty()) error = juce::String::fromUTF8("声音输出未启动");
    }
    return error.isEmpty() ? juce::String::fromUTF8("没有可用的声音缓冲周期") : error;
}

juce::String AudioDeviceService::currentDeviceSignature() const
{
    if (auto* device = manager.getCurrentAudioDevice())
        return device->getTypeName() + "|" + device->getName();
    return {};
}

bool AudioDeviceService::followSystemDefaultOutput()
{
   #if JUCE_WINDOWS
    auto* current = manager.getCurrentAudioDevice();
    if (current == nullptr || ! isWindowsSharedType(current->getTypeName()))
        return false;

    auto* type = findType(manager.getCurrentAudioDeviceType());
    if (type == nullptr)
        return false;
    type->scanForDevices();
    const auto outputs = type->getDeviceNames(false);
    const auto defaultIndex = type->getDefaultDeviceIndex(false);
    if (! juce::isPositiveAndBelow(defaultIndex, outputs.size()))
        return false;

    const auto defaultOutput = outputs[defaultIndex];
    if (defaultOutput.isEmpty() || isVirtualAudioOutput(defaultOutput) || current->getName() == defaultOutput)
        return false;

    const bool wasRaw = current->getTypeName() == rawSharedType;
    if (wasRaw || isAutomaticMode())
    {
        lastError = openLowLatencySharedOutput(defaultOutput);
        if (lastError.isEmpty())
        {
            if (auto* settings = properties.getUserSettings())
                settings->setValue("automaticAudioDevice", currentDeviceSignature());
            saveSettings();
            return true;
        }
        juce::Logger::writeToLog("WASAPI shared probe after endpoint change: " + lastError);
        if (wasRaw) return false;
    }
    auto setup = manager.getAudioDeviceSetup();
    setup.outputDeviceName = defaultOutput;
    setup.inputDeviceName.clear();
    setup.useDefaultInputChannels = false;
    setup.useDefaultOutputChannels = true;
    lastError = manager.setAudioDeviceSetup(setup, true);
    if (lastError.isNotEmpty())
    {
        // A new endpoint may have a different mix rate. Retry its mix rate,
        // but retain the requested period: buffer=0 silently enlarges 128 to 480.
        // If this period is unsupported, report the actual open error instead
        // of changing the user's latency setting behind their back.
        setup.sampleRate = 0.0;
        lastError = manager.setAudioDeviceSetup(setup, true);
    }
    if (lastError.isNotEmpty())
        return false;
    if (auto* settings = properties.getUserSettings())
    {
        settings->setValue("automaticAudioDevice", currentDeviceSignature());
        // Endpoint changes preserve the hardware/driver validation. No silent probe.
    }
    saveSettings();
    return true;
   #else
    return false;
   #endif
}

bool AudioDeviceService::systemDefaultOutputChanged()
{
   #if JUCE_WINDOWS
    auto* current = manager.getCurrentAudioDevice();
    if (current == nullptr || ! isWindowsSharedType(current->getTypeName())) return false;
    auto* type = findType(manager.getCurrentAudioDeviceType());
    if (type == nullptr) return false;
    type->scanForDevices();
    const auto outputs = type->getDeviceNames(false);
    const auto index = type->getDefaultDeviceIndex(false);
    return juce::isPositiveAndBelow(index, outputs.size())
        && outputs[index].isNotEmpty() && !isVirtualAudioOutput(outputs[index])
        && outputs[index] != current->getName();
   #else
    return false;
   #endif
}

bool AudioDeviceService::hasSustainedRuntimeInstability()
{
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr || ! device->isOpen()) return false;
    const auto xruns = manager.getXRunCount();
    if (xruns < 0) return false;
    const auto cpuOverloaded = manager.getCpuUsage() >= 0.82;
    // A counter increment alone does not establish audible loss.
    if (xruns > observedXRunCount && cpuOverloaded)
        ++unstablePolls;
    else
        unstablePolls = 0;
    observedXRunCount = xruns;
    if (unstablePolls < 3) return false;
    unstablePolls = 0;
    return true;
}

bool AudioDeviceService::isAutomaticMode()
{
    if (auto* settings = properties.getUserSettings())
        return settings->getValue("audioSetupMode") != "manual";
    return true;
}

void AudioDeviceService::saveSettings()
{
    if (auto state = manager.createStateXml())
        if (auto* settings = properties.getUserSettings())
        {
            settings->setValue("audioDevice", state->toString());
            settings->saveIfNeeded();
        }
}

juce::AudioIODeviceType* AudioDeviceService::findType(const juce::String& typeName)
{
    for (auto* type : manager.getAvailableDeviceTypes())
        if (type->getTypeName() == typeName)
            return type;
    return nullptr;
}
}
