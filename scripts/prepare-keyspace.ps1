param([Parameter(Mandatory=$true)][string]$Destination)
$ErrorActionPreference='Stop'
$Source=Join-Path $PSScriptRoot '../assets/components/KeySpace'
$Expected=@{
    'Setup KeySpace v1.0.1.exe'='9C6CC33CB82A6DC87EE21094ADFC76682723C2151526BDD72176B07E63EFA776'
    'R2R System v1.5.3.exe'='8B8A9327104DDEE27076EF8B14C05004AF78F1C9590C684D217B0682DD34A06F'
}
foreach ($Name in $Expected.Keys) {
    if ((Get-FileHash -LiteralPath (Join-Path $Source $Name) -Algorithm SHA256).Hash -ne $Expected[$Name]) {throw "User-supplied KeySpace component hash mismatch: $Name"}
}
New-Item -ItemType Directory -Force -Path $Destination | Out-Null
foreach ($Name in $Expected.Keys) {Copy-Item -LiteralPath (Join-Path $Source $Name) -Destination (Join-Path $Destination $Name) -Force}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../installer/Install-KeySpace.ps1') -Destination $Destination -Force
Copy-Item -LiteralPath (Join-Path $Source 'components.json') -Destination $Destination -Force
