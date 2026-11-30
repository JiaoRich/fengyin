param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
$Source=Join-Path $PSScriptRoot '../assets/components/KeySpace'
$Expected=@{
    'KeySpace-1.0.4-Setup.exe'='4AC46954360C9E7940FB5F4CD24C957019D3840D925E39B7A9ED84547BD92103'
}
foreach ($Name in $Expected.Keys) {
    if ((Get-FileHash -LiteralPath (Join-Path $Source $Name) -Algorithm SHA256).Hash -ne $Expected[$Name]) {throw "Official KeySpace component hash mismatch: $Name"}
}
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
foreach ($Name in $Expected.Keys) {Copy-Item -LiteralPath (Join-Path $Source $Name) -Destination (Join-Path $Destination $Name) -Force}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../installer/Install-KeySpace.ps1') -Destination $Destination -Force
Copy-Item -LiteralPath (Join-Path $Source 'components.json') -Destination $Destination -Force
