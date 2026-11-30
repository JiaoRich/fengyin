param([Parameter(Mandatory=$true)][string]$ProjectRoot,[Parameter(Mandatory=$true)][string]$PackageDir)
$ErrorActionPreference = 'Stop'
$Source = Join-Path $ProjectRoot 'assets\sf2'
$Catalog = @(Get-Content -LiteralPath (Join-Path $Source 'catalog.json') -Raw -Encoding UTF8 | ConvertFrom-Json)
if ($Catalog.Count -ne 9) { throw 'Expected nine reviewed SF2 resources' }
$Destination = Join-Path $PackageDir 'sf2-resources'
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
foreach ($Tone in $Catalog) {
    $Resource = $Tone.resource
    if ($Resource.sha256 -notmatch '^[0-9a-f]{64}$' -or $Resource.file -cne ($Resource.sha256 + '.sf2')) { throw 'SF2 manifest filename invalid' }
    $File = Join-Path $Source $Resource.file
    if ((Get-Item -LiteralPath $File).Length -ne [long]$Resource.bytes -or (Get-FileHash -LiteralPath $File -Algorithm SHA256).Hash.ToLowerInvariant() -cne $Resource.sha256) { throw "SF2 resource mismatch: $($Tone.id)" }
    Copy-Item -LiteralPath $File -Destination (Join-Path $Destination $Resource.file) -Force
}
Write-Host 'Verified and staged all nine submitted SF2 resources for C:\fengyin\SF2.'
