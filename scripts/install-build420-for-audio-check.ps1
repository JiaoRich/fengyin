$ErrorActionPreference = 'Stop'
$out = New-Item -ItemType Directory -Force -Path 'external-reverb-installer-test'
foreach ($service in @('AudioEndpointBuilder', 'Audiosrv')) {
    Start-Service -Name $service
    (Get-Service -Name $service).WaitForStatus('Running', [TimeSpan]::FromSeconds(20))
}
$setup = @(Get-ChildItem -LiteralPath 'dist/installer' -File -Filter '*.exe')
if ($setup.Count -ne 1) { throw 'Expected one installer' }
$hash = (Get-FileHash -LiteralPath $setup[0].FullName -Algorithm SHA256).Hash.ToLowerInvariant()
if ($hash -ne 'a541f47c9e097d8616e7642fc84790dfda4a8aa8a30f99564e328a28b0d8154a') { throw 'Wrong build420 EXE' }
$name = $setup[0].BaseName -replace '-1\.3\.1-Windows-x64$', ''
$exe = Join-Path (Join-Path $env:ProgramFiles $name) 'FengYin.exe'
$log = Join-Path $out.FullName 'installation.log'
$setupArguments = "/SP- /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`""
$process = Start-Process -FilePath $setup[0].FullName -ArgumentList $setupArguments -PassThru
if (-not $process.WaitForExit(360000) -or $process.ExitCode -notin @(0, 3010) -or !(Test-Path -LiteralPath $exe)) {
    throw 'Build420 did not install successfully.'
}
"FENGYIN_CI_INSTALLED_EXE=$exe" >> $env:GITHUB_ENV
$devices = @(Get-PnpDevice -Class AudioEndpoint -PresentOnly -ErrorAction SilentlyContinue | Select-Object Status, FriendlyName)
[ordered]@{installerSha256=$hash; audioEndpoints=$devices} | ConvertTo-Json -Depth 4 |
    Set-Content -Encoding UTF8 (Join-Path $out.FullName 'result.json')
