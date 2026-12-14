; Folder Player for OBS Studio - Inno Setup installer script
; Build with:  ISCC.exe installer\folder-player.iss
; Requires Inno Setup 6.3 or newer.
;
; Installs into the current OBS plugin location (OBS 33+ / 34+):
;   C:\ProgramData\obs-studio\plugins\folder-player\folder-player.dll
;   C:\ProgramData\obs-studio\plugins\folder-player\data\...
; See https://obsproject.com/kb/legacy-plugin-developer-info
;
; The old Program Files layout (obs-plugins\64bit) is removed on install,
; because OBS Studio 34 will no longer load plugins from there.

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
OutputBaseFilename=FolderPlayer-Setup
OutputDir=..\installers
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\folder-player.dll

[Files]
; Main plugin binary (new layout: DLL directly in the plugin folder)
Source: "..\dist\folder-player.dll"; DestDir: "{app}"; Flags: ignoreversion
; Locale / manifest / resources (new layout: data subfolder)
Source: "..\dist\data\obs-plugins\folder-player\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs
; Optional OBS Lua script (day/night scene switcher)
Source: "..\scripts\auto_scene_switcher.lua"; DestDir: "{userappdata}\obs-studio\scripts"; Flags: ignoreversion

[InstallDelete]
; Previous ProgramData layout used <plugin>\bin\64bit\folder-player.dll.
; Delete only our files: never a whole directory like {app}\bin.
Type: files; Name: "{app}\bin\64bit\folder-player.dll"
Type: dirifempty; Name: "{app}\bin\64bit"
Type: dirifempty; Name: "{app}\bin"

[UninstallDelete]
Type: files; Name: "{app}\folder-player.dll"
Type: files; Name: "{app}\data\manifest.json"
Type: filesandordirs; Name: "{app}\data\locale"
Type: filesandordirs; Name: "{app}\data\scripts"
Type: dirifempty; Name: "{app}\data"
Type: dirifempty; Name: "{app}"
Type: files; Name: "{userappdata}\obs-studio\scripts\auto_scene_switcher.lua"

[Code]
function GetOBSDir(Param: String): String;
var
  Path: String;
begin
  if RegQueryStringValue(HKLM, 'Software\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else if RegQueryStringValue(HKLM, 'Software\WOW6432Node\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else if RegQueryStringValue(HKCU, 'Software\OBS Studio', '', Path) and (Path <> '') then
    Result := Path
  else
    Result := ExpandConstant('{autopf}\obs-studio');
end;

procedure RemoveLegacyFiles();
var
  ObsDir: String;
begin
  { Legacy location: <OBS>\obs-plugins\64bit + <OBS>\data\obs-plugins\<plugin> }
  ObsDir := GetOBSDir('');
  if ObsDir <> '' then
  begin
    DeleteFile(AddBackslash(ObsDir) + 'obs-plugins\64bit\folder-player.dll');
    DelTree(AddBackslash(ObsDir) + 'data\obs-plugins\folder-player', True, True, True);
  end;

  { Old ProgramData layout: <plugin>\bin\64bit }
  DelTree(ExpandConstant('{commonappdata}\obs-studio\plugins\folder-player\bin'), True, True, True);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
    RemoveLegacyFiles();
end;
