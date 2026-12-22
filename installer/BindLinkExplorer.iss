; Build: ISCC installer\BindLinkExplorer.iss   (after: cmake --build build --config Release)
#define AppVer "1.1.0"
#define Bin "..\build\Release"

[Setup]
AppId={{6F1C2B7E-4E5A-4C1B-9B7D-2A6E5C3F8D41}
AppName=BindLinkExplorer
AppVersion={#AppVer}
AppPublisher=BindLinkExplorer
DefaultDirName={autopf}\BindLinkExplorer
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
MinVersion=10.0.26100
OutputDir=..\dist
OutputBaseFilename=BindLinkExplorer-Setup-{#AppVer}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\BindLinkExplorer.exe
; Close an open Manage BindLinks window, but never Explorer (the DLL is replaced at restart instead).
CloseApplications=yes
CloseApplicationsFilter=*.exe

[Messages]
; Explorer loads icon overlays and copy hooks only when it starts.
FinishedLabel=Setup has finished installing [name].%n%nSign out and back in (or restart Windows) so Explorer shows the BindLink icon and protects BindLink folders from being deleted.

[Files]
; No uninsrestartdelete: a reinstall before reboot would lose the new exe. `uninstall` closes open windows instead.
Source: "{#Bin}\BindLinkExplorer.exe"; DestDir: "{app}"; Flags: ignoreversion
; Explorer keeps the DLL loaded: replace/delete it at the next restart if it is in use.
Source: "{#Bin}\BindLinkShell.dll"; DestDir: "{app}"; Flags: ignoreversion regserver restartreplace uninsrestartdelete

[Icons]
Name: "{autoprograms}\Manage BindLinks"; Filename: "{app}\BindLinkExplorer.exe"

[Run]
Filename: "{app}\BindLinkExplorer.exe"; Parameters: "install"; Flags: runhidden waituntilterminated

[UninstallRun]
Filename: "{app}\BindLinkExplorer.exe"; Parameters: "uninstall"; Flags: runhidden waituntilterminated; RunOnceId: "RemoveLinks"
