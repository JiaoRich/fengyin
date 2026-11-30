$ErrorActionPreference='Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Disposable CI account required' }
$setup=@(Get-ChildItem tested-installer -File -Filter '*.exe')
if ($setup.Count -ne 1 -or (Get-FileHash -LiteralPath $setup[0].FullName).Hash -ne 'b07e5d99e853ca1b82c6c77a5579bf86bcc9e36cd6c26928dd412ea4e8a86c23') { throw 'Installer SHA mismatch' }
$target=Join-Path $env:ProgramFiles '风吟'
if(Test-Path $target){throw 'Expected a fresh application directory'}
$log=Join-Path $env:RUNNER_TEMP 'fresh-install.log'
$p=Start-Process -FilePath $setup[0].FullName -ArgumentList "/SP- /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /LOG=`"$log`"" -PassThru
if (!$p.WaitForExit(540000) -or $p.ExitCode -notin @(0,3010)){if(Test-Path $log){Get-Content $log -Tail 26};throw "Installer failed or timed out: $($p.ExitCode)"}
$exe=Get-Item -LiteralPath (Join-Path $target 'FengYin.exe')
if($exe.VersionInfo.FileVersion -notlike '1.1.50*'){throw 'Installed application version mismatch'}
if(-not(Test-Path -LiteralPath (Join-Path $target 'dependencies-generation.txt'))){throw 'Missing postinstall marker'}
if(Test-Path -LiteralPath (Join-Path $target 'components/KeySpace/KeySpace-1.0.4-Setup.exe')){throw 'Unexpected bundled component'}
if(-not(Test-Path -LiteralPath (Join-Path $target 'components/SF2/FengYin SF2.vst3/Contents/x86_64-win/FengYin SF2.vst3'))){throw 'Missing private instrument'}
$tones=@(ConvertFrom-Json -InputObject (Get-Content -Raw -Encoding UTF8 assets/sf2/catalog.json))
if($tones.Count -ne 9){throw 'Unexpected SF2 catalogue size'}
foreach($tone in $tones){
  $file=Join-Path 'C:/fengyin/SF2' $tone.resource.file
  if((Get-FileHash -LiteralPath $file).Hash -ne $tone.resource.sha256){throw "Installed SF2 mismatch: $($tone.id)"}
}
Write-Host "Actual delivered installer finished. Verified EXE, component generation marker, private SF2 plugin, 9 original resources and excluded KeySpace."
python -m pip install playwright==1.51.0 pywinauto psutil
if($LASTEXITCODE){exit $LASTEXITCODE}
$env:PYTHONIOENCODING='utf-8'
python scripts/test_release_catalogue_windows.py $exe.FullName tested-application
exit $LASTEXITCODE
