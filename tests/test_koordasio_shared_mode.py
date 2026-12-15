from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class InstalledAsioModeTests(unittest.TestCase):
    def test_all_installed_asio_drivers_are_exposed_without_a_name_allowlist(self):
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        audio = (ROOT / "native/Source/AudioDeviceService.cpp").read_text(encoding="utf-8")
        self.assertIn("JUCE_ASIO=1", cmake)
        outputs = audio.split("AudioDeviceService::getAvailableOutputDevices",1)[1].split(
            "AudioDeviceService::getAvailableSampleRates",1)[0]
        self.assertIn("type->getDeviceNames(false)", outputs)
        self.assertNotIn("ASIO4ALL", outputs)
        self.assertNotIn("KoordASIO", outputs)
        self.assertNotIn("isSupportedSharedAsioDevice", outputs)

    def test_automatic_mode_still_only_prefers_windows_shared_audio(self):
        audio = (ROOT / "native" / "Source" / "AudioDeviceService.cpp").read_text(encoding="utf-8")
        preferred = audio[
            audio.index("AudioDeviceService::preferredLiveDeviceType"):
            audio.index("AudioDeviceService::configureAutomaticType")
        ]
        self.assertIn("type == lowLatencySharedType", preferred)
        self.assertNotIn("isAsioType", preferred)

    def test_asio_is_output_only_and_needs_no_virtual_endpoint(self):
        header = (ROOT / "native" / "Source" / "AudioDeviceService.h").read_text(encoding="utf-8")
        audio = (ROOT / "native" / "Source" / "AudioDeviceService.cpp").read_text(encoding="utf-8")
        main = (ROOT / "native" / "Source" / "MainComponent.cpp").read_text(encoding="utf-8")
        html = (ROOT / "prototype" / "index.html").read_text(encoding="utf-8")
        self.assertNotIn("AudioIODeviceCallback", header)
        self.assertNotIn("configureBridgePlaybackEndpoint", audio)
        self.assertNotIn("bridgePlaybackInputEnabled", audio)
        self.assertNotIn("configureAudioBridge", main)
        self.assertNotIn("configure-audio-bridge", html)
        self.assertIn("setup.inputDeviceName.clear()", audio)
        self.assertIn("setup.inputChannels.clear()", audio)

    def test_selecting_asio_opens_the_requested_driver_directly(self):
        audio = (ROOT / "native" / "Source" / "AudioDeviceService.cpp").read_text(encoding="utf-8")
        select = audio[audio.index("AudioDeviceService::selectDeviceType"):
                       audio.index("AudioDeviceService::applyOutputSetup")]
        self.assertIn('state.setAttribute("deviceType", typeName)', select)
        self.assertIn('state.setAttribute("audioOutputDeviceName", outputName)', select)
        self.assertIn("devices.contains(outputName)", select)
        self.assertIn("manager.initialise(0, 2, &state, false)", select)
        self.assertIn("opened.deviceName != outputName", select)
        asio_branch = select[select.index("if (isAsioType(typeName))"):select.index("manager.setCurrentAudioDeviceType")]
        self.assertNotIn("manager.setCurrentAudioDeviceType(", asio_branch)

    def test_production_ui_has_no_special_bridge_controls(self):
        html = (ROOT / "prototype" / "index.html").read_text(encoding="utf-8")
        js = (ROOT / "prototype" / "app.js").read_text(encoding="utf-8")
        self.assertNotIn('id="shared-asio-status"', html)
        self.assertNotIn('id="audio-driver-help"', html)  # User removed explanatory footnotes.
        self.assertNotIn('id="download-vbcable"', html)
        self.assertNotIn("state?.sharedAsioAvailable", js)

    def test_failed_buffer_change_restores_exact_previous_setup(self):
        audio = (ROOT / "native" / "Source" / "AudioDeviceService.cpp").read_text(encoding="utf-8")
        main = (ROOT / "native" / "Source" / "MainComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("const auto previousSetup = manager.getAudioDeviceSetup()", audio)
        self.assertIn("manager.setAudioDeviceSetup(previousSetup, true)", audio)
        self.assertIn("已恢复原缓冲区", audio)
        self.assertIn("audio.selectDeviceType(previous.deviceType, previous.deviceName)", main)

    def test_latency_display_does_not_double_count_same_output_period(self):
        audio = (ROOT / "native" / "Source" / "AudioDeviceService.cpp").read_text(encoding="utf-8")
        self.assertIn("juce::jmax(status.bufferSize, reported)", audio)
        self.assertNotIn("status.bufferSize + device->getOutputLatencyInSamples()", audio)


if __name__ == "__main__":
    unittest.main()
