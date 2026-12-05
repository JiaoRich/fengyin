function(replace_exact file before after)
    file(READ "${file}" content)
    string(FIND "${content}" "${after}" already_patched)
    if(NOT already_patched EQUAL -1)
        return()
    endif()
    string(FIND "${content}" "${before}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "JUCE 9.0.2 RAW patch context not found in ${file}")
    endif()
    string(REPLACE "${before}" "${after}" content "${content}")
    file(WRITE "${file}" "${content}")
endfunction()

# Lock the application UI's page scale, independently from the OS/window DPI.
# Browser zoom and touchscreen pinch scale are separate WebView2 settings.
replace_exact("${JUCE_SOURCE_DIR}/modules/juce_gui_extra/native/juce_WebBrowserComponent_windows.cpp"
    "            settings->put_IsStatusBarEnabled (! preferences.getWinWebView2BackendOptions().getIsStatusBarDisabled());"
    "           #if FENGYIN_LOCK_WEBVIEW_ZOOM\n            settings->put_IsZoomControlEnabled (false);\n            webViewController->put_ZoomFactor (1.0);\n            ComSmartPtr<ICoreWebView2Settings5> settings5;\n            settings.QueryInterface (settings5);\n            if (settings5 != nullptr) settings5->put_IsPinchZoomEnabled (false);\n           #endif\n            settings->put_IsStatusBarEnabled (! preferences.getWinWebView2BackendOptions().getIsStatusBarDisabled());")

# The isolated render-only engine must not probe microphone pins during the
# ASIO constructor's dummy-buffer cycle. Leave other JUCE hosts unchanged.
set(asio "${JUCE_SOURCE_DIR}/modules/juce_audio_devices/native/juce_ASIO_windows.cpp")
replace_exact("${JUCE_SOURCE_DIR}/modules/juce_audio_devices/audio_io/juce_AudioIODevice.h"
    "    virtual bool hasControlPanel() const;"
    "    virtual void* getFengYinAsioInterface() { return nullptr; }\n    virtual bool hasControlPanel() const;")
replace_exact("${asio}"
    "    int getCurrentBufferSizeSamples() override"
    "    void* getFengYinAsioInterface() override { return asioObject; }\n\n    int getCurrentBufferSizeSamples() override")
replace_exact("${asio}"
    "        for (int i = 0; i < jmin (2, (int) totalNumInputChans); ++i)"
    "        for (int i = 0; i <\n           #if FENGYIN_ASIO_RENDER_ONLY\n             0;\n           #else\n             jmin (2, (int) totalNumInputChans);\n           #endif\n             ++i)")

# Drivers may reject the constructor's probe while a jack is changing or the
# endpoint is busy. JUCE must not clear null buffers after that failed probe.
replace_exact("${asio}"
    "                outputFormat[i].clear (bufferInfos[outputBufferIndex + i].buffers[0], preferredBufferSize);\n                outputFormat[i].clear (bufferInfos[outputBufferIndex + i].buffers[1], preferredBufferSize);"
    "                if (auto* buffer = bufferInfos[outputBufferIndex + i].buffers[0])\n                    outputFormat[i].clear (buffer, preferredBufferSize);\n                if (auto* buffer = bufferInfos[outputBufferIndex + i].buffers[1])\n                    outputFormat[i].clear (buffer, preferredBufferSize);")

# Keep driver-call time separate from JUCE's subsequent first-callback wait.
# Do not log from the realtime callback itself.
replace_exact("${asio}"
[[            calledback = false;
            err = asioObject->start();]]
[[            calledback = false;
            const auto fengyinStartTime = Time::getMillisecondCounterHiRes();
            err = asioObject->start();
            JUCE_ASIO_LOG ("driver start returned: code=" + String (err)
                + " elapsedMs=" + String (Time::getMillisecondCounterHiRes() - fengyinStartTime, 1)
                + " callbackSeen=" + String (calledback.load() ? 1 : 0));]])
replace_exact("${asio}"
[[                int count = 300;
                while (--count > 0 && ! calledback)
                    Thread::sleep (10);

                isStarted = true;]]
[[                JUCE_ASIO_LOG ("waiting for first driver callback");
                int count = 300;
                while (--count > 0 && ! calledback)
                    Thread::sleep (10);
                JUCE_ASIO_LOG ("first callback wait finished: callbackSeen=" + String (calledback.load() ? 1 : 0));

                isStarted = true;]])

# A reset requested during the constructor probe used to exist only as a
# pending Timer. openDevice()/close() stop that Timer, losing the request.
# Latch it independently, then honour it BEFORE querying channel counts and
# allocating buffers. Keep the change confined to our isolated render engine.
replace_exact("${asio}"
[[    std::atomic<bool> calledback { false };]]
[[    std::atomic<bool> calledback { false };
   #if FENGYIN_ASIO_RENDER_ONLY
    std::atomic<bool> fengyinResetPending { false };
   #endif]])
replace_exact("${asio}"
[[    void resetRequest() noexcept
    {
        startTimer (500);
    }]]
[[    void resetRequest() noexcept
    {
       #if FENGYIN_ASIO_RENDER_ONLY
        fengyinResetPending.store (true);
       #endif
        startTimer (500);
    }]])
replace_exact("${asio}"
[[        isStarted = false;

        auto err = asioObject->getChannels (&totalNumInputChans, &totalNumOutputChans);]]
[[        isStarted = false;

       #if FENGYIN_ASIO_RENDER_ONLY
        if (fengyinResetPending.exchange (false))
        {
            stopTimer();
            JUCE_ASIO_LOG ("honouring pending driver reset before channel discovery");
            if (! removeCurrentDriver())
                return "Driver failed to close for pending reset";
            if (! loadDriver())
                return "Driver failed to reload for pending reset";
            if (const auto initError = initDriver(); initError.isNotEmpty())
                return initError;
            needToReset = false;
            reloadChannelNames();
        }
       #endif

        auto err = asioObject->getChannels (&totalNumInputChans, &totalNumOutputChans);]])

replace_exact("${asio}"
[[        auto err = asioObject->getChannels (&totalNumInputChans, &totalNumOutputChans);
        jassert (err == ASE_OK);]]
[[        auto err = asioObject->getChannels (&totalNumInputChans, &totalNumOutputChans);
        jassert (err == ASE_OK);
       #if FENGYIN_ASIO_RENDER_ONLY
        if (err != ASE_OK || totalNumInputChans < 0 || totalNumOutputChans < 0
            || totalNumInputChans > 4096 || totalNumOutputChans > 4096)
            return "Invalid channel layout after driver initialization";
        // A new jack/driver configuration can have more channels than the
        // constructor probe. Do not reuse arrays sized for the old layout.
        const auto fengyinChannelCapacity = totalNumInputChans + totalNumOutputChans + 4;
        bufferInfos.calloc (fengyinChannelCapacity);
        inputFormat.calloc (fengyinChannelCapacity);
        outputFormat.calloc (fengyinChannelCapacity);
       #endif]])

# Explicit trigger for the same reset path used by driver callbacks. Call after
# private enumeration, before querying channels or allocating stream buffers.
replace_exact("${JUCE_SOURCE_DIR}/modules/juce_audio_devices/audio_io/juce_AudioIODevice.h"
    "    virtual void* getFengYinAsioInterface() { return nullptr; }"
    "    virtual bool requestFengYinAsioReinitialisation() { return false; }\n    virtual void* getFengYinAsioInterface() { return nullptr; }")
replace_exact("${asio}"
    "    void* getFengYinAsioInterface() override { return asioObject; }"
[[    bool requestFengYinAsioReinitialisation() override
    {
       #if FENGYIN_ASIO_RENDER_ONLY
        fengyinResetPending.store (true);
        return true;
       #else
        return false;
       #endif
    }

    void* getFengYinAsioInterface() override { return asioObject; }]])

set(header "${JUCE_SOURCE_DIR}/modules/juce_audio_devices/juce_audio_devices.h")
set(manager "${JUCE_SOURCE_DIR}/modules/juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp")
set(wasapi "${JUCE_SOURCE_DIR}/modules/juce_audio_devices/native/juce_WASAPI_windows.cpp")

# The unstarted JUCE device reports a current rate of 0. Selecting the
# nearest rate to zero can pick a convertible rate below the native mix rate,
# although the legal IAudioClient3 periods were queried for the mix format.
replace_exact("${JUCE_SOURCE_DIR}/modules/juce_audio_devices/audio_io/juce_AudioIODevice.h"
    [[    virtual double getCurrentSampleRate() = 0;]]
    [[    virtual double getCurrentSampleRate() = 0;
    virtual double getFengYinWasapiMixSampleRate() const { return 0.0; }
    virtual int getFengYinWasapiEnginePeriod() const { return 0; }]])
replace_exact("${wasapi}"
    [[    double getCurrentSampleRate() override                  { return currentSampleRate; }]]
    [[    double getCurrentSampleRate() override                  { return currentSampleRate; }
    double getFengYinWasapiMixSampleRate() const override      { return defaultSampleRate; }
    int getFengYinWasapiEnginePeriod() const override
    {
        return outputDevice != nullptr ? outputDevice->fengyinEnginePeriod : 0;
    }]])

replace_exact("${wasapi}"
[[                if (check (audioClient3->GetSharedModeEnginePeriod ((WAVEFORMATEX*) &format,
                                                                    &defaultPeriod,
                                                                    &fundamentalPeriod,
                                                                    &minPeriod,
                                                                    &maxPeriod)))]]
[[                const auto periodQuery = audioClient3->GetSharedModeEnginePeriod ((WAVEFORMATEX*) &format,
                    &defaultPeriod, &fundamentalPeriod, &minPeriod, &maxPeriod);
                Logger::writeToLog ("WASAPI shared period limits: rate=" + String ((int) format.Format.nSamplesPerSec)
                    + " channels=" + String ((int) format.Format.nChannels)
                    + " bits=" + String ((int) format.Format.wBitsPerSample)
                    + " default=" + String ((int) defaultPeriod)
                    + " step=" + String ((int) fundamentalPeriod)
                    + " min=" + String ((int) minPeriod) + " max=" + String ((int) maxPeriod)
                    + " hr=0x" + String::toHexString ((int) periodQuery));
                if (check (periodQuery))]])

# JUCE 9.0.2 duplicates IAudioClient's IID here. QueryInterface then returns
# the legacy interface, whose vtable has no IAudioClient3 methods.
replace_exact("${wasapi}"
    [[JUCE_COMCLASS (IAudioClient3, "1CB9AD4C-DBFA-4c32-B178-C2F568A703B2")]]
    [[JUCE_COMCLASS (IAudioClient3, "7ED4EE07-8E67-4CD4-8C1A-2B7A5987AD42")]])
replace_exact("${wasapi}"
    [[__CRT_UUID_DECL (juce::IAudioClient3,         0x1CB9AD4C, 0xDBFA, 0x4c32, 0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2)]]
    [[__CRT_UUID_DECL (juce::IAudioClient3,         0x7ED4EE07, 0x8E67, 0x4CD4, 0x8C, 0x1A, 0x2B, 0x7A, 0x59, 0x87, 0xAD, 0x42)]])

replace_exact("${wasapi}"
[[        if (auto audioClient3 = client.getInterface<IAudioClient3>())
            return check (audioClient3->InitializeSharedAudioStream (getStreamFlags(),
                                                                     (UINT32) bufferSizeSamples,
                                                                     (WAVEFORMATEX*) &format,
                                                                     nullptr));

        return false;]]
[[        fengyinRequestedPeriod = bufferSizeSamples;
        if (auto audioClient3 = client.getInterface<IAudioClient3>())
            fengyinOpenResult = audioClient3->InitializeSharedAudioStream (getStreamFlags(),
                (UINT32) bufferSizeSamples, (WAVEFORMATEX*) &format, nullptr);
        else
            fengyinOpenResult = E_NOINTERFACE;
        return check (fengyinOpenResult);]])

replace_exact("${wasapi}"
[[    bool initialiseLowLatencyClient (int bufferSizeSamples, WAVEFORMATEXTENSIBLE format)]]
[[protected:
    int fengyinRequestedPeriod = 0;
    HRESULT fengyinOpenResult = S_OK;
private:

    bool initialiseLowLatencyClient (int bufferSizeSamples, WAVEFORMATEXTENSIBLE format)]])

replace_exact("${wasapi}"
[[        auto format = findSupportedFormat (client, numChannels, sampleRate);

        if (! format.has_value())
            return false;

        auto isInitialised = isLowLatencyMode (deviceMode)]]
[[        auto format = isLowLatencyMode (deviceMode) && numChannels == defaultNumChannels && sampleRate == defaultSampleRate
            ? getClientMixFormat (client) : findSupportedFormat (client, numChannels, sampleRate);

        if (! format.has_value())
            return false;

        auto isInitialised = isLowLatencyMode (deviceMode)]])

replace_exact("${wasapi}"
[[        const bool isFloat = format->Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;]]
[[        const bool isFloat = format->Format.wFormatTag == WAVE_FORMAT_IEEE_FLOAT
            || (format->Format.wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->SubFormat == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);]])

replace_exact("${wasapi}"
[[    ~WASAPIOutputDevice() override
    {
        close();
    }]]
[[    ~WASAPIOutputDevice() override
    {
        close();
    }

    int fengyinEnginePeriod = 0;

    // Called by open() after Start(), outside the audio callback thread.
    void logFengYinSharedPeriod (int hostBlock, bool running)
    {
        if (isExclusiveMode (deviceMode)) return;

        UINT32 engineFrames = 0, endpointFrames = 0;
        HRESULT periodResult = E_NOINTERFACE;
        WAVEFORMATEX* engineFormat = nullptr;
        if (running && client != nullptr)
        {
            if (auto audioClient3 = client.getInterface<IAudioClient3>())
                periodResult = audioClient3->GetCurrentSharedModeEnginePeriod (&engineFormat, &engineFrames);
            client->GetBufferSize (&endpointFrames);
        }
        const auto engineRate = engineFormat != nullptr ? (int) engineFormat->nSamplesPerSec : 0;
        fengyinEnginePeriod = SUCCEEDED (periodResult) && engineRate > 0 ? (int) engineFrames : 0;
        CoTaskMemFree (engineFormat);
        Logger::writeToLog ("WASAPI shared mode=" + String (isLowLatencyMode (deviceMode) ? "low-latency" : "standard")
            + " running=" + String ((int) running)
            + " requested=" + String (fengyinRequestedPeriod) + " hostBlock=" + String (hostBlock)
            + " enginePeriod=" + String ((int) engineFrames) + " engineRate=" + String (engineRate)
            + " endpointBuffer=" + String ((int) endpointFrames)
            + " openHr=0x" + String::toHexString ((int) fengyinOpenResult)
            + " engineHr=0x" + String::toHexString ((int) periodResult));
    }]])

replace_exact("${wasapi}"
[[        if (outputDevice != nullptr && ! outputDevice->open (currentSampleRate, outputChannels, bufferSizeSamples))
        {
            close();]]
[[        if (outputDevice != nullptr && ! outputDevice->open (currentSampleRate, outputChannels, bufferSizeSamples))
        {
            outputDevice->logFengYinSharedPeriod (currentBufferSizeSamples, false);
            close();]])

replace_exact("${wasapi}"
[[            if (! outputDevice->start())
            {
                close();
                lastError = TRANS ("Couldn't start the output device!");
                return lastError;
            }]]
[[            if (! outputDevice->start())
            {
                outputDevice->logFengYinSharedPeriod (currentBufferSizeSamples, false);
                close();
                lastError = TRANS ("Couldn't start the output device!");
                return lastError;
            }
            outputDevice->logFengYinSharedPeriod (currentBufferSizeSamples, true);]])

replace_exact("${header}"
    "        sharedLowLatency\n    };"
    "        sharedLowLatency,\n        sharedLowLatencyRaw\n    };")

replace_exact("${manager}"
    "    addIfNotNull (list, AudioIODeviceType::createAudioIODeviceType_WASAPI (WASAPIDeviceMode::sharedLowLatency));"
    "    addIfNotNull (list, AudioIODeviceType::createAudioIODeviceType_WASAPI (WASAPIDeviceMode::sharedLowLatency));\n    addIfNotNull (list, AudioIODeviceType::createAudioIODeviceType_WASAPI (WASAPIDeviceMode::sharedLowLatencyRaw));")

replace_exact("${wasapi}"
    "    return deviceMode == WASAPIDeviceMode::sharedLowLatency;"
    "    return deviceMode == WASAPIDeviceMode::sharedLowLatency\n        || deviceMode == WASAPIDeviceMode::sharedLowLatencyRaw;")

replace_exact("${wasapi}"
    "    AUDIO_STREAM_CATEGORY   eCategory;\n};"
    "    AUDIO_STREAM_CATEGORY   eCategory;\n    DWORD                   Options;\n};")

replace_exact("${wasapi}"
[[        if (device != nullptr)
            logFailure (device->Activate (__uuidof (IAudioClient), CLSCTX_INPROC_SERVER,
                                          nullptr, (void**) newClient.resetAndGetPointerAddress()));

        return newClient;]]
[[        if (device != nullptr)
            logFailure (device->Activate (__uuidof (IAudioClient), CLSCTX_INPROC_SERVER,
                                          nullptr, (void**) newClient.resetAndGetPointerAddress()));

        if (newClient != nullptr && deviceMode == WASAPIDeviceMode::sharedLowLatencyRaw)
        {
            auto client2 = newClient.getInterface<IAudioClient2>();
            AudioClientProperties properties{};
            properties.cbSize = sizeof (properties);
            properties.eCategory = AudioCategory_Media;
            properties.Options = 0x1; // AUDCLNT_STREAMOPTIONS_RAW

            if (client2 == nullptr || ! check (client2->SetClientProperties (&properties)))
                newClient = nullptr;
        }

        return newClient;]])

replace_exact("${wasapi}"
    "        if (mode == WASAPIDeviceMode::sharedLowLatency)  return \"Windows Audio (Low Latency Mode)\";"
    "        if (mode == WASAPIDeviceMode::sharedLowLatency)  return \"Windows Audio (Low Latency Mode)\";\n        if (mode == WASAPIDeviceMode::sharedLowLatencyRaw) return \"Windows Audio (RAW Test Mode)\";")

replace_exact("${wasapi}"
[[                auto size = minBufferSize;

                while (size < lowLatencyMaxBufferSize)
                {
                    size += lowLatencyBufferSizeMultiple;

                    if (! bufferSizes.contains (size))
                        bufferSizes.addUsingDefaultSort (size);
                }]]
[[                if (lowLatencyBufferSizeMultiple > 0 && lowLatencyMaxBufferSize >= minBufferSize)
                {
                    bufferSizes.clear();
                    const auto step = lowLatencyBufferSizeMultiple;
                    const auto first = ((minBufferSize + step - 1) / step) * step;
                    for (auto size = first; size <= lowLatencyMaxBufferSize; size += step)
                        bufferSizes.add (size);
                }]])

include("${CMAKE_CURRENT_LIST_DIR}/patch-juce-audio-trace.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/patch-juce-stream-recovery.cmake")

# Retain the selected audio period when a removed endpoint causes JUCE's
# XML restore to fall back to a new default output. The unpatched fallback
# drops every setup option, so 128 silently becomes a driver's 480 default.
replace_exact("${JUCE_SOURCE_DIR}/modules/juce_audio_devices/audio_io/juce_AudioDeviceManager.cpp"
    "        error = initialise (numInputChansNeeded, numOutputChansNeeded, nullptr, false, preferredDefaultDeviceName);"
    "       #if FENGYIN_RETAIN_AUDIO_SETUP\n        {\n            AudioDeviceSetup fallbackOptions;\n            fallbackOptions.bufferSize = setup.bufferSize;\n            fallbackOptions.sampleRate = setup.sampleRate;\n            error = initialise (numInputChansNeeded, numOutputChansNeeded, nullptr, false, preferredDefaultDeviceName, &fallbackOptions);\n        }\n       #else\n        error = initialise (numInputChansNeeded, numOutputChansNeeded, nullptr, false, preferredDefaultDeviceName);\n       #endif")
