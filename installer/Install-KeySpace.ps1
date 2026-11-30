param([Parameter(Mandatory=$true)][string]$PackageDirectory,[string]$EvidenceFile='')
$ErrorActionPreference='Stop'
$Principal=New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $Principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    try {
        $Elevated=Start-Process -FilePath (Join-Path $PSHOME 'powershell.exe') -Verb RunAs -PassThru -Wait -ArgumentList ('-NoProfile -ExecutionPolicy Bypass -File "'+$PSCommandPath+'" -PackageDirectory "'+$PackageDirectory+'"')
        exit $Elevated.ExitCode
    } catch {Write-Error $_;exit 1}
}
$LogDirectory=Join-Path $env:ProgramData 'FengYin\InstallLogs'
New-Item -ItemType Directory -Force -Path $LogDirectory | Out-Null
$Log=Join-Path $LogDirectory 'KeySpace-install.log'
$Packages=@(
    @{file='KeySpace-1.0.4-Setup.exe'; hash='4AC46954360C9E7940FB5F4CD24C957019D3840D925E39B7A9ED84547BD92103'; name='KeySpace'; version=[version]'1.0.4'}
)
function Write-InstallLog([string]$Message) {
    ([DateTime]::UtcNow.ToString('o')+' '+$Message) | Add-Content -LiteralPath $Log -Encoding UTF8
}
function Find-KeySpace {
    $Root=Join-Path $env:CommonProgramW6432 'VST3'
    if (-not (Test-Path -LiteralPath $Root)) {return $null}
    foreach ($File in Get-ChildItem -LiteralPath $Root -Filter '*KeySpace*.vst3' -File -Recurse) {
        $Stream=[IO.File]::OpenRead($File.FullName)
        try {
            $Reader=New-Object IO.BinaryReader($Stream)
            if ($Reader.ReadUInt16() -ne 0x5a4d) {continue}
            $Stream.Position=0x3c;$Offset=$Reader.ReadInt32();$Stream.Position=$Offset
            if ($Reader.ReadUInt32() -ne 0x4550 -or $Reader.ReadUInt16() -ne 0x8664) {continue}
        } finally {$Stream.Dispose()}
        if ($File.VersionInfo.ProductName -match 'KeySpace') {return $File.FullName}
    }
    return $null
}
$InstallMutex=New-Object Threading.Mutex($false,'Global\FengYin-KeySpace-Install')
$OwnsMutex=$false
$Steps=@()
try {
    try {$OwnsMutex=$InstallMutex.WaitOne(0)} catch [Threading.AbandonedMutexException] {$OwnsMutex=$true}
    if (-not $OwnsMutex) {throw 'Another KeySpace installation is in progress. Finish it before retrying.'}
    # Official vendor download only. Verify both its fixed hash and Windows
    # signature. No third-party activation helper is staged or launched.
    foreach ($Package in $Packages) {
        $Path=Join-Path $PackageDirectory $Package.file
        if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Package.hash) {throw "Installer hash mismatch: $($Package.file)"}
        $Signature=Get-AuthenticodeSignature -LiteralPath $Path
        if ($Signature.Status -ne 'Valid' -or $Signature.SignerCertificate.Subject -notmatch 'Martin Creative Enterprises LLC') {throw 'Official KeySpace installer signature verification failed'}
        Write-InstallLog "$($Package.file) sha256=$($Package.hash) signature=$($Signature.Status)"
        if (Get-Process -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $Path}) {throw "Installer is already running: $($Package.file). Finish it before retrying."}
    }
    # Never replace a newer installed generation with this fixed official file.
    $KeepNewer=$false
    $UninstallRoots=@('HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall',
        'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
        'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall')
    foreach ($Root in $UninstallRoots) {
        if (-not (Test-Path -LiteralPath $Root)) {continue}
        foreach ($Entry in Get-ChildItem -LiteralPath $Root | Get-ItemProperty) {
            foreach ($Package in $Packages) {
                if ($Entry.DisplayName -notmatch ('^(?:KeySolutions Sounds\s+)?'+[regex]::Escape($Package.name)+'(?:\s|$)')) {continue}
                $Match=[regex]::Match([string]$Entry.DisplayVersion,'\d+\.\d+(?:\.\d+){0,2}')
                if ($Match.Success -and [version]$Match.Value -gt $Package.version) {$KeepNewer=$true}
            }
        }
    }
    $ExistingPlugin=Find-KeySpace
    if ($ExistingPlugin) {
        $Info=(Get-Item -LiteralPath $ExistingPlugin).VersionInfo
        $Version=[version]::new($Info.FileMajorPart,$Info.FileMinorPart,$Info.FileBuildPart,$Info.FilePrivatePart)
        if ($Version -gt [version]'1.0.4.0') {$KeepNewer=$true}
    }
    $Restart=$false
    foreach ($Package in $Packages) {
        if ($KeepNewer) {
            if (-not $ExistingPlugin) {throw 'Newer KeySpace is registered but its x64 VST3 is missing; repair it with the vendor installer.'}
            Write-InstallLog 'Keeping newer installed KeySpace; no downgrade.'
            $Steps+=@{file=$Package.file;sha256=$Package.hash;exitCode=0;skipped='newer-installed'}
            continue
        }
        $Path=Join-Path $PackageDirectory $Package.file
        $ComponentLog=Join-Path $LogDirectory ($Package.name.Replace(' ','-')+'-setup.log')
        Write-InstallLog ('Starting '+$Package.file)
        $Process=Start-Process -FilePath $Path -ArgumentList ('/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /RESTARTEXITCODE=3010 /LOG="'+$ComponentLog+'"') -PassThru
        if (-not $Process.WaitForExit(600000)) {throw "Installer timeout: $($Package.file). Finish the existing installer before retrying; no duplicate was started."}
        Write-InstallLog "$($Package.file) exit=$($Process.ExitCode)"
        $Steps+=@{file=$Package.file;sha256=$Package.hash;exitCode=$Process.ExitCode}
        if ($Process.ExitCode -eq 3010) {$Restart=$true}
        elseif ($Process.ExitCode -ne 0) {throw "Installer failed or was cancelled: $($Package.file), exit=$($Process.ExitCode)"}
    }
    $Plugin=Find-KeySpace
    if (-not $Plugin) {throw 'No x64 KeySpace VST3 found after installation; installation is incomplete.'}
    Write-InstallLog ('Installed x64 VST3: '+$Plugin+' sha256='+(Get-FileHash -LiteralPath $Plugin -Algorithm SHA256).Hash)
    if ($EvidenceFile) {
        @{plugin=$Plugin;pluginSHA256=(Get-FileHash -LiteralPath $Plugin -Algorithm SHA256).Hash;steps=$Steps;restartRequired=$Restart;verified='installation and x64 binary presence; DSP is tested separately'} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $EvidenceFile -Encoding UTF8
    }
    # Binary presence is not a claim that licensing or DSP rendering was validated.
    if ($Restart) {exit 3010}
    exit 0
} catch {
    Write-InstallLog ($_ | Out-String)
    Write-Error $_
    exit 1
} finally {
    if ($OwnsMutex) {$InstallMutex.ReleaseMutex()}
    $InstallMutex.Dispose()
}
