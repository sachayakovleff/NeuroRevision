; Inno Setup 6.3+ -- per-user installer, application data stays untouched.
#ifndef AppVersion
  #error AppVersion must be supplied by package.ps1
#endif
#ifndef StageDir
  #error StageDir must be supplied by package.ps1
#endif
#ifndef OutputDir
  #error OutputDir must be supplied by package.ps1
#endif

[Setup]
AppId=NeuroRevision.Desktop
AppName=NeuroRevision
AppVersion={#AppVersion}
AppPublisher=NeuroRevision
DefaultDirName={localappdata}\Programs\NeuroRevision
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\NeuroRevision.exe
OutputDir={#OutputDir}
OutputBaseFilename=NeuroRevision-{#AppVersion}-windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "desktopicon"; Description: "Creer un raccourci sur le bureau"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Excludes: "neurorevision-portable.txt,neurorevision-files.txt"; Flags: ignoreversion recursesubdirs createallsubdirs

[INI]
Filename: "{app}\neurorevision-install.ini"; Section: "Install"; Key: "Mode"; String: "installed"; Flags: uninsdeleteentry

[Icons]
Name: "{autoprograms}\NeuroRevision"; Filename: "{app}\NeuroRevision.exe"
Name: "{autodesktop}\NeuroRevision"; Filename: "{app}\NeuroRevision.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\NeuroRevision.exe"; Description: "Lancer NeuroRevision"; Flags: nowait postinstall skipifsilent

; Deliberately no UninstallDelete/InstallDelete entry for AppData.
