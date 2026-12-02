; ACNA TEMPORAL installer (Inno Setup 6)
; Build: ISCC.exe /Q installer\ACNA_TEMPORAL.iss

#define MyAppName "ACNA TEMPORAL"
#define MyAppVersion "0.2.0"
#define MyAppPublisher "ACNA Audio"
#define MyAppExeName "ACNA TEMPORAL.exe"
#define MyVst3Name "ACNA TEMPORAL.vst3"

[Setup]
WizardImageFile=..\Assets\acna-wizard.bmp
WizardSmallImageFile=..\Assets\acna-wizard-small.bmp
SetupIconFile=..\Assets\acna-audio.ico
AppId={{6F2D7C41-8C7A-4A5B-9E38-1A2B3C4D5E6F}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\ACNA Audio\ACNA TEMPORAL
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=ACNA_TEMPORAL_Setup_{#MyAppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayIcon={app}\{#MyAppExeName}

[Files]
Source: "..\dist\{#MyVst3Name}\*"; DestDir: "{commonpf64}\Common Files\VST3\{#MyVst3Name}"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "..\dist\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion

Source: "..\docs\*.docx"; DestDir: "{app}\docs"; Flags: ignoreversion skipifsourcedoesntexist
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent

