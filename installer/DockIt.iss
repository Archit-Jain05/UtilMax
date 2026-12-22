; DockIt installer (Inno Setup 6), built by ..\package.ps1 from ..\out\DockIt.exe: the dock by itself, without UtilMax.
; Per user, no administrator rights: %LOCALAPPDATA%\Programs\DockIt (where UtilMax also looks for it). Settings are in the
; dock's right-click menu. Uninstalling keeps the pins (%APPDATA%\DockIt) and settings, for a reinstall or UtilMax.

#define AppName "DockIt"
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif

[Setup]
AppId={{9A47D1C3-5E82-4B06-8F3D-2C6B90E1A7D5}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Archit-Jain05
DefaultDirName={autopf}\DockIt
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.19041
OutputDir=..\dist
OutputBaseFilename=DockIt-Setup-{#AppVersion}
SetupIconFile=..\icons\dockit.ico
UninstallDisplayIcon={app}\DockIt.exe
UninstallDisplayName={#AppName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
CloseApplications=no
RestartApplications=no

[Messages]
FinishedLabel=DockIt is installed. Drop apps on it to pin them, and right-click it for its settings.%n%nIf you use another dock, such as Nexus, close it first so the two don't overlap.

[Tasks]
Name: "startup"; Description: "Start DockIt when I sign in"

[Files]
Source: "..\out\DockIt.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\out\DockItSettings\*"; DestDir: "{app}\DockItSettings"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\DockIt"; Filename: "{app}\DockIt.exe"; Comment: "A dock for your apps on every screen"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "DockIt"; \
    ValueData: """{app}\DockIt.exe"""; Flags: uninsdeletevalue; Tasks: startup

[Run]
Filename: "{app}\DockIt.exe"; Description: "Start DockIt"; Flags: postinstall nowait skipifsilent

[Code]
#include "close.iss"

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseOurs('Name = ''DockIt.exe'' OR Name = ''DockItSettings.exe''');
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then CloseOurs('Name = ''DockIt.exe'' OR Name = ''DockItSettings.exe''');
end;
