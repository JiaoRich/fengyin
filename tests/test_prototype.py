import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
HTML = (ROOT / "prototype" / "index.html").read_text(encoding="utf-8")
JS = (ROOT / "prototype" / "app.js").read_text(encoding="utf-8")


class PrototypeStructureTests(unittest.TestCase):
    def test_all_primary_pages_exist(self):
        for page in ("play", "sounds", "chain", "wind", "settings"):
            self.assertIn(f'id="page-{page}"', HTML)
            if page == "chain":
                self.assertIn("showPage('chain')", JS)
            else:
                self.assertIn(f'data-page="{page}"', HTML)

    def test_script_references_existing_ids(self):
        html_ids = set(re.findall(r'id="([^"]+)"', HTML + JS))
        # Ignore the second dollar sign in the $$() query-all helper.
        script_ids = set(re.findall(r"(?<!\$)\$\('#([\w-]+)'\)", JS))
        self.assertEqual(set(), script_ids - html_ids)

    def test_required_first_milestone_controls_exist(self):
        for control_id in (
            "video-file", "play-button", "spectrum", "breath-bar",
            "theme", "license-code", "activate", "scan-swam"
        ):
            self.assertIn(f'id="{control_id}"', HTML)

    def test_trial_entry_and_expiry_lock_exist(self):
        for control_id in ("start-trial", "license-lock", "license-lock-primary", "license-lock-activate"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertIn("nativeEvent('startTrial')", JS)
        self.assertIn("renderLicenseState", JS)
        self.assertIn("trialRemainingSeconds", JS)

    def test_only_one_page_starts_active(self):
        active_pages = re.findall(r'<section class="page active"', HTML)
        self.assertEqual(1, len(active_pages))

    def test_video_errors_use_non_blocking_toast(self):
        self.assertIn("video.addEventListener('error'", JS)
        self.assertNotIn("alert(", JS)

    def test_video_can_always_be_selected_and_replaced(self):
        for control_id in ("video-file", "choose-video", "change-video"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertIn("videoFileInput.click()", JS)
        self.assertIn("event.target.value = ''", JS)
        self.assertIn("$('#change-video').textContent = '更换视频'", JS)
        self.assertIn(".video-topline,.video-controls{z-index:4}", HTML)

    def test_sound_libraries_follow_scanned_plugins(self):
        self.assertIn('id="library-tabs"', HTML)
        self.assertIn("for (const tone of orderedTones)", JS)
        self.assertIn('std::array<PublishedToneDefinition, 69>', (ROOT / "native" / "Source" / "PublishedToneCatalog.h").read_text(encoding="utf-8"))
        self.assertIn("if(p.studioDraft || !p.published) return", JS)
        self.assertIn("$('#library-tabs').hidden=true", JS)
        self.assertIn("key.startsWith('kong-suona')", JS)
        self.assertIn('"kong-yangqin"', (ROOT / "native" / "Source" / "KongInstrumentCatalog.h").read_text(encoding="utf-8"))

    def test_technique_modes_are_simple_and_editable(self):
        self.assertIn('data-tech-global="hardware">\u786c\u4ef6\u63a7\u5236', HTML)
        self.assertIn('data-tech-global="breath">\u6c14\u606f\u63a7\u5236', HTML)
        self.assertNotIn('data-tech-global="auto"', HTML)
        self.assertNotIn("hardwareAvailableFor", JS)
        self.assertIn("event.target.matches('.growl-sensitivity')", JS)

    def test_reverb_and_custom_preset_state_are_not_reset_by_polling(self):
        self.assertIn("let reverbDragging = false", JS)
        self.assertIn("if (reset || instrumentChanged) applyToneStyle", JS)
        self.assertIn("state.instrumentChineseName || state.pluginName", JS)
        self.assertIn("state.activeToneVariantId || state.toneStyleId", JS)
        self.assertIn("return toneStyleLibrary[key] ||", JS)
        self.assertNotIn("key.includes('horn') || key === 'euphonium'", JS)

    def test_audio_page_omits_internal_implementation_copy(self):
        self.assertNotIn("\u5df2\u53d6\u6d88 Windows \u72ec\u5360\u6a21\u5f0f", HTML)

    def test_confirmed_visual_features_are_present(self):
        for element_id in ("theme-atmosphere", "breath-wave", "lower-stage", "instrument-picture",
                           "instrument-model-switcher", "tone-style-switcher"):
            self.assertIn(f'id="{element_id}"', HTML)
        for theme in ("mountain", "dunhuang", "midnight", "rain", "begonia"):
            self.assertIn(f'value="{theme}"', HTML)
        self.assertIn("drawStaff", JS)

    def test_compact_mode_visual_polish_is_theme_driven(self):
        self.assertIn('class="compact-brand"', HTML)
        self.assertNotIn("更好用的智能软音源平台", HTML)
        self.assertNotIn("公众号：风吟软音源", HTML)
        self.assertIn('class="compact-action-row"', HTML)
        self.assertIn("grid-template-columns:repeat(4,minmax(0,1fr))", HTML)
        self.assertIn("grid-template-columns:repeat(2,minmax(0,1fr))", HTML)
        self.assertIn("@keyframes compact-tone-scroll", HTML)
        self.assertIn("body.compact-mode .app-shell:before", HTML)
        self.assertIn("filter:blur(11px) saturate(1.35)", HTML)
        self.assertIn("background:linear-gradient(135deg,var(--accent-soft),var(--accent-2-soft)),var(--panel-2)", HTML)
        self.assertIn("let compactRimBreath = 0", JS)
        self.assertIn("compactRimBreath +=", JS)
        self.assertIn("label.scrollWidth-label.clientWidth", JS)

    def test_sound_panel_starts_at_its_minimum_height(self):
        self.assertNotIn('id="layout-resizer"', HTML)
        self.assertIn(".lower-stage{flex:0 0 clamp(148px,17vh,178px)", HTML)
        self.assertIn(".stage-grid{flex:1 1 auto", HTML)

    def test_audio_settings_are_inline_and_apply_immediately(self):
        for control_id in ("audio-driver-select", "audio-output-select", "audio-rate-select",
                           "audio-buffer-select", "audio-latency-value"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertIn("nativeEvent('applyAudioSettings'", JS)
        self.assertNotIn('id="audio-auto-optimize"', HTML)
        self.assertIn("nativeEvent('requestAudioSettings')", JS)
        self.assertIn("addEventListener('audioSettingsState'", JS)
        self.assertNotIn("document.querySelectorAll('#page-audio button')", JS)

    def test_retired_audio_controls_are_absent_and_asio_waits_for_driver_selection(self):
        for control_id in ("super-latency-optimize", "restore-audio-driver",
                           "super-latency-confirm-dialog", "super-latency-ack", "configure-asio4all"):
            self.assertNotIn(f'id="{control_id}"', HTML)
        self.assertNotIn("startSuperLowLatencyOptimisation", JS)
        self.assertIn("audioSettingsSnapshot?.asioOutputs", JS)
        self.assertIn("请选择 ASIO 驱动", JS)

    def test_instrument_artwork_covers_every_swam_family(self):
        for key in (
            "soprano-sax", "alto-sax", "tenor-sax", "baritone-sax",
            "piccolo-trumpet", "double-bass-trombone", "euphonium", "horn-bb",
            "piccolo", "bass-flute", "bass-clarinet", "english-horn", "contrabassoon",
            "violin", "viola", "cello", "double-bass",
        ):
            self.assertIn(f"'{key}'", JS)
        self.assertIn("showInstrumentArtwork", JS)
        self.assertIn("object-fit:contain", HTML)

    def test_live_controls_have_real_behaviour(self):
        self.assertIn('id="recording-manager"', HTML)
        self.assertIn("nativeEvent('showRecordings')", JS)
        self.assertNotIn('id="wind-status-text"', HTML)
        self.assertIn('class="sidebar-status" role="button"', HTML)
        self.assertIn('id="tone-style-switcher"', HTML)
        self.assertIn('id="tone-style-prev"', HTML)
        self.assertIn('id="tone-style-next"', HTML)
        self.assertIn('id="tone-style-select"', HTML)
        self.assertIn("toneStyleLibrary", JS)
        self.assertIn('data-library="swam"', HTML)
        self.assertIn('data-library="kong"', HTML)
        self.assertIn("中国民乐 · 空音", HTML)
        self.assertIn("kongPresets", JS)
        self.assertNotIn('id="favorite-current"', HTML)
        self.assertNotIn("fengyin-favorite-instruments-v1", JS)
        self.assertIn("document.body.classList.add('video-playing')", JS)
        self.assertIn("document.body.classList.remove('video-playing')", JS)

    def test_performance_transpose_reverb_and_technique_controls_are_live(self):
        for control_id in ("transpose-key", "performance-key", "performance-reverb", "technique-dialog"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertNotIn('id="technique-settings"',HTML)
        self.assertIn('电吹管需设C调', HTML)
        self.assertIn("nativeEvent('setKeyTranspose'", JS)
        self.assertIn("请先将电吹管上的调值设置为 C 调", HTML)
        self.assertNotIn("beginKeyCalibration", JS)
        self.assertIn("nativeEvent('setPerformanceReverb'", JS)
        self.assertIn("nativeEvent('beginTechniqueLearn'", JS)
        self.assertIn("nativeEvent('setTechniqueConfiguration'", JS)
        self.assertIn("techniqueId", JS)
        action_bar = HTML.split('<div class="action-bar glass">', 1)[1].split('</div>\n        </div>', 1)[0]
        self.assertIn('id="transpose-key"', action_bar)
        self.assertIn('id="performance-reverb"', action_bar)
        instrument_heading = HTML.split('<div class="instrument-heading">', 1)[1].split('</div></div>', 1)[0]
        self.assertNotIn('id="transpose-key"', instrument_heading)

    def test_smart_adapter_ui_uses_global_technique_roles(self):
        for control_id in ("adapter-device-name", "adapter-match", "adapter-inline-guide",
                           "adapter-technique-grid"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertIn('data-adapter-mode="hardware"', HTML)
        self.assertIn('data-adapter-mode="breath"', HTML)
        self.assertIn("beginGuidedMatch", JS)
        self.assertIn('id="guided-match"', HTML)
        self.assertIn("mergeBackendTechniquePlan", JS)
        technique_controls = JS.split("function renderTechniqueMappings(", 1)[1].split("function startTechniqueLearning(", 1)[0]
        adapter_controls = JS.split("function renderAdapterTechniqueGrid(", 1)[1].split("function setAdapterMatchPhase(", 1)[0]
        for controls in (technique_controls, adapter_controls):
            self.assertIn("button.addEventListener('click'", controls)
            self.assertNotIn("button.addEventListener('pointerup'", controls)
        self.assertIn("当前电吹管全局设置", HTML)
        self.assertIn("映射一次，切换乐器继续使用", HTML)
        self.assertIn("technique.roles.v2.", (ROOT / "native" / "Source" / "MidiInputService.cpp").read_text(encoding="utf-8"))

    def test_smart_audio_optimisation_is_removed(self):
        self.assertNotIn('smart-audio', HTML + JS)
        self.assertNotIn('smart-badge', HTML + JS)
        self.assertNotIn('setSmartOptimisation', JS)
        dsp = (ROOT / 'native/Source/MasterOutputService.cpp').read_text(encoding='utf-8')
        header = (ROOT / 'native/Source/MasterOutputService.h').read_text(encoding='utf-8')
        main = (ROOT / 'native/Source/MainComponent.cpp').read_text(encoding='utf-8')
        self.assertNotIn('automaticTrim', dsp + header)
        self.assertNotIn('SmartOptimisation', main + header)
        self.assertNotIn('settings.toneBias', dsp)
        self.assertIn('value * compressorGain * smoothedOutputGain', dsp)

    def test_instrument_art_uses_independent_images_without_distortion(self):
        self.assertIn('object-fit:contain', HTML)
        self.assertIn("'soprano-sax':'instrument_soprano_sax.png'", JS)
        self.assertIn("picture.src = `../assets/instruments/${artwork}`", JS)
        self.assertIn('id="instrument-picture" alt="当前加载的乐器" hidden', HTML)
        self.assertNotIn('instrument-saxophones.png', JS)
        for filename in ("instrument_soprano_sax.png", "instrument_trumpet.png",
                         "instrument_flute.png", "instrument_violin.png"):
            self.assertTrue((ROOT / "assets" / "instruments" / filename).is_file())

    def test_preset_navigation_waits_for_success(self):
        self.assertIn("presetLoadResult", JS)
        self.assertIn("pluginLoadResult", JS)
        self.assertIn("if (!result.success)", JS)

    def test_drafts_are_managed_only_in_tuner_workspace(self):
        render_body = JS.split("function renderPresets()", 1)[1].split("renderPresets();", 1)[0]
        self.assertNotIn("scanCard", render_body)
        self.assertIn('data-studio-delete=', JS)
        self.assertIn("filter(({preset})=>preset.customTone)", JS)
        self.assertIn("if (page === 'chain' && !studioUnlocked)", JS)

    def test_installed_plugins_and_custom_variants_share_instrument_cards(self):
        self.assertIn("const pluginIndex=availableInstruments.findIndex", JS)
        self.assertIn('class="instrument-preset-card compact', JS)
        self.assertNotIn("data-action=\"edit-custom\"", JS)
        self.assertIn("id:`builtin:${tone.id}`", JS)
        self.assertIn("nativeEvent('editPreset',{index})", JS)
        self.assertIn("nativeEvent('saveCustomPreset'", JS)

    def test_sound_plan_page_is_compact_and_exposes_rescan(self):
        sound_page = HTML.split('id="page-sounds"', 1)[1].split('id="page-chain"', 1)[0]
        self.assertNotIn('id="restore-tone-order"', sound_page)
        self.assertNotIn('data-action="scan-sounds"', JS)
        self.assertIn("if(p.studioDraft || !p.published) return", JS)
        self.assertNotIn('data-action="scan-folder"', JS)
        self.assertNotIn('class="plugin-original-name"', JS)
        self.assertIn('class="delete-tone"', JS)
        self.assertIn('.preset-grid{grid-template-columns:repeat(3,minmax(280px,1fr))', HTML)
        self.assertIn('toneCardGrid.setPointerCapture(event.pointerId)', JS)
        self.assertNotIn("nativeEvent('reorderInstrumentCards'", JS)

    def test_global_header_has_dynamic_greeting_and_no_duplicate_page_titles(self):
        self.assertIn('id="time-greeting"', HTML)
        self.assertIn('function updateTimeGreeting', JS)
        self.assertNotIn('更好用的智能软音源平台', HTML)
        self.assertNotIn('公众号：风吟软音源', HTML)
        self.assertIn('.app-shell{position:relative;z-index:1;grid-template-columns:220px 1fr}', HTML)
        for page_id, title in (("page-chain", "定制音色"), ("page-audio", "声音设置"), ("page-settings", "软件设置")):
            page = HTML.split(f'id="{page_id}"', 1)[1].split('</section>', 1)[0]
            self.assertNotIn(f'<h2>{title}</h2>', page)

    def test_release_version_is_consistent(self):
        cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
        build_script = (ROOT / "scripts" / "build-windows.ps1").read_text(encoding="utf-8")
        match = re.search(r"project\(FengYin VERSION (\d+\.\d+\.\d+)", cmake)
        self.assertIsNotNone(match)
        version = match.group(1)
        self.assertIn(f'$Version = "{version}"', build_script)
        self.assertIn(f"风吟 {version}", JS)
        self.assertIn(f"风吟 {version}", HTML)

    def test_professional_settings_save_a_separate_named_plan(self):
        for control_id in ("tone-expert", "expert-confirm-dialog", "expert-dialog", "preset-name-dialog",
                           "save-expert", "preset-name-input"):
            self.assertIn(f'id="{control_id}"', HTML)
        self.assertIn("保存为我的方案", HTML)
        self.assertIn("nativeEvent('previewCustomTone'", JS)
        self.assertIn("nativeEvent('cancelCustomTone')", JS)
        self.assertNotIn('选择音源系列后，下方直接展示全部乐器', HTML)

    def test_only_one_lower_stage_container_exists(self):
        self.assertEqual(1, HTML.count('id="lower-stage"'))

    def test_html_container_tags_are_balanced(self):
        self.assertEqual(len(re.findall(r'<div(?:\s|>)', HTML)), HTML.count('</div>'))

    def test_plugin_manager_rows_have_explicit_layout(self):
        self.assertIn('.plugin-manager>#instrument-load-state{grid-area:2/2/3/4}', HTML)
        self.assertIn('.plugin-manager>label[for="effect-select"]{grid-area:3/1}', HTML)
        self.assertIn('.plugin-manager>#effect-load-state{grid-area:4/2/5/4}', HTML)
        self.assertEqual(HTML.count('{'), HTML.count('}'))


if __name__ == "__main__":
    unittest.main()
