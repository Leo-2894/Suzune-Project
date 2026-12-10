; Suzune installer (Issue #105). Compiled by .github/workflows/installer.yml with the pinned Inno Setup.
;   ISCC /DVersion=<x.y.z> /DStage=<folder made by installer\package.ps1> /O<output folder> installer\suzune.iss
; Per-user install, no administrator rights. It never touches user data: %APPDATA%\Suzune and %LOCALAPPDATA%\Suzune
; stay after upgrade and uninstall.
#ifndef Version
  #error Pass /DVersion=x.y.z
#endif
#ifndef Stage
  #error Pass /DStage=<staged folder>
#endif

[Setup]
AppId={{6B1E2C8A-4F57-4E0B-9C0A-5D1B7C3E9A21}
AppName=Suzune
AppVersion={#Version}
AppPublisher=Suzune
DefaultDirName={localappdata}\Programs\Suzune
PrivilegesRequired=lowest
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputBaseFilename=SuzuneSetup-{#Version}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Suzune
UninstallDisplayIcon={app}\suzune.exe
CloseApplications=yes

[Languages]
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; A newer version may drop files, so the folders the app ships are emptied first. Only inside the install folder.
[InstallDelete]
Type: filesandordirs; Name: "{app}\web"
Type: filesandordirs; Name: "{app}\personas"
Type: filesandordirs; Name: "{app}\prompts"
Type: filesandordirs; Name: "{app}\kokoro"
Type: filesandordirs; Name: "{app}\vcrt"
Type: filesandordirs; Name: "{app}\licenses"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Suzune"; Filename: "{app}\suzune.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Suzune"; Filename: "{app}\suzune.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\suzune.exe"; Description: "{cm:LaunchProgram,Suzune}"; Flags: nowait postinstall skipifsilent
