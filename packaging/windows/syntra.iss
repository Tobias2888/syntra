; Inno Setup script for SYNTRA (Session A). Built by .github/workflows/release.yml:
;   iscc /DAppVersion=0.1.0 /DSourceDir=<staging folder> /DOutputDir=<out> packaging\windows\syntra.iss
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\build\ci\staging"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
AppId={{6C1E52A4-3C8E-4C0B-9B5E-5A7D2C9F1E10}
AppName=SYNTRA
AppVersion={#AppVersion}
AppPublisher=SYNTRA
AppPublisherURL=https://github.com/Tobias2888/syntra
DefaultDirName={autopf}\SYNTRA
DefaultGroupName=SYNTRA
LicenseFile={#SourceDir}\LICENSE.txt
OutputDir={#OutputDir}
OutputBaseFilename=SYNTRA-{#AppVersion}-windows-x64-setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
ChangesAssociations=yes
WizardStyle=modern
UninstallDisplayIcon={app}\SYNTRA.exe

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "association"; Description: "Open .snt projects with SYNTRA"; GroupDescription: "File types:"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{group}\SYNTRA"; Filename: "{app}\SYNTRA.exe"
Name: "{group}\{cm:UninstallProgram,SYNTRA}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\SYNTRA"; Filename: "{app}\SYNTRA.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.snt"; ValueType: string; ValueName: ""; ValueData: "SYNTRA.Project"; Flags: uninsdeletevalue; Tasks: association
Root: HKA; Subkey: "Software\Classes\SYNTRA.Project"; ValueType: string; ValueName: ""; ValueData: "SYNTRA project"; Flags: uninsdeletekey; Tasks: association
Root: HKA; Subkey: "Software\Classes\SYNTRA.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\SYNTRA.exe,0"; Tasks: association
Root: HKA; Subkey: "Software\Classes\SYNTRA.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\SYNTRA.exe"" ""%1"""; Tasks: association

[Run]
Filename: "{app}\SYNTRA.exe"; Description: "{cm:LaunchProgram,SYNTRA}"; Flags: nowait postinstall skipifsilent
