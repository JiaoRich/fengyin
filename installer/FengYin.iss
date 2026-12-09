#ifndef SourceDir
  #error "必须通过 /DSourceDir=... 指定已安装的程序目录"
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef AppVersion
  #define AppVersion "1.2.3"
#endif
#ifndef ChineseMessages
  #define ChineseMessages "compiler:Languages\ChineseSimplified.isl"
#endif

[Setup]
AppId={{BA041761-FF1B-4F84-B055-AE70EC8C883B}
AppName=风吟
AppVersion={#AppVersion}
VersionInfoVersion={#AppVersion}.0
AppPublisher=风吟
DefaultDirName={autopf}\风吟
DefaultGroupName=风吟
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir={#OutputDir}
OutputBaseFilename=风吟-{#AppVersion}-Windows-x64
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupLogging=yes
InfoBeforeFile={#SourceDir}\InstallNotice.txt
CloseApplications=yes
RestartApplications=no
AlwaysRestart=yes
UninstallDisplayName=风吟

[Languages]
Name: "chinesesimp"; MessagesFile: "{#ChineseMessages}"

[Messages]
FinishedRestartMessage=风吟已安装完成。音频驱动需要重启电脑后才能正常使用。请保存其他工作，然后重启；重启后再打开风吟。

[Tasks]
Name: "desktopicon"; Description: "在桌面创建快捷方式"; GroupDescription: "快捷方式："; Flags: unchecked

[Dirs]
Name: "C:\fengyin\SF2"; Permissions: users-modify; Flags: uninsneveruninstall

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Excludes: "MicrosoftEdgeWebView2RuntimeInstallerX64.exe,sf2-resources\*"; Flags: ignoreversion recursesubdirs createallsubdirs
; Hash-named submitted resources are shared with user SF2 imports. Keep on uninstall.
Source: "{#SourceDir}\sf2-resources\*.sf2"; DestDir: "C:\fengyin\SF2"; Flags: ignoreversion uninsneveruninstall
Source: "{#SourceDir}\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"; DestDir: "{tmp}"; Flags: deleteafterinstall

[Icons]
Name: "{group}\风吟"; Filename: "{app}\FengYin.exe"
Name: "{group}\安装 ASIO4ALL 低延迟组件"; Filename: "{app}\components\ASIO4ALL\ASIO4ALL_2_22.exe"
Name: "{group}\安装 VB-CABLE 网页声音组件"; Filename: "{app}\components\VB-CABLE\VBCABLE_Setup_x64.exe"
Name: "{group}\安装 Fresh Air 音色效果器"; Filename: "{app}\components\Fresh Air\Setup Fresh Air v1.0.8.exe"
Name: "{autodesktop}\风吟"; Filename: "{app}\FengYin.exe"; Tasks: desktopicon

[InstallDelete]
Type: files; Name: "{group}\修复肯萨 KeySpace 组件.lnk"
Type: files; Name: "{app}\components\KeySpace\KeySpace-1.0.4-Setup.exe"
Type: files; Name: "{app}\components\KeySpace\Install-KeySpace.ps1"
; Remove only withdrawn application components on upgrade, never recordings.
Type: files; Name: "{app}\FengYinScreenRecorder.exe"
Type: files; Name: "{app}\Use-new-recording.cmd"
Type: files; Name: "{app}\Use-legacy-recording.cmd"
Type: files; Name: "{app}\Recording-backends.txt"
Type: files; Name: "{app}\components\Recording\ScreenRecorderLib-MIT.txt"
Type: files; Name: "{app}\components\Recording\ScreenRecorderLib-7.0.1-source.zip"
Type: files; Name: "{app}\components\Recording\ScreenRecorderLib-WASAPI-fix.patch"
Type: files; Name: "{app}\components\Recording\ScreenRecorderLib-local-patches.json"
Type: files; Name: "{app}\components\Recording\FengYinCapturePacketCopy.h"

[Run]
Filename: "{tmp}\MicrosoftEdgeWebView2RuntimeInstallerX64.exe"; Parameters: "/silent /install"; StatusMsg: "正在安装视频与精美界面离线运行组件…"; Flags: waituntilterminated

[Registry]
Root: HKLM; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FengYinAudioRecovery"; ValueData: """{app}\FengYinAudioWatchdog.exe"" --login-recovery"; Flags: uninsdeletevalue

[Code]

var
  VBCableInstalledThisRun: Boolean;
  AudioDriverRestartRequired: Boolean;
  DependencyInstallStarted: Boolean;
  DependencyInstallCompleted: Boolean;
  ScoreLibraryPage: TInputQueryWizardPage;

procedure BrowseScoreLibrary(Sender: TObject);
var
  Folder: String;
begin
  Folder := Trim(ScoreLibraryPage.Values[0]);
  if not DirExists(Folder) then Folder := ExpandConstant('{userdocs}');
  if BrowseForFolder('选择存放伴奏视频的文件夹', Folder, False) then
    ScoreLibraryPage.Values[0] := Folder;
end;

procedure InitializeWizard();
var
  BrowseButton: TNewButton;
begin
  ScoreLibraryPage := CreateInputQueryPage(wpSelectDir, '本地曲库', '选择本地伴奏目录',
    '可选择存放伴奏视频的位置。留空可在风吟内设置。');
  ScoreLibraryPage.Add('曲库路径', False);
  BrowseButton := TNewButton.Create(ScoreLibraryPage);
  BrowseButton.Parent := ScoreLibraryPage.Surface;
  BrowseButton.Caption := '浏览…';
  BrowseButton.Width := ScaleX(78);
  BrowseButton.Left := ScoreLibraryPage.SurfaceWidth - BrowseButton.Width;
  BrowseButton.Top := ScoreLibraryPage.Edits[0].Top;
  BrowseButton.Height := ScoreLibraryPage.Edits[0].Height;
  BrowseButton.OnClick := @BrowseScoreLibrary;
  ScoreLibraryPage.Edits[0].Width := BrowseButton.Left - ScoreLibraryPage.Edits[0].Left - ScaleX(8);
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = ScoreLibraryPage.ID) and WizardSilent;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Folder: String;
begin
  Result := True;
  if CurPageID <> ScoreLibraryPage.ID then Exit;
  Folder := Trim(ScoreLibraryPage.Values[0]);
  if Folder = '' then Exit;
  Result := ((Copy(Folder, 2, 2) = ':\') or (Copy(Folder, 1, 2) = '\\')) and DirExists(Folder);
  if not Result then
    MsgBox('请选择已存在的曲库文件夹，或清空路径后继续安装。', mbError, MB_OK);
end;

procedure PrepareVCRuntime();
var
  Code, Choice: Integer;
  Args: String;
begin
  WizardForm.StatusLabel.Caption := '正在检查并准备音源所需的微软运行组件…';
  Args := ExpandConstant('-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{app}\components\VC-Runtime\Install-VCRuntime.ps1" -PackageDirectory "{app}\components\VC-Runtime"');
  repeat
    Code := -1;
    if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'), Args, '', SW_HIDE, ewWaitUntilTerminated, Code) then
    begin
      Log('Microsoft VC++ prerequisite exit=' + IntToStr(Code));
      if (Code = 0) or (Code = 3010) then Exit;
      if Code = 3011 then
        RaiseException('微软运行组件需要重启后完成更新。请保存工作、重启电脑，再运行风吟安装包完成其余组件安装。');
    end;
    Choice := MsgBox(ExpandConstant('微软运行组件未准备完成，音源可能无法加载。请检查 {commonappdata}\FengYin\InstallLogs 中的错误记录；已有更新版本但损坏时，请在 Windows“已安装的应用”中修复该版本。处理后点击“重试”，或取消本次安装。'), mbError, MB_RETRYCANCEL);
    if Choice = IDCANCEL then RaiseException('微软运行组件尚未准备完成，安装已停止。');
  until False;
end;

procedure PrepareFabFilter();
var
  Code, Choice: Integer;
  Args: String;
begin
  WizardForm.StatusLabel.Caption := '正在检查音色所需的 FabFilter Pro-R 2…';
  Args := ExpandConstant('-NoProfile -NonInteractive -ExecutionPolicy Bypass -File "{app}\components\FabFilter\Install-FabFilter.ps1" -PackageDirectory "{app}\components\FabFilter"');
  repeat
    Code := -1;
    if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'), Args, '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0) then Exit;
    Choice := MsgBox(ExpandConstant('FabFilter Pro-R 2 未安装完成。请查看 {commonappdata}\FengYin\InstallLogs 中的记录，处理后重试。'), mbError, MB_RETRYCANCEL);
    if Choice = IDCANCEL then RaiseException('音色效果器尚未准备完成，安装已停止。');
  until False;
end;

procedure MarkAudioDriverRestart();
begin
  AudioDriverRestartRequired := True;
end;

function NeedsASIO4ALL(): Boolean;
var
  Names: TArrayOfString;
  I: Integer;
  ClassId, Server: String;
begin
  Result := True;
  if RegGetSubkeyNames(HKLM64, 'SOFTWARE\ASIO', Names) then
    for I := 0 to GetArrayLength(Names) - 1 do
      if Pos('ASIO4ALL', Uppercase(Names[I])) > 0 then
        if RegQueryStringValue(HKLM64, 'SOFTWARE\ASIO\' + Names[I], 'CLSID', ClassId) then
          if RegQueryStringValue(HKLM64, 'SOFTWARE\Classes\CLSID\' + ClassId + '\InprocServer32', '', Server) then
            if FileExists(RemoveQuotes(Server)) then
            begin
              Result := False;
              Exit;
            end;
end;

function NeedsVBCable(): Boolean;
var
  ResultCode: Integer;
  Arguments: String;
begin
  { A service registry key can survive device removal. Check a present PnP
    device instead; code 14 means installed but awaiting a restart. }
  Arguments := '-NoProfile -NonInteractive -Command "try { ' +
    '$d = Get-CimInstance Win32_PnPEntity -ErrorAction Stop | Where-Object { ' +
    '$_.Present -eq $true -and $_.Service -in @(''VBAudioVACMME'',''VBAudioVACWDM'') ' +
    '-and $_.ConfigManagerErrorCode -in @(0,14) }; ' +
    'if ($d) { exit 0 } else { exit 1 } } catch { exit 2 }"';
  Result := True;
  if Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
          Arguments, '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    Log('VB-CABLE present-device check returned ' + IntToStr(ResultCode));
    Result := ResultCode <> 0;
  end;
end;

procedure ExplainVBCableInstall();
begin
  MsgBox('接下来安装随包 VB-CABLE。新安装请点击 Install Driver；若原厂窗口只有 Remove Driver，表示需要先移除旧版，再按后续提示重新安装。若要求重启，请保存工作后重启，再运行本安装包完成安装。不要仅关闭窗口。', mbInformation, MB_OK);
end;

procedure VerifyVBCableInstalled();
begin
  if NeedsVBCable() then
    RaiseException('VB-CABLE 未完成安装。请在原厂窗口点击 Install Driver，不要直接关闭窗口。');
  VBCableInstalledThisRun := True;
end;

function HasFreshAirBinary(Path: String): Boolean;
begin
  { VST3 can be a flat DLL or a bundle. A directory alone is not proof of
    installation: require the Windows x64 module inside it. }
  Result := FileExists(Path)
    or FileExists(Path + '\Contents\x86_64-win\Fresh Air.vst3');
end;

function HasFreshAir(): Boolean;
begin
  Result := HasFreshAirBinary(ExpandConstant('{commoncf64}\VST3\Fresh Air.vst3'))
    or HasFreshAirBinary(ExpandConstant('{commoncf64}\VST3\Slate Digital\Fresh Air.vst3'));
end;

function HasMagicCurveAt(Path: String; Depth: Integer): Boolean;
var
  Item: TFindRec;
begin
  Result := FileExists(Path + '\magic.CURVE.vst3')
    or FileExists(Path + '\magic.CURVE.vst3\Contents\x86_64-win\magic.CURVE.vst3');
  if Result or (Depth <= 0) then Exit;
  if FindFirst(Path + '\*', Item) then
  begin
    try
      repeat
        if ((Item.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0)
          and (Item.Name <> '.') and (Item.Name <> '..') then
          if HasMagicCurveAt(Path + '\' + Item.Name, Depth - 1) then
          begin Result := True; Exit; end;
      until not FindNext(Item);
    finally FindClose(Item); end;
  end;
end;

function NeedsFreshAir(): Boolean;
begin
  Result := not HasFreshAir();
end;

procedure VerifyFreshAirInstalled();
var
  ResultCode: Integer;
begin
  if NeedsFreshAir() then
  begin
    Log('Fresh Air silent install did not produce a discoverable x64 VST3; opening original installer.');
    MsgBox('Fresh Air 自动安装未完成。接下来将打开原厂安装向导，请勾选 64 位 VST3 组件并使用默认安装位置。风吟的其他功能不受影响。', mbInformation, MB_OK);
    if not Exec(ExpandConstant('{app}\components\Fresh Air\Setup Fresh Air v1.0.8.exe'),
      ExpandConstant('/NORESTART /LOG="{app}\components\Fresh Air\install-retry.log"'),
      '', SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode) then
      Log('Fresh Air installer could not start: ' + IntToStr(ResultCode));
    if NeedsFreshAir() then
      MsgBox('Fresh Air 尚未安装成功，次中萨-气包音的效果链暂不可用。可从开始菜单运行“安装 Fresh Air 音色效果器”重试。安装日志保存在风吟安装目录的 components\Fresh Air 文件夹。', mbError, MB_OK)
    else
      Log('Fresh Air x64 VST3 verified after interactive installation.');
  end;
end;

function NeedRestart(): Boolean;
begin
  Result := True;
end;

procedure RunRequiredComponent(FileName, Arguments, WorkingDirectory: String);
var
  ResultCode: Integer;
begin
  if not Exec(ExpandConstant(FileName), ExpandConstant(Arguments), ExpandConstant(WorkingDirectory),
      SW_SHOWNORMAL, ewWaitUntilTerminated, ResultCode) then
    RaiseException('依赖安装程序无法启动：' + FileName);
  Log('Required component ' + FileName + ' exit=' + IntToStr(ResultCode));
  if (ResultCode <> 0) and (ResultCode <> 3010) then
    RaiseException('依赖安装未完成或已取消：' + FileName + '，返回码 ' + IntToStr(ResultCode));
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
  ScorePath: TArrayOfString;
begin
  if CurStep <> ssPostInstall then Exit;
  DependencyInstallStarted := True;
  PrepareVCRuntime();
  PrepareFabFilter();
  { Capture the interactive user's defaults, not the elevated administrator's. }
  if not ExecAsOriginalUser(ExpandConstant('{app}\FengYinAudioWatchdog.exe'), '--snapshot-install', '',
      SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    RaiseException('无法保存安装前的声音输出，请关闭风吟后重试。');
  if ResultCode <> 0 then RaiseException('声音输出仍被占用或无法保存，请关闭风吟后重试。');
  { Audio drivers remain bundled for explicit in-app opt-in only. }
  RunRequiredComponent('{app}\components\magic.CURVE\magic.CURVE-1.0.2-Windows-Setup.exe',
    '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /LOG="{app}\components\magic.CURVE\install.log"', '');
  if not HasMagicCurveAt(ExpandConstant('{commoncf64}\VST3'), 4) then
  begin
    MsgBox('magic.CURVE 尚未发现64位VST3组件，将打开原厂安装器。请勾选VST3并使用默认位置。', mbInformation, MB_OK);
    RunRequiredComponent('{app}\components\magic.CURVE\magic.CURVE-1.0.2-Windows-Setup.exe', '/NORESTART', '');
    if not HasMagicCurveAt(ExpandConstant('{commoncf64}\VST3'), 4) then RaiseException('magic.CURVE VST3 安装未完成，甜美小提琴依赖尚不可用。');
  end;
  RunRequiredComponent('{app}\components\Fresh Air\Setup Fresh Air v1.0.8.exe',
    '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /TYPE=full /LOG="{app}\components\Fresh Air\install.log"', '');
  VerifyFreshAirInstalled();
  if NeedsFreshAir() then RaiseException('Fresh Air 安装未完成，不能完成风吟依赖安装。');
  Log('Writing dependency generation marker');
  if not SaveStringToFile(ExpandConstant('{app}\dependencies-generation.txt'),
      GetDateTimeString('yyyymmddhhnnss', #0, #0), False) then
    RaiseException('无法记录依赖安装结果。');
  if Trim(ScoreLibraryPage.Values[0]) <> '' then
  begin
    SetArrayLength(ScorePath, 1);
    ScorePath[0] := Trim(ScoreLibraryPage.Values[0]);
    if not SaveStringsToUTF8File(ExpandConstant('{app}\score-library-path.txt'), ScorePath, False) then
      Log('Could not save the default score library directory');
  end;
  DependencyInstallCompleted := True;
  Log('Dependency generation marker written');
end;

function GetCustomSetupExitCode(): Integer;
begin
  Result := 0;
  if DependencyInstallStarted and not DependencyInstallCompleted then Result := 1;
end;

function CanLaunchNow(): Boolean;
begin
  Result := not NeedRestart() and not NeedsASIO4ALL() and not NeedsVBCable();
end;
