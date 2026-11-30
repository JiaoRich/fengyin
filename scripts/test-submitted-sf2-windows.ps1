# Independent Windows validation while speech assets are being regenerated.
# This does not skip or replace the final full-release Python/native gates.
$ErrorActionPreference='Stop'
# Native stderr warnings are not exit failures. Every native exit code below
# is still checked; PowerShell exceptions remain terminating.
$PSNativeCommandUseErrorActionPreference=$false
$env:PYTHONUTF8='1'
$Root=Split-Path -Parent $PSScriptRoot
$Build=Join-Path $Root 'build-submitted-sf2'
function Checked([string]$Label,[scriptblock]$Action) {
    & $Action
    if($LASTEXITCODE -ne 0){throw "$Label failed: $LASTEXITCODE"}
}
Checked 'VC prerequisite' { & "$PSScriptRoot/test-vc-runtime.ps1" }
Checked 'Actual official KeySpace' { & "$PSScriptRoot/test-keyspace-install.ps1" }
Checked 'Actual Fresh Air' { & "$PSScriptRoot/test-fresh-air-install.ps1" }
Checked 'Actual Pro-R2' { & "$PSScriptRoot/test-fabfilter-install.ps1" }
Checked 'Pinned private VLC configure dependency' {python "$PSScriptRoot/prepare_vlc.py" "$Root/third_party/vlc"}
Checked 'Pinned recording configure dependency' {python "$PSScriptRoot/prepare_audio_recording.py" "$Root/third_party/recording"}
Checked 'Pinned WebView2 SDK' {nuget install Microsoft.Web.WebView2 -Version 1.0.3485.44 -OutputDirectory "$Root/third_party/nuget-packages" -NonInteractive}
Checked 'Configure exact production host/SF2' {cmake -S $Root -B $Build -G 'Visual Studio 17 2022' -A x64 "-DJUCE_WEBVIEW2_PACKAGE_LOCATION=$Root/third_party/nuget-packages"}
Checked 'Build exact production host/SF2 and package tests' {cmake --build $Build --config Release --target FengYinDjHostTests FengYinStudioTests FengYinSf2VoiceTests --parallel 4}
Checked 'Native complete-state/MIDI/isolated SF2 regressions' {ctest --test-dir $Build -C Release -R '^(dj_production_host_state_routes|tone_studio_chain_package|sf2_voice_pcm)$' --output-on-failure}
try {
    $env:FENGYIN_SF2_SUBMITTED=$Root
    $env:FENGYIN_SF2_LEVELS_DIR=Join-Path $Root 'sf2-level-evidence'
    if(Test-Path "$Root/assets/sf2/levels-149.json"){$env:FENGYIN_SF2_LEVELS_BOUNDED='1'}
    $env:FENGYIN_SF2_TEST_REVERB=(Get-Content "$Root/fabfilter-install-test/first.json" -Raw | ConvertFrom-Json).plugin
    Remove-Item Env:FENGYIN_SF2_SUBMITTED_DRY_ONLY -ErrorAction SilentlyContinue
    Checked 'All nine exact SF2 states, actual serial effects, first note and package reload' {
        & (Join-Path $Build 'Release/FengYinDjHostTests.exe') --sf2 (Join-Path $Build 'FengYinSF2_artefacts/Release/VST3/FengYin SF2.vst3') (Join-Path $Build 'sf2-fixture.sf2')
    }
} finally {
    Remove-Item Env:FENGYIN_SF2_SUBMITTED,Env:FENGYIN_SF2_TEST_REVERB,Env:FENGYIN_SF2_LEVELS_DIR,Env:FENGYIN_SF2_LEVELS_BOUNDED -ErrorAction SilentlyContinue
}
Write-Host 'All nine submitted SF2 packages passed actual Windows production Host/effect/state/PCM checks. This is not a complete installer or customer hardware acceptance.'
