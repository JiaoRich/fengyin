# Runs after installer checks on the disposable Windows release runner.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_OS -ne 'Windows') {
    throw 'Run this test on a disposable Windows Actions runner.'
}

$temp = Join-Path $env:RUNNER_TEMP 'fabfilter-204-test'
$setup = Join-Path $temp 'ffpror204x64.exe'
$evidence = Join-Path (Get-Location) 'build-windows/evidence/performance-reverb-204'
New-Item -ItemType Directory -Force -Path $temp, $evidence | Out-Null
$sha256 = 'A20F969237165531B5EE939DEB92B23C0FB8BBC8F4A8F6946A1B46E142D3D03B'
curl.exe --fail --silent --show-error --location --retry 2 --max-time 60 `
    'https://www.fabfilter.com/downloads/ffpror204x64.exe' -o $setup
if ($LASTEXITCODE -ne 0 -or (Get-FileHash -LiteralPath $setup -Algorithm SHA256).Hash -ne $sha256) {
    throw 'Official Pro-R 2.04 download did not match its expected SHA-256.'
}
$signature = Get-AuthenticodeSignature -LiteralPath $setup
if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'FabFilter') {
    throw 'Official Pro-R 2.04 installer signature did not validate.'
}

# Save the 2.06 binary used by the full regression so the older installer can copy 2.04.
$proR206 = (Get-Content -LiteralPath 'fabfilter-install-test/first.json' -Raw | ConvertFrom-Json).plugin
Move-Item -LiteralPath $proR206 -Destination (Join-Path $temp 'Pro-R-206.backup')
$process = Start-Process -FilePath $setup -WorkingDirectory $temp -ArgumentList '/Unattended' -PassThru
if (!$process.WaitForExit(180000) -or $process.ExitCode -ne 0) {
    throw 'Official Pro-R 2.04 setup did not complete successfully.'
}

$vst3 = Join-Path $env:CommonProgramW6432 'VST3'
$proR204 = foreach ($name in @('FabFilter/FabFilter Pro-R 2.vst3', 'FabFilter Pro-R 2.vst3')) {
    $candidate = Join-Path $vst3 $name
    if (Test-Path -LiteralPath $candidate -PathType Container) {
        $candidate = Join-Path $candidate 'Contents/x86_64-win/FabFilter Pro-R 2.vst3'
    }
    if (Test-Path -LiteralPath $candidate -PathType Leaf) {
        $version = (Get-Item -LiteralPath $candidate).VersionInfo
        if ($version.FileMajorPart -eq 2 -and $version.FileMinorPart -eq 0 -and $version.FileBuildPart -eq 4) {
            $candidate
        }
    }
}
if (@($proR204).Count -ne 1) { throw 'Expected exactly one installed Pro-R 2.04 VST3.' }
$env:FENGYIN_KEYSPACE_VST3 = (Get-Content -LiteralPath 'keyspace-install-test/installed.json' -Raw | ConvertFrom-Json).plugin
& ./build-windows/Release/FengYinDjHostTests.exe --reverb-plugin $proR204 $evidence
if ($LASTEXITCODE -ne 0) { throw 'Real Pro-R 2.04 preset and audio regression failed.' }
$results = Get-Content -LiteralPath (Join-Path $evidence 'all-69-reverb.json') -Raw | ConvertFrom-Json
$verified = @($results | Where-Object { $_.effect -eq 'Pro-R 2' -and $_.installedVersion -match '^2\.(04|0\.4(\.\d+)?)$' })
if ($verified.Count -ne 63) { throw 'Expected 63 presets verified with the scanned Pro-R 2.04 runtime.' }
Write-Host "Verified $($verified.Count) factory presets with scanned Pro-R 2 version $($verified[0].installedVersion)."
