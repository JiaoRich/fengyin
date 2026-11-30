$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Disposable Windows runner required.' }
$repo = (Resolve-Path '.').Path.Replace('\','/')
$work = New-Item -Type Directory "$env:RUNNER_TEMP/route-check"
@"
cmake_minimum_required(VERSION 3.20)
project(InstallerRoute LANGUAGES CXX)
add_executable(FengYinAudioWatchdog WIN32 "$repo/audio-engine/windows/AudioWatchdogMain.cpp" "$repo/audio-engine/windows/DefaultEndpointRouter.cpp")
target_compile_features(FengYinAudioWatchdog PRIVATE cxx_std_20)
target_compile_options(FengYinAudioWatchdog PRIVATE /utf-8)
target_compile_definitions(FengYinAudioWatchdog PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(FengYinAudioWatchdog PRIVATE ole32 shell32 propsys)
"@ | Set-Content -Encoding utf8 "$work/CMakeLists.txt"
cmake -S $work -B "$work/build" -A x64
if ($LASTEXITCODE) { throw 'Configure failed' }
cmake --build "$work/build" --config Release
if ($LASTEXITCODE) { throw 'Compile failed' }
Start-Service AudioEndpointBuilder,Audiosrv
$exe = "$work/build/Release/FengYinAudioWatchdog.exe"
$journal = "$env:LOCALAPPDATA/FengYin/audio-route-recovery.bin"
if (Test-Path $journal) { throw 'Expected a fresh CI account.' }
foreach ($operation in @('--snapshot-install','--snapshot-install','--recover-only','--recover-only')) {
    $process = Start-Process $exe -ArgumentList $operation -Wait -PassThru
    Write-Host "$operation result $($process.ExitCode); saved=$(Test-Path $journal)"
    if ($process.ExitCode -ne 0 -or ((Test-Path $journal) -ne ($operation -eq '--snapshot-install'))) {throw 'Route preservation failed.'}
}
Get-Content "$env:LOCALAPPDATA/FengYin/audio-route-recovery.log" -Tail 4
