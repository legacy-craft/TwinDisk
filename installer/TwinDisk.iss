#ifndef MyAppVersion
  #define MyAppVersion "1.0.0"
#endif

[Setup]
; Fixed AppId GUID ensures Windows recognizes subsequent installers as in-place upgrades
AppId={{B7E4E8A2-5D3B-4C7A-9F1E-8A4C2D6E1B90}
AppName=TwinDisk
AppVersion={#MyAppVersion}
AppVerName=TwinDisk {#MyAppVersion}
AppPublisher=TwinDisk Project
AppPublisherURL=https://github.com/
AppSupportURL=https://github.com/
AppUpdatesURL=https://github.com/
DefaultDirName={autopf}\TwinDisk
DefaultGroupName=TwinDisk
; Reuse previous install folder automatically on upgrade
UsePreviousAppDir=yes
UsePreviousGroup=yes
; Gracefully close running TwinDisk.exe before replacing binary during upgrade
CloseApplications=yes
RestartApplications=yes
UninstallDisplayIcon={app}\TwinDisk.exe
UninstallDisplayName=TwinDisk {#MyAppVersion}
VersionInfoVersion={#MyAppVersion}
VersionInfoProductName=TwinDisk
VersionInfoProductVersion={#MyAppVersion}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\build
OutputBaseFilename=TwinDisk-Setup-{#MyAppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ShowLanguageDialog=auto

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "french";  MessagesFile: "compiler:Languages\French.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "german";  MessagesFile: "compiler:Languages\German.isl"
Name: "swedish"; MessagesFile: "compiler:Languages\Swedish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\build\TwinDisk.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\TwinDisk"; Filename: "{app}\TwinDisk.exe"
Name: "{group}\{cm:UninstallProgram,TwinDisk}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\TwinDisk"; Filename: "{app}\TwinDisk.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\TwinDisk.exe"; Description: "{cm:LaunchProgram,TwinDisk}"; Flags: nowait postinstall skipifsilent
