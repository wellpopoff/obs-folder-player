; Folder Player for OBS Studio + "OBS without Safe Mode prompt" launcher
; Build with:  ISCC.exe installer\folder-player-suite.iss
; Requires Inno Setup 6.3 or newer.
;
; Components:
;   plugin           - the Folder Player source + dock (OBS 33+ layout)
;   plugin\script    - optional Lua day/night script
;   launcher         - obs-launcher.vbs + rewrites the "OBS Studio" shortcuts
;                      so the "unclean shutdown / Run in Safe Mode" dialog
;                      does not appear on the next start.
;
; NOTE: this file is UTF-8 with BOM; Inno Setup needs the BOM to read the
; Russian strings below correctly.

#define AppName "Folder Player for OBS Studio"
#define AppVersion "1.0.0"
#define AppPublisher "Folder Player"

[Setup]
AppId={{7F3C9B2E-4A51-4E8D-9C3B-0F1E2D3C4B5A}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={commonappdata}\obs-studio\plugins\folder-player
DisableProgramGroupPage=yes
DisableDirPage=yes
UsePreviousAppDir=no
OutputBaseFilename=FolderPlayer-Suite-Setup
OutputDir=..\installers
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\folder-player.dll

[Components]
Name: "plugin"; Description: "Плагин Folder Player (источник и док-панель)"; Types: full
Name: "plugin\script"; Description: "Lua-скрипт auto_scene_switcher.lua"; Types: full
Name: "launcher"; Description: "Запуск OBS без окна ""Safe Mode"" (лаунчер и ярлыки)"; Types: full

[Files]
; --- Folder Player plugin (current OBS 33+ layout) ---
Source: "..\dist\folder-player.dll"; DestDir: "{app}"; Flags: ignoreversion; Components: plugin
Source: "..\dist\data\obs-plugins\folder-player\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: plugin
Source: "..\dist\scripts\auto_scene_switcher.lua"; DestDir: "{userappdata}\obs-studio\scripts"; Flags: ignoreversion; Components: plugin\script

; --- OBS launcher (no Safe Mode prompt) ---
Source: "..\windows\obs-launcher.vbs"; DestDir: "{commonappdata}\OBSLauncher"; Flags: ignoreversion; Components: launcher
Source: "..\windows\README-launcher.txt"; DestDir: "{commonappdata}\OBSLauncher"; DestName: "README.txt"; Flags: ignoreversion; Components: launcher

[InstallDelete]
; Legacy plugin location used before OBS 33.
Type: files; Name: "{app}\bin\64bit\folder-player.dll"
Type: dirifempty; Name: "{app}\bin\64bit"
Type: dirifempty; Name: "{app}\bin"

[UninstallDelete]
Type: files; Name: "{app}\folder-player.dll"
Type: filesandordirs; Name: "{app}\data"
Type: dirifempty; Name: "{app}"
Type: files; Name: "{userappdata}\obs-studio\scripts\auto_scene_switcher.lua"
Type: filesandordirs; Name: "{commonappdata}\OBSLauncher"

[Code]
const
  LauncherRel = '\OBSLauncher\obs-launcher.vbs';

function GetOBSDir(): String;
var
  Path: String;
begin
  Result := '';
  if RegQueryStringValue(HKLM, 'Software\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else if RegQueryStringValue(HKLM, 'Software\WOW6432Node\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else if RegQueryStringValue(HKCU, 'Software\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else if FileExists(ExpandConstant('{commonpf}\obs-studio\bin\64bit\obs64.exe')) then
    Result := ExpandConstant('{commonpf}\obs-studio')
  else if FileExists(ExpandConstant('{commonpf32}\obs-studio\bin\64bit\obs64.exe')) then
    Result := ExpandConstant('{commonpf32}\obs-studio')
  else if FileExists(ExpandConstant('{localappdata}\Programs\obs-studio\bin\64bit\obs64.exe')) then
    Result := ExpandConstant('{localappdata}\Programs\obs-studio');
end;

function LauncherPath(): String;
begin
  Result := ExpandConstant('{commonappdata}') + LauncherRel;
end;

function WScriptPath(): String;
begin
  Result := ExpandConstant('{sys}\wscript.exe');
end;

{ Points one shortcut at the launcher (ToLauncher = True) or back at obs64.exe }
function RewriteShortcut(const ShortcutFile, ObsExe, ObsDir, Launcher: String;
  ToLauncher: Boolean): Boolean;
var
  Shell, Lnk: Variant;
  Target, Args: String;
begin
  Result := False;
  try
    Shell := CreateOleObject('WScript.Shell');
    Lnk := Shell.CreateShortcut(ShortcutFile);
  except
    Exit;
  end;

  Target := Lnk.TargetPath;
  Args := Lnk.Arguments;

  if ToLauncher then
  begin
    { Either a stock OBS shortcut, or one that still points at an older
      copy of the launcher (upgrade from a previous install). }
    if (CompareText(Target, ObsExe) <> 0) and
       (Pos('obs-launcher.vbs', Lowercase(Args)) = 0) then
      Exit;
    Lnk.TargetPath := WScriptPath();
    Lnk.Arguments := '"' + Launcher + '"';
    Lnk.WorkingDirectory := ObsDir;
    Lnk.IconLocation := ObsExe + ',0';
    Lnk.Description := 'OBS Studio';
  end
  else
  begin
    if Pos('obs-launcher.vbs', Lowercase(Args)) = 0 then
      Exit;
    Lnk.TargetPath := ObsExe;
    Lnk.Arguments := '';
    Lnk.WorkingDirectory := ObsDir;
    Lnk.IconLocation := ObsExe + ',0';
  end;

  try
    Lnk.Save();
    Result := True;
  except
    Result := False;
  end;
end;

function ProcessFolder(const Folder, ObsExe, ObsDir, Launcher: String;
  ToLauncher: Boolean): Integer;
var
  FindRec: TFindRec;
  Count: Integer;
begin
  Count := 0;
  if not DirExists(Folder) then
  begin
    Result := 0;
    Exit;
  end;

  if FindFirst(AddBackslash(Folder) + '*.lnk', FindRec) then
  begin
    try
      repeat
        if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) = 0 then
          if RewriteShortcut(AddBackslash(Folder) + FindRec.Name, ObsExe, ObsDir, Launcher,
            ToLauncher) then
            Count := Count + 1;
      until not FindNext(FindRec);
    finally
      FindClose(FindRec);
    end;
  end;

  Result := Count;
end;

procedure UpdateShortcuts();
var
  ObsDir, ObsExe, Launcher, DesktopFile: String;
  Count: Integer;
  Shell, Lnk: Variant;
begin
  ObsDir := GetOBSDir();
  Launcher := LauncherPath();

  if (ObsDir = '') or (not FileExists(AddBackslash(ObsDir) + 'bin\64bit\obs64.exe')) then
  begin
    MsgBox('OBS Studio не найден: ярлыки не изменены.' + #13#10 + #13#10 +
           'Лаунчер установлен по пути:' + #13#10 + Launcher + #13#10 +
           'Его можно запускать вручную или направить на него ярлык OBS.',
           mbInformation, MB_OK);
    Exit;
  end;

  ObsExe := AddBackslash(ObsDir) + 'bin\64bit\obs64.exe';

  Count := ProcessFolder(ExpandConstant('{commondesktop}'), ObsExe, ObsDir, Launcher, True);
  Count := Count + ProcessFolder(ExpandConstant('{commonprograms}'), ObsExe, ObsDir, Launcher, True);
  Count := Count + ProcessFolder(ExpandConstant('{userdesktop}'), ObsExe, ObsDir, Launcher, True);
  Count := Count + ProcessFolder(ExpandConstant('{userprograms}'), ObsExe, ObsDir, Launcher, True);

  if Count = 0 then
  begin
    { No stock shortcut found: create one on the public desktop. }
    DesktopFile := ExpandConstant('{commondesktop}\OBS Studio.lnk');
    try
      Shell := CreateOleObject('WScript.Shell');
      Lnk := Shell.CreateShortcut(DesktopFile);
      Lnk.TargetPath := WScriptPath();
      Lnk.Arguments := '"' + Launcher + '"';
      Lnk.WorkingDirectory := ObsDir;
      Lnk.IconLocation := ObsExe + ',0';
      Lnk.Description := 'OBS Studio';
      Lnk.Save();
    except
    end;
  end;
end;

procedure RestoreShortcuts();
var
  ObsDir, ObsExe, Launcher: String;
begin
  ObsDir := GetOBSDir();
  if (ObsDir = '') or (not FileExists(AddBackslash(ObsDir) + 'bin\64bit\obs64.exe')) then
    Exit;

  ObsExe := AddBackslash(ObsDir) + 'bin\64bit\obs64.exe';
  Launcher := LauncherPath();

  ProcessFolder(ExpandConstant('{commondesktop}'), ObsExe, ObsDir, Launcher, False);
  ProcessFolder(ExpandConstant('{commonprograms}'), ObsExe, ObsDir, Launcher, False);
  ProcessFolder(ExpandConstant('{userdesktop}'), ObsExe, ObsDir, Launcher, False);
  ProcessFolder(ExpandConstant('{userprograms}'), ObsExe, ObsDir, Launcher, False);
end;

procedure RemoveLegacyPluginFiles();
var
  ObsDir: String;
begin
  ObsDir := GetOBSDir();
  if ObsDir <> '' then
  begin
    DeleteFile(AddBackslash(ObsDir) + 'obs-plugins\64bit\folder-player.dll');
    DelTree(AddBackslash(ObsDir) + 'data\obs-plugins\folder-player', True, True, True);
  end;

  DelTree(ExpandConstant('{commonappdata}\obs-studio\plugins\folder-player\bin'),
    True, True, True);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    if WizardIsComponentSelected('plugin') then
      RemoveLegacyPluginFiles();
  end
  else if CurStep = ssPostInstall then
  begin
    if WizardIsComponentSelected('launcher') then
      UpdateShortcuts();
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    RestoreShortcuts();
end;
