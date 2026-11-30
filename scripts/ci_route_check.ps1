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
$app = Join-Path $env:ProgramFiles '风吟'
if(Test-Path $app){throw 'Fresh app directory expected.'}
$pkg = New-Item -ItemType Directory "$work/package"
./scripts/prepare-fresh-air.ps1 -Destination "$pkg/components/Fresh Air"
./scripts/prepare-fabfilter.ps1 -Destination "$pkg/components/FabFilter"
./scripts/prepare-vc-runtime.ps1 -DestinationDirectory "$pkg/components/VC-Runtime"
$magic = Get-Item 'assets/components/magic.CURVE-1.0.2-Windows-Setup.exe'
if((Get-FileHash $magic).Hash -ne '5AEBF446018D5F8FCE87F332E9D8A01194A98E02536DE132BF1C64939417BDBD'){throw 'Unexpected EQ binary'}
New-Item -ItemType Directory "$pkg/components/magic.CURVE" | Out-Null
Copy-Item $magic "$pkg/components/magic.CURVE"
Copy-Item $exe $pkg
$source = Get-Content -LiteralPath 'installer/FengYin.iss' -Raw -Encoding UTF8
$code = $source.Substring($source.IndexOf('[Code]'))
if (!$code.Contains('GetCustomSetupExitCode') -or !$code.Contains('Dependency generation marker written')) {throw 'Production setup code missing.'}
$iss = "$work/chain.iss"
@"
[Setup]
AppName=FengYin setup component test
AppVersion=1
DefaultDirName=$app
OutputDir=$work
OutputBaseFilename=chain
Uninstallable=no
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=none
[Files]
Source: "$pkg\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
$code
"@ | Set-Content -Encoding utf8BOM $iss
$iscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6/ISCC.exe'
if(!(Test-Path $iscc)){choco install innosetup --yes --no-progress}
& $iscc $iss
if ($LASTEXITCODE) { throw 'Build of installer component chain failed.' }
$log="$work/chain.log"
$p=Start-Process "$work/chain.exe" -ArgumentList "/SP- /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`"" -PassThru
try{
    if(!$p.WaitForExit(220000)){ Get-Process | Where-Object MainWindowTitle | Select-Object ProcessName,MainWindowTitle; throw 'Component chain exceeded time budget.' }
    $p.Refresh()
    if($p.ExitCode -notin @(0,3010)){throw "Unexpected installer result $($p.ExitCode)"}
    $mark=(Get-Content -LiteralPath "$app/dependencies-generation.txt" -Raw).Trim()
    if($mark -notmatch '^\d{14}$'){throw 'Missing actual dependency generation.'}
    Write-Host "Complete production post-install chain, timestamp $mark."
} finally { if(Test-Path $log){Get-Content $log -Tail 32} }
