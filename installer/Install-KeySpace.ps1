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
    @{file='Setup KeySpace v1.0.1.exe'; hash='9C6CC33CB82A6DC87EE21094ADFC76682723C2151526BDD72176B07E63EFA776'; name='KeySpace'; version=[version]'1.0.1'},
    @{file='R2R System v1.5.3.exe'; hash='8B8A9327104DDEE27076EF8B14C05004AF78F1C9590C684D217B0682DD34A06F'; name='R2R System'; version=[version]'1.5.3'}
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
    # Validate BOTH inputs before starting either installer. The supplied files
    # are unsigned: the user's pinned hashes identify them, not a vendor signature.
    foreach ($Package in $Packages) {
        $Path=Join-Path $PackageDirectory $Package.file
        if ((Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash -ne $Package.hash) {throw "Installer hash mismatch: $($Package.file)"}
        $Signature=Get-AuthenticodeSignature -LiteralPath $Path
        Write-InstallLog "$($Package.file) sha256=$($Package.hash) signature=$($Signature.Status)"
        if (Get-Process -ErrorAction SilentlyContinue | Where-Object {$_.Path -eq $Path}) {throw "Installer is already running: $($Package.file). Finish it before retrying."}
    }
    # Never replace a newer installed generation with these fixed user files.
    $UninstallRoots=@('HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall',
        'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall',
        'HKCU:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall')
    foreach ($Root in $UninstallRoots) {
        if (-not (Test-Path -LiteralPath $Root)) {continue}
        foreach ($Entry in Get-ChildItem -LiteralPath $Root | Get-ItemProperty) {
            foreach ($Package in $Packages) {
                if ($Entry.DisplayName -notmatch ('^(?:KeySolutions Sounds\s+)?'+[regex]::Escape($Package.name)+'(?:\s|$)')) {continue}
                $Match=[regex]::Match([string]$Entry.DisplayVersion,'\d+\.\d+(?:\.\d+){0,2}')
                if ($Match.Success -and [version]$Match.Value -gt $Package.version) {throw "A newer $($Package.name) is installed; refusing to downgrade it."}
            }
        }
    }
    $ExistingPlugin=Find-KeySpace
    if ($ExistingPlugin) {
        $Info=(Get-Item -LiteralPath $ExistingPlugin).VersionInfo
        $Version=[version]::new($Info.FileMajorPart,$Info.FileMinorPart,$Info.FileBuildPart,$Info.FilePrivatePart)
        if ($Version -gt [version]'1.0.1.0') {throw 'A newer KeySpace VST3 is installed; refusing to downgrade it.'}
    }
    $Restart=$false
    # Keep this order: install KeySpace first, then the user-supplied R2R System.
    foreach ($Package in $Packages) {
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
