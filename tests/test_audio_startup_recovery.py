from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


class AudioStartupRecovery(unittest.TestCase):
    def test_constructor_reset_survives_timer_cancellation(self):
        source = (ROOT / 'scripts/patch-juce-wasapi-raw.cmake').read_text(encoding='utf-8')
        self.assertIn('std::atomic<bool> fengyinResetPending', source)
        self.assertIn('fengyinResetPending.store (true)', source)
        self.assertIn('fengyinResetPending.exchange (false)', source)
        handling = source.split('if (fengyinResetPending.exchange (false))', 1)[1]
        self.assertLess(handling.index('initDriver()'), handling.index('asioObject->getChannels'))
        self.assertLess(handling.index('reloadChannelNames()'), handling.index('asioObject->getChannels'))

    def test_former_bridge_preferences_fall_back_to_physical_shared_output(self):
        source = (ROOT / 'native/Source/AudioDeviceService.cpp').read_text(encoding='utf-8')
        startup = source.split('AudioDeviceService::initialise()', 1)[1].split(
            'AudioDeviceService::restorePhysicalSharedOutput()', 1)[0]
        self.assertIn('settings->removeValue("audioDevice")', startup)
        self.assertIn('settings->setValue("audioSetupMode", "automatic")', startup)
        self.assertIn('restorePhysicalSharedOutput()', startup)
        self.assertNotIn('startIsolatedAudioEngine', source)

    def test_hotplug_recovery_publishes_failure_instead_of_stale_running(self):
        source = (ROOT / 'audio-engine/windows/AudioEngineMain.cpp').read_text(encoding='utf-8')
        hotplug = source.split('Physical output topology changed; reopening ASIO4ALL', 1)[1].split('if (output.isRunning())', 1)[0]
        self.assertIn('StreamState::recovering, 0', hotplug)
        self.assertIn('outputRecovered = output.start(core,requestedFrames,newPhysicalEndpoint,routeError)', hotplug)
        self.assertEqual(hotplug.count('output.start('), 1)
        self.assertIn('!outputRecovered || output.actualBufferFrames() != actualFrames', hotplug)
        self.assertIn('StreamState::fallback, 0', hotplug)
        self.assertIn('discardQueuedAudio(*instrumentMapping.get())', hotplug)

    def test_startup_configures_group_and_checks_actual_channels(self):
        source = (ROOT / 'audio-engine/windows/Asio4AllOutput.cpp').read_text(encoding='utf-8')
        self.assertIn('configureRealtekOutputs(', source)
        self.assertNotIn('selectAsioEndpoint(', source)
        self.assertNotIn('refreshAsioEndpoints(', source)
        self.assertLess(source.index('device->close()'), source.index('configureRealtekOutputs('))
        self.assertLess(source.index('configureRealtekOutputs('), source.index('device->open('))
        self.assertIn('channelNames[index].containsIgnoreCase("cable")', source)

    def test_capture_must_be_ready_before_publishing_running(self):
        source = (ROOT / 'audio-engine/windows/AudioEngineMain.cpp').read_text(encoding='utf-8')
        startup = source.split('Asio4AllOutput output;', 1)[1].split('bool unrecoverableOutputFailure', 1)[0]
        self.assertLess(startup.index('loopback.start('), startup.index('lifecycle.markRunning()'))
        self.assertLess(startup.index('return 7;'), startup.index('StreamState::running'))

    def test_actual_route_is_checked_even_after_private_selection(self):
        source = (ROOT / 'audio-engine/windows/Asio4AllOutput.cpp').read_text(encoding='utf-8')
        self.assertIn('containsIgnoreCase("vb-audio")', source)
        self.assertIn('if (unsafeRenderChannels(channelNames))', source)
        self.assertLess(source.index('if (unsafeRenderChannels(channelNames))'), source.index('device->start(this)'))

    def test_driver_start_and_callback_wait_are_distinguishable(self):
        source = (ROOT / 'scripts/patch-juce-wasapi-raw.cmake').read_text(encoding='utf-8')
        self.assertIn('driver start returned: code=', source)
        self.assertIn('first callback wait finished: callbackSeen=', source)

    def test_both_driver_installers_require_restart(self):
        source = (ROOT / 'installer/FengYin.iss').read_text(encoding='utf-8')
        self.assertNotIn("RunRequiredComponent('{app}\\components\\ASIO4ALL\\ASIO4ALL_2_22.exe'", source)
        self.assertIn('AlwaysRestart=yes', source)
        self.assertNotIn('postinstall skipifsilent', source)
        self.assertNotIn('function NeedsASIO4ALL', source)
        self.assertNotIn('function NeedsVBCable', source)
        self.assertIn('FinishedRestartMessage=', source)

    def test_windows_startup_never_uses_unchecked_system_default(self):
        source = (ROOT / 'native/Source/AudioDeviceService.cpp').read_text(encoding='utf-8')
        startup = source.split('AudioDeviceService::initialise()', 1)[1].split(
            'AudioDeviceService::restorePhysicalSharedOutput()', 1)[0]
        self.assertIn('restorePhysicalSharedOutput()', startup)
        self.assertIn('manager.initialise(0, 2, saved.get(), false)', startup)
        self.assertIn('isVirtualAudioOutput(saved->getStringAttribute', startup)
        self.assertIn('settings->removeValue("audioEngineEnabled")', startup)
        self.assertNotIn('manager.initialise(0, 2, nullptr, true)', startup)

    def test_shared_outputs_filter_virtual_routes(self):
        source = (ROOT / 'native/Source/AudioDeviceService.cpp').read_text(encoding='utf-8')
        outputs = source.split('AudioDeviceService::getAvailableOutputDevices', 1)[1].split(
            'AudioDeviceService::getAvailableSampleRates', 1)[0]
        self.assertIn('isVirtualAudioOutput(devices[index])', outputs)
        apply = source.split('AudioDeviceService::applyOutputSetup', 1)[1]
        self.assertIn('isVirtualAudioOutput(outputName)', apply)

    def test_windows_shared_auto_mode_does_not_follow_a_virtual_cable(self):
        source = (ROOT / 'native/Source/AudioDeviceService.cpp').read_text(encoding='utf-8')
        configure = source.split('AudioDeviceService::configureAutomaticType', 1)[1].split(
            'AudioDeviceService::openLowLatencySharedOutput', 1)[0]
        self.assertLess(configure.index('isVirtualAudioOutput(outputs[defaultIndex])'),
                        configure.index('manager.setCurrentAudioDeviceType'))
        follow = source.split('AudioDeviceService::followSystemDefaultOutput', 1)[1].split(
            'AudioDeviceService::systemDefaultOutputChanged', 1)[0]
        self.assertLess(follow.index('isVirtualAudioOutput(defaultOutput)'),
                        follow.index('openLowLatencySharedOutput(defaultOutput)'))
        detect = source.split('AudioDeviceService::systemDefaultOutputChanged', 1)[1].split(
            'AudioDeviceService::hasSustainedRuntimeInstability', 1)[0]
        self.assertIn('!isVirtualAudioOutput(outputs[index])', detect)

    def test_probe_buffers_are_checked_before_clear(self):
        source = (ROOT / 'scripts/patch-juce-wasapi-raw.cmake').read_text(encoding='utf-8')
        for index in (0, 1):
            self.assertIn(f'if (auto* buffer = bufferInfos[outputBufferIndex + i].buffers[{index}])', source)

    def test_recovery_message_requires_verified_restore(self):
        source = (ROOT / 'native/Source/MainComponent.cpp').read_text(encoding='utf-8')
        apply = source.split('void MainComponent::applyAudioSettingsFromWeb', 1)[1].split(
            'void MainComponent::showDeviceSettings', 1)[0]
        self.assertIn('bool restoredPrevious = false', apply)
        self.assertIn('restoredPrevious ?', apply)
        self.assertNotIn('(void) audio.applyOutputSetup', apply)


if __name__ == '__main__':
    unittest.main()
