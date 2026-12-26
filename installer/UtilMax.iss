; UtilMax installer (Inno Setup 6), built by ..\package.ps1 from ..\out:
;   UtilMax.exe, DockIt.exe, ColourPicker.exe, TaskbarAutohide.exe, Zones.exe   (need nothing else)
;   app\UtilMaxSettings.exe                    the window; needs the .NET 10 Desktop Runtime, downloaded from Microsoft
;                                              here only when this PC doesn't have it
; Per user, no administrator rights: %LOCALAPPDATA%\Programs\UtilMax. LiveWall, AudioSplit, PocketDesk and the project
; tracker keep their own installers; UtilMax finds them once they are installed.
; Uninstalling first gives back anything switching those apps off changed (UtilMax.exe --release). DockIt's pins and
; the settings of its utilities are kept, for a DockIt installed by itself or a later reinstall.

#define AppName "UtilMax"
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define Out "..\out"
#define Runtime "https://aka.ms/dotnet/10.0/windowsdesktop-runtime-win-x64.exe"

[Setup]
AppId={{3C8E5B2A-9D41-4F7E-B6A0-71D52E8C4F19}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Archit-Jain05
DefaultDirName={autopf}\UtilMax
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 2004 or later (the colour picker keeps its windows out of the screen it reads)
MinVersion=10.0.19041
OutputDir=..\dist
OutputBaseFilename=UtilMax-Setup-{#AppVersion}
SetupIconFile=..\icons\utilmax.ico
UninstallDisplayIcon={app}\UtilMax.exe
UninstallDisplayName={#AppName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
; its own programs are closed in [Code], only this copy's
CloseApplications=no
RestartApplications=no

[Tasks]
Name: "startup"; Description: "Start UtilMax when I sign in"
Name: "desktopicon"; Description: "Put a shortcut on the desktop"; Flags: unchecked

[Files]
Source: "{#Out}\UtilMax.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Out}\DockIt.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Out}\DockItSettings\*"; DestDir: "{app}\DockItSettings"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Out}\ColourPicker.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Out}\TaskbarAutohide.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Out}\Zones.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Out}\app\*"; DestDir: "{app}\app"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\UtilMax"; Filename: "{app}\UtilMax.exe"; Comment: "Small Windows utilities, one switch each"
Name: "{autodesktop}\UtilMax"; Filename: "{app}\UtilMax.exe"; Tasks: desktopicon

[Registry]
; the same value the window's "Start with Windows" writes, so it shows there
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "UtilMax"; \
    ValueData: """{app}\UtilMax.exe"" --tray"; Flags: uninsdeletevalue; Tasks: startup
; the switches (after --release has given back what they kept)
Root: HKCU; Subkey: "Software\UtilMax"; Flags: uninsdeletekey

[Run]
Filename: "{app}\UtilMax.exe"; Description: "Open UtilMax"; Flags: postinstall nowait skipifsilent
; a silent install has no last page to open it from: it goes straight to the tray
Filename: "{app}\UtilMax.exe"; Parameters: "--tray"; Flags: nowait; Check: WizardSilent

[UninstallRun]
Filename: "{app}\UtilMax.exe"; Parameters: "--release"; RunOnceId: "Release"; Flags: runhidden waituntilterminated

[Code]
var
  DownloadPage: TDownloadWizardPage;

{ the .NET 10 Desktop Runtime, which only the settings window needs }
function HasRuntime(): Boolean;
var
  F: TFindRec;
begin
  Result := FindFirst(ExpandConstant('{commonpf64}\dotnet\shared\Microsoft.WindowsDesktop.App\10.*'), F);
  if Result then FindClose(F);
end;

#include "close.iss"

const
  Ours = 'Name = ''UtilMax.exe'' OR Name = ''DockIt.exe'' OR Name = ''DockItSettings.exe'' OR Name = ''ColourPicker.exe'' OR Name = ''TaskbarAutohide.exe'' OR Name = ''Zones.exe'' OR Name = ''UtilMaxSettings.exe''';

procedure InitializeWizard();
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), 'Downloading the .NET 10 Desktop Runtime from Microsoft, for the UtilMax window...', nil);
end;

{ Before installing: on a PC without the runtime, fetch it and run its installer (Windows asks for permission). If that
  doesn't work UtilMax is installed anyway: Windows offers the runtime the first time the window opens. }
function NextButtonClick(CurPageID: Integer): Boolean;
var
  Code: Integer;
begin
  Result := True;
  if (CurPageID <> wpReady) or HasRuntime() then Exit;
  DownloadPage.Clear;
  DownloadPage.Add('{#Runtime}', 'windowsdesktop-runtime-10-x64.exe', '');
  DownloadPage.Show;
  try
    try
      DownloadPage.Download;
      DownloadPage.SetText('Installing the .NET 10 Desktop Runtime...', '');
      if not ShellExec('', ExpandConstant('{tmp}\windowsdesktop-runtime-10-x64.exe'), '/install /quiet /norestart', '', SW_SHOW, ewWaitUntilTerminated, Code) or not HasRuntime() then
        SuppressibleMsgBox('The .NET 10 Desktop Runtime wasn''t installed. UtilMax works, and Windows offers the runtime the first time you open its window.', mbInformation, MB_OK, IDOK);
    except
      if not DownloadPage.AbortedByUser then
        SuppressibleMsgBox('The .NET 10 Desktop Runtime couldn''t be downloaded (' + GetExceptionMessage + '). UtilMax works, and Windows offers the runtime the first time you open its window.', mbInformation, MB_OK, IDOK);
    end;
  finally
    DownloadPage.Hide;
  end;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  CloseOurs(Ours);   { an update: the files must not be in use }
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then CloseOurs(Ours);
end;
