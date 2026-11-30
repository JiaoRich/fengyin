param([Parameter(Mandatory=$true)][string]$PackageDirectory,[string]$EvidenceFile)
# Setup can inherit PowerShell 7's module search path while invoking Windows PowerShell.
# Prefer this engine's own cmdlets for hashing and Authenticode in this process only.
$env:PSModulePath = [IO.Path]::Combine($PSHOME, 'Modules') + [IO.Path]::PathSeparator + $env:PSModulePath
$ErrorActionPreference='Stop'
$LogDir=Join-Path $env:ProgramData 'FengYin/InstallLogs'
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$Log=Join-Path $LogDir 'FabFilter-Pro-R-2.txt'
function Test-ProRVersion([version]$Version) {
    return $Version.Major -eq 2 -and $Version -ge [version]'2.0.6.0'
}
function Find-ProR {
    foreach($Root in @($env:CommonProgramW6432,"$env:ProgramFiles/Common Files")) {
        if (-not $Root) {continue}
        foreach($Name in @('FabFilter/FabFilter Pro-R 2.vst3','FabFilter Pro-R 2.vst3')) {
            $Candidate=Join-Path (Join-Path $Root 'VST3') $Name
            if (Test-Path -LiteralPath $Candidate -PathType Container) { $Candidate=Join-Path $Candidate 'Contents/x86_64-win/FabFilter Pro-R 2.vst3' }
            if (-not (Test-Path -LiteralPath $Candidate -PathType Leaf)) {continue}
            $Stream=[IO.File]::OpenRead($Candidate)
            try {
                $Reader=New-Object IO.BinaryReader($Stream)
                if ($Reader.ReadUInt16() -ne 0x5a4d) {continue}
                $Stream.Position=0x3c;$Offset=$Reader.ReadInt32();$Stream.Position=$Offset
                if ($Reader.ReadUInt32() -ne 0x4550 -or $Reader.ReadUInt16() -ne 0x8664) {continue}
            } finally {$Stream.Dispose()}
            $V=(Get-Item -LiteralPath $Candidate).VersionInfo
            $InstalledVersion=[version]::new($V.FileMajorPart,$V.FileMinorPart,$V.FileBuildPart,$V.FilePrivatePart)
            if (Test-ProRVersion $InstalledVersion) {return $Candidate}
        }
    }
    return $null
}
$StagingDirectory=$null
$Process=$null
try {
    $Existing=Find-ProR
    $Action='existing-compatible-plugin'
    if (-not $Existing) {
        $Package=Join-Path $PackageDirectory 'ffpror206x64.exe'
        # The vendor installer can stop at a hidden prompt if launched from a non-ASCII path.
        # Stage only for the actual install, in a directory writable by administrators.
        if ($Package -match '[^\x00-\x7F]') {
            $Parent=[Environment]::GetFolderPath([Environment+SpecialFolder]::ProgramFiles)
            $StagingDirectory=Join-Path $Parent ('FengYin-Setup-'+[guid]::NewGuid().ToString('N'))
            [void][IO.Directory]::CreateDirectory($StagingDirectory)
            $StagedPackage=Join-Path $StagingDirectory 'ffpror206x64.exe'
            [IO.File]::Copy($Package,$StagedPackage)
            $Package=$StagedPackage
        }
        if ((Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash -ne 'D7FC0FB605CBA0B5D359E25CC497C99F292395285F7797964017C28CCC4A83A0') {throw 'Installer SHA256 mismatch'}
        $Signature=Get-AuthenticodeSignature -LiteralPath $Package
        if ($Signature.Status -ne 'Valid' -or $Signature.SignerCertificate.Subject -notmatch 'FabFilter') {throw 'Installer signature not verified'}
        $Process=Start-Process -FilePath $Package -WorkingDirectory (Split-Path -Parent $Package) -ArgumentList '/Unattended' -PassThru
        if (-not $Process.WaitForExit(180000)) {throw 'FabFilter installer exceeded 180 seconds; finish the official installer before retrying'}
        if ($Process.ExitCode -ne 0) {throw "FabFilter installer exit=$($Process.ExitCode)"}
        $Existing=Find-ProR
        if (-not $Existing) {throw 'No compatible x64 Pro-R 2 VST3 found after official installer completed'}
        $Action='installed-official-package'
    }
    $Result=@{action=$Action;plugin=$Existing;version=(Get-Item -LiteralPath $Existing).VersionInfo.FileVersion;utc=[DateTime]::UtcNow.ToString('o');licenseIncluded=$false}
    $Result | ConvertTo-Json | Add-Content -LiteralPath $Log -Encoding UTF8
    if ($EvidenceFile) {$Result | ConvertTo-Json | Set-Content -LiteralPath $EvidenceFile -Encoding UTF8}
    exit 0
} catch {
    ($_ | Out-String) | Add-Content -LiteralPath $Log -Encoding UTF8
    Write-Error $_
    exit 1
} finally {
    if ($StagingDirectory -and (!$Process -or $Process.HasExited)) {
        # Never recursively remove a directory or delete the binary while setup is running.
        try {
            [IO.File]::Delete((Join-Path $StagingDirectory 'ffpror206x64.exe'))
            [IO.Directory]::Delete($StagingDirectory)
        } catch {
            ('Could not remove setup staging file: '+$_.Exception.Message) | Add-Content -LiteralPath $Log
        }
    }
}
