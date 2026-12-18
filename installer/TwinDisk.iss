#ifndef MyAppVersion
  #define MyAppVersion "1.0"
#endif
#ifndef MyWinVersion
  #define MyWinVersion "1.0.0.0"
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
UsePreviousPrivileges=yes
; Gracefully close running TwinDisk.exe before replacing binary during upgrade
CloseApplications=yes
RestartApplications=yes
UninstallDisplayIcon={app}\TwinDisk.exe
UninstallDisplayName=TwinDisk {#MyAppVersion}
SetupIconFile=twindisk.ico
VersionInfoVersion={#MyWinVersion}
VersionInfoProductName=TwinDisk
VersionInfoProductVersion={#MyWinVersion}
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

[CustomMessages]
english.UpgradePrompt=TwinDisk %1 is already installed.%nDo you want to upgrade it to version %2?
english.ReinstallPrompt=TwinDisk %1 is already installed.%nDo you want to reinstall / repair this version?
english.DowngradePrompt=A newer version of TwinDisk (%1) is already installed.%nDo you want to downgrade to version %2?
english.ContinuePrompt=TwinDisk (%1) is already installed.%nDo you want to continue with installation of %2?

french.UpgradePrompt=TwinDisk %1 est déjà installé.%nVoulez-vous le mettre à niveau vers la version %2 ?
french.ReinstallPrompt=TwinDisk %1 est déjà installé.%nVoulez-vous réinstaller / réparer cette version ?
french.DowngradePrompt=Une version plus récente de TwinDisk (%1) est déjà installée.%nVoulez-vous revenir à la version %2 ?
french.ContinuePrompt=TwinDisk (%1) est déjà installé.%nVoulez-vous continuer l'installation de la version %2 ?

italian.UpgradePrompt=TwinDisk %1 è già installato.%nVuoi aggiornarlo alla versione %2?
italian.ReinstallPrompt=TwinDisk %1 è già installato.%nVuoi reinstallare / riparare questa versione?
italian.DowngradePrompt=Una versione più recente di TwinDisk (%1) è già installata.%nVuoi tornare alla versione %2?
italian.ContinuePrompt=TwinDisk (%1) è già installato.%nVuoi continuare con l'installazione della versione %2?

spanish.UpgradePrompt=TwinDisk %1 ya está instalado.%n¿Desea actualizarlo a la versión %2?
spanish.ReinstallPrompt=TwinDisk %1 ya está instalado.%n¿Desea reinstalar / reparar esta versión?
spanish.DowngradePrompt=Una versión más reciente de TwinDisk (%1) ya está instalada.%n¿Desea volver a la versión %2?
spanish.ContinuePrompt=TwinDisk (%1) ya está instalado.%n¿Desea continuar con la instalación de %2?

german.UpgradePrompt=TwinDisk %1 ist bereits installiert.%nMöchten Sie auf Version %2 aktualisieren?
german.ReinstallPrompt=TwinDisk %1 ist bereits installiert.%nMöchten Sie diese Version neu installieren / reparieren?
german.DowngradePrompt=Eine neuere Version von TwinDisk (%1) ist bereits installiert.%nMöchten Sie auf Version %2 zurückstufen?
german.ContinuePrompt=TwinDisk (%1) ist bereits installiert.%nMöchten Sie mit der Installation von %2 fortfahren?

swedish.UpgradePrompt=TwinDisk %1 är redan installerat.%nVill du uppgradera till version %2?
swedish.ReinstallPrompt=TwinDisk %1 är redan installerat.%nVill du installera om / reparera den här versionen?
swedish.DowngradePrompt=En nyare version av TwinDisk (%1) är redan installerad.%nVill du nedgradera till version %2?
swedish.ContinuePrompt=TwinDisk (%1) är redan installerat.%nVill du fortsätta installationen av %2?

[Code]
function GetInstalledTwinDiskVersion(var VersionOut: String): Boolean;
var
  UninstKey: String;
begin
  UninstKey := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{B7E4E8A2-5D3B-4C7A-9F1E-8A4C2D6E1B90}_is1';
  Result := RegQueryStringValue(HKCU, UninstKey, 'DisplayVersion', VersionOut);
  if not Result then
    Result := RegQueryStringValue(HKLM, UninstKey, 'DisplayVersion', VersionOut);
end;

function InitializeSetup(): Boolean;
var
  InstalledStr: String;
  InstalledVer, NewVer: Int64;
  Cmp: Integer;
begin
  Result := True;
  if WizardSilent() then
    Exit;

  if GetInstalledTwinDiskVersion(InstalledStr) then
  begin
    if StrToVersion(InstalledStr, InstalledVer) and StrToVersion('{#MyAppVersion}', NewVer) then
    begin
      Cmp := ComparePackedVersion(InstalledVer, NewVer);
      if Cmp < 0 then
      begin
        if MsgBox(FmtMessage(CustomMessage('UpgradePrompt'), [InstalledStr, '{#MyAppVersion}']), mbConfirmation, MB_YESNO) = IDNO then
          Result := False;
      end
      else if Cmp = 0 then
      begin
        if MsgBox(FmtMessage(CustomMessage('ReinstallPrompt'), [InstalledStr]), mbConfirmation, MB_YESNO) = IDNO then
          Result := False;
      end
      else
      begin
        if MsgBox(FmtMessage(CustomMessage('DowngradePrompt'), [InstalledStr, '{#MyAppVersion}']), mbConfirmation, MB_YESNO) = IDNO then
          Result := False;
      end;
    end
    else
    begin
      if MsgBox(FmtMessage(CustomMessage('ContinuePrompt'), [InstalledStr, '{#MyAppVersion}']), mbConfirmation, MB_YESNO) = IDNO then
        Result := False;
    end;
  end;
end;
