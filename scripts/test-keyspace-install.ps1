$ErrorActionPreference='Stop'
$Directory=Join-Path (Get-Location) 'keyspace-install-test'
./scripts/prepare-keyspace.ps1 -Destination $Directory
# A corrupt SECOND component must fail preflight before launching the FIRST.
$Bad=Join-Path $Directory 'corrupt-input'
New-Item -ItemType Directory -Force -Path $Bad | Out-Null
Copy-Item -LiteralPath (Join-Path $Directory 'Setup KeySpace v1.0.1.exe') -Destination $Bad -Force
[IO.File]::WriteAllBytes((Join-Path $Bad 'R2R System v1.5.3.exe'),[byte[]](0,1,2,3))
$Log=Join-Path $env:ProgramData 'FengYin\InstallLogs\KeySpace-install.log'
$Before=if(Test-Path -LiteralPath $Log){[IO.File]::ReadAllText($Log)}else{''}
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./installer/Install-KeySpace.ps1 -PackageDirectory $Bad
if ($LASTEXITCODE -eq 0 -or $LASTEXITCODE -eq 3010) {throw 'Corrupt component was incorrectly accepted'}
$After=[IO.File]::ReadAllText($Log)
if ($After.Substring($Before.Length) -match 'Starting ') {throw 'Preflight started an installer before validating both hashes'}
@{corruptSecondRejected=$true;noInstallerStarted=$true} | ConvertTo-Json | Set-Content "$Directory/preflight.json" -Encoding UTF8
& powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./installer/Install-KeySpace.ps1 -PackageDirectory $Directory -EvidenceFile "$Directory/installed.json"
if ($LASTEXITCODE -notin @(0,3010)) {throw 'Actual supplied KeySpace dependency installation failed'}
$Evidence=Get-Content "$Directory/installed.json" -Raw | ConvertFrom-Json
if (-not (Test-Path -LiteralPath $Evidence.plugin)) {throw 'KeySpace VST3 missing after installation'}
if (($Evidence.steps.file -join '|') -cne 'Setup KeySpace v1.0.1.exe|R2R System v1.5.3.exe') {throw 'Incorrect supplied component order'}
Write-Host 'Actual supplied KeySpace prerequisites installed in required order. DSP acceptance follows in the production SF2 Host checks.'
# The installer may legitimately return 3010. The evidence retains that reboot
# request; this verification script has consumed it and completed successfully.
$global:LASTEXITCODE=0
