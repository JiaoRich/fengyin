$ErrorActionPreference='Stop'
if($env:GITHUB_ACTIONS -ne 'true'){throw 'Disposable runner required'}
$vc=Join-Path $env:RUNNER_TEMP 'FengYin tests/vc'
$fx=Join-Path $env:ProgramFiles '风吟/components/FabFilter'
$env:FENGYIN_FX_CHECK=$fx
./scripts/prepare-vc-runtime.ps1 -DestinationDirectory $vc
./scripts/prepare-fabfilter.ps1 -Destination $fx
$windowsPS=Join-Path $env:WINDIR 'system32/WindowsPowerShell/v1.0/powershell.exe'
$batch=Join-Path $env:RUNNER_TEMP 'launch-installed-components.cmd'
$context=@"
@echo off
"$windowsPS" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$vc\Install-VCRuntime.ps1" -PackageDirectory "$vc"
if errorlevel 1 exit /b %errorlevel%
"$windowsPS" -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%FENGYIN_FX_CHECK%\Install-FabFilter.ps1" -PackageDirectory "%FENGYIN_FX_CHECK%" -EvidenceFile "%FENGYIN_FX_CHECK%\ran.json"
exit /b %errorlevel%
"@
Set-Content -LiteralPath $batch -Value $context -Encoding ascii
Set-Location "$env:WINDIR/System32/WindowsPowerShell/v1.0"
$env:PSModulePath=Join-Path $PSHOME 'Modules'
& $env:ComSpec /d /c $batch
if($LASTEXITCODE -ne 0){throw "Forwarded PowerShell 7 environment failed: $LASTEXITCODE"}
if(!(Test-Path -LiteralPath "$fx/ran.json")){throw 'Missing actual plugin installation report'}
Get-Content -LiteralPath "$fx/ran.json"
Get-ChildItem "$env:ProgramData/FengYin/InstallLogs" -Filter 'vc-runtime*.json' | Get-Content
