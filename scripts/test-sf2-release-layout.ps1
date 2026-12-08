param([Parameter(Mandatory=$true)][string]$PackageDir,[Parameter(Mandatory=$true)][string]$EvidenceDir,[Parameter(Mandatory=$true)][string]$Version)
$ErrorActionPreference='Stop'
$Actual=Join-Path $EvidenceDir 'actual-application'
$Neutral=Join-Path $EvidenceDir 'neutral-working-directory'
New-Item -ItemType Directory -Force -Path $Actual,$Neutral | Out-Null
Copy-Item -LiteralPath (Join-Path $PackageDir 'FengYin.exe') -Destination $Actual -Force
# Both scans must be able to start the real host. Only FluidSynth is varied.
foreach ($Runtime in ('sherpa-onnx-c-api.dll', 'onnxruntime.dll', 'onnxruntime_providers_shared.dll')) {
    Copy-Item -LiteralPath (Join-Path $PackageDir $Runtime) -Destination $Actual -Force
}
New-Item -ItemType Directory -Force -Path (Join-Path $Actual 'components') | Out-Null
Copy-Item -LiteralPath (Join-Path $PackageDir 'components\SF2') -Destination (Join-Path $Actual 'components\SF2') -Recurse -Force
$Plugin=Join-Path $Actual 'components\SF2\FengYin SF2.vst3'
function Scan([string]$Name) {
    $Report=Join-Path $Actual ($Name+'.xml')
    $Process=Start-Process -FilePath (Join-Path $Actual 'FengYin.exe') -ArgumentList ('--scan-plugin "'+$Plugin+'" "'+$Report+'"') -WorkingDirectory $Neutral -PassThru
    if (-not $Process.WaitForExit(45000)) {$Process.Kill();throw "Actual packaged application SF2 scan '$Name' timed out"}
    if ($Process.ExitCode -ne 0) {throw "Actual packaged application SF2 scan '$Name' exited with code $($Process.ExitCode)"}
    if (-not (Test-Path -LiteralPath $Report)) {throw 'No actual packaged application scan report'}
    return [xml](Get-Content -LiteralPath $Report -Raw -Encoding UTF8)
}
$Before=Scan 'missing-dependency'
if ($Before.PLUGIN_SCAN.validation -ne 'complete') {throw 'Missing host DLL negative control did not complete'}
if (@($Before.PLUGIN_SCAN.PLUGIN | Where-Object {$_.name -eq 'FengYin SF2'}).Count) {throw 'Missing host DLL negative control unexpectedly passed'}
Copy-Item -LiteralPath (Join-Path $PackageDir 'libfluidsynth-3.dll') -Destination $Actual -Force
$After=Scan 'complete-layout'
$Valid=@($After.PLUGIN_SCAN.PLUGIN | Where-Object {$_.name -eq 'FengYin SF2' -and $_.isInstrument -eq '1' -and $_.version -eq $Version})
if ($After.PLUGIN_SCAN.validation -ne 'complete' -or $Valid.Count -ne 1) {throw "Actual $Version application/private SF2 installed layout discovery failed"}
@{version=$Version;actualApplicationSHA256=(Get-FileHash (Join-Path $Actual 'FengYin.exe') -Algorithm SHA256).Hash;missingDependencyRejected=$true;privateComponentDetected=$true} | ConvertTo-Json | Set-Content (Join-Path $EvidenceDir 'installed-layout.json') -Encoding UTF8
Write-Host "Actual packaged $Version EXE and private SF2: isolated missing dependency negative and complete-layout scan passed."
