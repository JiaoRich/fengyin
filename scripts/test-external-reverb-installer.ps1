$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Run on a disposable Windows runner.' }

foreach ($service in @('AudioEndpointBuilder', 'Audiosrv')) {
    Start-Service -Name $service
    (Get-Service -Name $service).WaitForStatus('Running', [TimeSpan]::FromSeconds(30))
}

$setups = @(Get-ChildItem -LiteralPath 'dist/installer' -File -Filter '*.exe')
if ($setups.Count -ne 1) { throw 'Expected one FengYin installer.' }
$setup = $setups[0]
$installerHash = (Get-FileHash -LiteralPath $setup.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
if ($installerHash -ne $env:FENGYIN_EXPECTED_INSTALLER_SHA256) {
    throw 'Downloaded installer SHA-256 does not match the selected release candidate.'
}
if ($setup.BaseName -notmatch '^(?<product>.+)-(?<version>[0-9]+\.[0-9]+\.[0-9]+)-Windows-x64$') {
    throw 'Unexpected installer name.'
}
$app = Join-Path $env:ProgramFiles $Matches.product
$version = $Matches.version
$results = New-Item -ItemType Directory -Path 'external-reverb-installer-test' -Force
$vst3 = Join-Path $env:CommonProgramFiles 'VST3'
$sharedReverb = @(
    (Join-Path $vst3 'FabFilter Pro-R 2.vst3'),
    (Join-Path $vst3 'FabFilter\FabFilter Pro-R 2.vst3'),
    (Join-Path $env:LOCALAPPDATA 'Programs\Common\VST3\FabFilter Pro-R 2.vst3'),
    (Join-Path $env:LOCALAPPDATA 'Programs\Common\VST3\FabFilter\FabFilter Pro-R 2.vst3')
)
$logFile = Join-Path $env:ProgramData 'FengYin\InstallLogs\FabFilter-Pro-R-2.txt'
$legacyDirectory = Join-Path $app 'components\FabFilter'
if ((Test-Path -LiteralPath $app) -or ($sharedReverb | Where-Object { Test-Path -LiteralPath $_ })) {
    throw 'Expected a clean system without FengYin and Pro-R 2.'
}

function Invoke-FengYinSetup([string]$Name) {
    $log = Join-Path $results.FullName ($Name + '.log')
    $process = Start-Process -FilePath $setup.FullName -ArgumentList "/SP- /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`"" -PassThru
    if (-not $process.WaitForExit(360000)) { throw "Setup timed out during $Name." }
    if ($process.ExitCode -notin @(0, 3010)) {
        Get-Content -LiteralPath $log -Tail 18
        throw "Setup failed during $Name with code $($process.ExitCode)."
    }
    $installed = Get-Item -LiteralPath (Join-Path $app 'FengYin.exe')
    if ($installed.VersionInfo.FileVersion -notlike "$version*") {
        throw "Unexpected installed version $($installed.VersionInfo.FileVersion)."
    }
}

Invoke-FengYinSetup 'clean-install'
if (($sharedReverb | Where-Object { Test-Path -LiteralPath $_ }) -or
    (Test-Path -LiteralPath $legacyDirectory) -or (Test-Path -LiteralPath $logFile)) {
    throw 'Clean installation added or invoked FabFilter.'
}

# Model the old application's exact installed bootstrap names. Keep an unrelated
# file beside them to verify that cleanup is not recursive.
$null = New-Item -ItemType Directory -Path $legacyDirectory -Force
$removedNames = @('ffpror206x64.exe','Install-FabFilter.ps1','verified-source.json','License-note.txt')
foreach ($name in $removedNames) {
    Set-Content -LiteralPath (Join-Path $legacyDirectory $name) -Value 'Windows upgrade fixture'
}
$kept = Join-Path $legacyDirectory 'customer-file.txt'
Set-Content -LiteralPath $kept -Value 'Keep this file during the upgrade'
$keptHash = (Get-FileHash -LiteralPath $kept).Hash

# A vendor-signed dependency is installed separately, outside the delivery package.
& (Join-Path $PSScriptRoot 'test-fabfilter-install.ps1')
$fixture = Get-Content -LiteralPath 'fabfilter-install-test/first.json' -Raw | ConvertFrom-Json
$pluginHash = (Get-FileHash -LiteralPath $fixture.plugin).Hash
$logHash = (Get-FileHash -LiteralPath $logFile).Hash
Invoke-FengYinSetup 'upgrade-with-separately-installed-pro-r'
foreach ($name in $removedNames) {
    if (Test-Path -LiteralPath (Join-Path $legacyDirectory $name)) {
        throw "Upgrade left the old bundled file $name."
    }
}
if ((Get-FileHash -LiteralPath $kept).Hash -ne $keptHash -or
    (Get-FileHash -LiteralPath $fixture.plugin).Hash -ne $pluginHash -or
    (Get-FileHash -LiteralPath $logFile).Hash -ne $logHash) {
    throw 'Upgrade changed a user file or the separately installed shared reverb.'
}
[ordered]@{
    installerSha256 = $installerHash
    installedVersion = $version
    cleanInstallWithoutProR2 = $true
    removedLegacyAppFiles = $removedNames
    preservedUnrelatedAppFile = $true
    preservedSharedProR2 = $true
    preservedFabFilterInstallLog = $true
    fixtureVersion = $fixture.version
    fixturePluginSha256 = $pluginHash.ToLowerInvariant()
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $results.FullName 'result.json') -Encoding UTF8
