# Exercise the same setup executable that will be delivered, on a disposable Windows runner.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Run this check on a disposable Windows job.' }

# Windows Server runners start with both desktop audio services stopped.
foreach ($service in @('AudioEndpointBuilder','Audiosrv')) {
    Start-Service -Name $service -ErrorAction Stop
    (Get-Service -Name $service).WaitForStatus('Running',[TimeSpan]::FromSeconds(30))
}
$setups = @(Get-ChildItem -LiteralPath 'dist/installer' -File -Filter '*.exe')
if ($setups.Count -ne 1) { throw 'Expected one final installer.' }
$setup = $setups[0]
if ($setup.BaseName -notmatch '^(?<product>.+)-(?<version>[0-9]+\.[0-9]+\.[0-9]+)-Windows-x64$') { throw 'Unexpected installer name.' }
if ((Get-FileHash -LiteralPath $setup.FullName).Hash -ne 'b07e5d99e853ca1b82c6c77a5579bf86bcc9e36cd6c26928dd412ea4e8a86c23') { throw 'Unexpected diagnostic baseline.' }
$app = Join-Path $env:ProgramFiles $Matches.product
$version = $Matches.version
if (Test-Path -LiteralPath $app) { throw "Expected a fresh program directory: $app" }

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
if (!$process.HasExited -or $process.ExitCode -notin @(0, 3010)) { throw "Setup did not complete successfully: $($process.ExitCode)" }

Write-Host "Setup exit $($process.ExitCode). Inspect actual post-install outcome."
Get-Content -LiteralPath $log -Tail 32
Get-ChildItem "$env:ProgramData/FengYin/InstallLogs" -Filter '*.txt' -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_.Name; Get-Content -LiteralPath $_.FullName -Tail 4 }
if(!(Test-Path -LiteralPath (Join-Path $app 'dependencies-generation.txt'))) {
    $watchdog=Join-Path $app 'FengYinAudioWatchdog.exe'
    $probe=Start-Process -FilePath $watchdog -ArgumentList '--snapshot-install' -WorkingDirectory $app -PassThru -Wait
    Write-Host "Direct snapshot exit = $($probe.ExitCode), hex = $($probe.ExitCode.ToString('X8'))"
    Get-ChildItem -LiteralPath $app -File | Where-Object {$_.Extension -in @('.dll','.exe')} | Select-Object Name,Length | Format-Table
    foreach ($folder in @("$env:LOCALAPPDATA/FengYin","$env:SystemRoot/System32/config/systemprofile/AppData/Local/FengYin")) {
        $recovery=Join-Path $folder 'audio-route-recovery.log'
        if(Test-Path $recovery) { Write-Host "Watchdog result at $folder"; Get-Content $recovery -Tail 5}
    }
    Get-WinEvent -FilterHashtable @{LogName='Application';StartTime=(Get-Date).AddMinutes(-10);Id=1000,1001,1026} -ErrorAction SilentlyContinue | Where-Object {$_.Message -match 'FengYinAudioWatchdog'} | Select-Object -First 2 -ExpandProperty Message
}
$journal=Join-Path $env:LOCALAPPDATA 'FengYin/audio-route-recovery.log'
if(Test-Path $journal){Get-Content -LiteralPath $journal -Tail 6}
Get-Service Audiosrv,AudioEndpointBuilder | Select-Object Name,Status,StartType | Format-Table
$exe = Get-Item -LiteralPath (Join-Path $app 'FengYin.exe')
if ($exe.VersionInfo.FileVersion -notlike "$version*") { throw "Wrong installed application version: $($exe.VersionInfo.FileVersion)" }
foreach ($relative in @('dependencies-generation.txt', 'components/SF2/FengYin SF2.vst3/Contents/x86_64-win/FengYin SF2.vst3')) {
    if (!(Test-Path -LiteralPath (Join-Path $app $relative) -PathType Leaf)) { throw "Missing installed file: $relative" }
}
if (Test-Path -LiteralPath (Join-Path $app 'components/KeySpace/KeySpace-1.0.4-Setup.exe')) { throw 'Unexpected bundled KeySpace setup.' }

$tones = Get-Content -LiteralPath 'assets/sf2/catalog.json' -Raw -Encoding UTF8 | ConvertFrom-Json
if ($tones.Count -ne 9) { throw 'Expected nine bundled SF2 sources.' }
foreach ($tone in $tones) {
    $path = Join-Path 'C:/fengyin/SF2' $tone.resource.file
    if ((Get-FileHash -LiteralPath $path).Hash -ne $tone.resource.sha256) { throw "Installed sample mismatch: $($tone.id)" }
}
$env:PYTHONIOENCODING='utf-8'
python scripts/test_release_catalogue_windows.py $exe.FullName tested-application
if ($LASTEXITCODE) { throw 'Actual installed UI failed.' }
Write-Host "Verified installed $($exe.Name), exact SF2 samples and completed prerequisites."
