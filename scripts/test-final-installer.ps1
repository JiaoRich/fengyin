# Exercise the same setup executable that will be delivered, on a disposable Windows runner.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Run this check on a disposable Windows job.' }

# Windows Server CI starts these desktop audio services on demand. Setup must be
# able to capture the user's active endpoints before installing audio components.
foreach ($service in @('AudioEndpointBuilder', 'Audiosrv')) {
    Start-Service -Name $service
    (Get-Service -Name $service).WaitForStatus('Running', [TimeSpan]::FromSeconds(30))
}

$setups = @(Get-ChildItem -LiteralPath 'dist/installer' -File -Filter '*.exe')
if ($setups.Count -ne 1) { throw 'Expected one final installer.' }
$setup = $setups[0]
if ($setup.BaseName -notmatch '^(?<product>.+)-(?<version>[0-9]+\.[0-9]+\.[0-9]+)-Windows-x64$') { throw 'Unexpected installer name.' }
$app = Join-Path $env:ProgramFiles $Matches.product
$version = $Matches.version
if (Test-Path -LiteralPath $app) { throw "Expected a fresh program directory: $app" }

$fabFilterEvidence = Get-Content -LiteralPath 'fabfilter-install-test/first.json' -Raw | ConvertFrom-Json
$proR = $fabFilterEvidence.plugin
$proRHash = (Get-FileHash -LiteralPath $proR -Algorithm SHA256).Hash
$fabFilterLog = Join-Path $env:ProgramData 'FengYin/InstallLogs/FabFilter-Pro-R-2.txt'
$fabFilterLogHash = (Get-FileHash -LiteralPath $fabFilterLog -Algorithm SHA256).Hash

$log = Join-Path $env:RUNNER_TEMP 'fengyin-setup-check.log'
$argsForSetup = "/SP- /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`""
$process = Start-Process -FilePath $setup.FullName -ArgumentList $argsForSetup -PassThru
$deadline = (Get-Date).AddMinutes(10)
while (!$process.HasExited -and (Get-Date) -lt $deadline) {
    if ((Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -SimpleMatch 'Message box (Retry/Cancel)' -Quiet)) {
        Get-Content -LiteralPath $log -Tail 8
        Get-ChildItem "$env:ProgramData/FengYin/InstallLogs" -Filter '*-error.txt' -ErrorAction SilentlyContinue |
            Select-Object -Last 1 | Get-Content -Tail 15
        throw 'Setup requires manual retry on this clean runner.'
    }
    Start-Sleep -Seconds 3
    $process.Refresh()
}
if (!$process.HasExited -or $process.ExitCode -notin @(0, 3010)) {
    Get-Content -LiteralPath $log -Tail 24
    throw "Setup did not complete successfully: $($process.ExitCode)"
}

$exe = Get-Item -LiteralPath (Join-Path $app 'FengYin.exe')
if ($exe.VersionInfo.FileVersion -notlike "$version*") { throw "Wrong installed application version: $($exe.VersionInfo.FileVersion)" }
if (Test-Path -LiteralPath (Join-Path $app 'score-library-path.txt')) { throw 'Silent installation set an unselected score library.' }
foreach ($relative in @('dependencies-generation.txt', 'components/SF2/FengYin SF2.vst3/Contents/x86_64-win/FengYin SF2.vst3')) {
    if (!(Test-Path -LiteralPath (Join-Path $app $relative) -PathType Leaf)) {
        Get-Content -LiteralPath $log -Tail 24
        throw "Missing installed file: $relative"
    }
}
if (Test-Path -LiteralPath (Join-Path $app 'components/KeySpace/KeySpace-1.0.4-Setup.exe')) { throw 'Unexpected bundled KeySpace setup.' }

if (Test-Path -LiteralPath (Join-Path $app 'components/FabFilter')) {
    throw 'FabFilter payload was copied into the installed application.'
}
if ((Get-FileHash -LiteralPath $proR -Algorithm SHA256).Hash -ne $proRHash -or
    (Get-FileHash -LiteralPath $fabFilterLog -Algorithm SHA256).Hash -ne $fabFilterLogHash) {
    throw 'FengYin Setup changed the shared FabFilter component or invoked its previous installer check.'
}


$tones = Get-Content -LiteralPath 'assets/sf2/catalog.json' -Raw -Encoding UTF8 | ConvertFrom-Json
if ($tones.Count -ne 9) { throw 'Expected nine bundled SF2 sources.' }
foreach ($tone in $tones) {
    $path = Join-Path 'C:/fengyin/SF2' $tone.resource.file
    if ((Get-FileHash -LiteralPath $path).Hash -ne $tone.resource.sha256) { throw "Installed sample mismatch: $($tone.id)" }
}
"FENGYIN_CI_INSTALLED_EXE=$($exe.FullName)" >> $env:GITHUB_ENV
$legacyAudioFiles = @(
    'FengYinAudioEngine.exe', 'FengYinAudioWatchdog.exe', 'FengYinDriverSetup.exe',
    'components\ASIO4ALL\ASIO4ALL_2_22.exe', 'components\VB-CABLE\VBCABLE_Setup_x64.exe'
)
foreach ($relative in $legacyAudioFiles) {
    if (Test-Path -LiteralPath (Join-Path $exe.DirectoryName $relative)) {
        throw "Retired audio component is still installed: $relative"
    }
}
Write-Host "Verified installed $($exe.Name), exact SF2 samples and completed prerequisites."
