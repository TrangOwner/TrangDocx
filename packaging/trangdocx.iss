; Bộ cài TrangDocx cho Windows. Tệp này nằm cạnh trangdocx.exe; mở bằng Inno Setup rồi bấm Compile (F9).
[Setup]
AppId={{7C1E2B52-9D3A-4E0B-9C55-5A0D7E3B4F21}
AppName=TrangDocx
AppVersion=0.9.2
AppVerName=TrangDocx 0.9.2 (experimental)
AppPublisher=TrangOwner
DefaultDirName={autopf}\TrangDocx
DefaultGroupName=TrangDocx
DisableProgramGroupPage=yes
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
MinVersion=10.0
OutputDir=setup
OutputBaseFilename=TrangDocx-0.9.2-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\trangdocx.exe
LicenseFile=LICENSE.txt
ChangesAssociations=yes

[Tasks]
Name: desktopicon; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "*"; DestDir: "{app}"; Excludes: "trangdocx.iss,\setup\*"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\TrangDocx"; Filename: "{app}\trangdocx.exe"
Name: "{autodesktop}\TrangDocx"; Filename: "{app}\trangdocx.exe"; Tasks: desktopicon

[Registry]
; chỉ thêm vào danh sách "Mở bằng", không giành tệp .docx của Word
Root: HKA; Subkey: "Software\Classes\Applications\trangdocx.exe\shell\open\command"; ValueType: string; ValueData: """{app}\trangdocx.exe"" ""%1"""; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\trangdocx.exe\SupportedTypes"; ValueType: string; ValueName: ".docx"; ValueData: ""; Flags: uninsdeletekey

[Run]
Filename: "{app}\trangdocx.exe"; Description: "Run TrangDocx"; Flags: nowait postinstall skipifsilent
