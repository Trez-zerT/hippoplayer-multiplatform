#ifndef MyAppVersion
#define MyAppVersion "0.0.0"
#endif
#ifndef SourceDir
#define SourceDir "."
#endif
#ifndef OutputDir
#define OutputDir "."
#endif

[Setup]
AppId={{D13DA407-29AA-4D91-A55C-40C64DA0B67A}
AppName=HippoPlayer
AppVersion={#MyAppVersion}
AppVerName=HippoPlayer {#MyAppVersion}
AppPublisher=HippoPlayer contributors
AppPublisherURL=https://github.com/Trez-zerT/hippoplayer-multiplatform
AppSupportURL=https://github.com/Trez-zerT/hippoplayer-multiplatform/issues
DefaultDirName={autopf}\HippoPlayer
DefaultGroupName=HippoPlayer
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=HippoPlayer-{#MyAppVersion}-windows-x64-setup
SetupIconFile=hippo.ico
UninstallDisplayIcon={app}\HippoPlayer.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no
SetupLogging=yes
ChangesAssociations=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked
Name: "playlists"; Description: "Associate playlist files (.m3u, .m3u8, .pls) with HippoPlayer"; GroupDescription: "File associations:"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\HippoPlayer"; Filename: "{app}\HippoPlayer.exe"
Name: "{autodesktop}\HippoPlayer"; Filename: "{app}\HippoPlayer.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.m3u"; ValueType: string; ValueName: ""; ValueData: "HippoPlayer.Playlist"; Flags: uninsdeletevalue; Tasks: playlists
Root: HKA; Subkey: "Software\Classes\.m3u8"; ValueType: string; ValueName: ""; ValueData: "HippoPlayer.Playlist"; Flags: uninsdeletevalue; Tasks: playlists
Root: HKA; Subkey: "Software\Classes\.pls"; ValueType: string; ValueName: ""; ValueData: "HippoPlayer.Playlist"; Flags: uninsdeletevalue; Tasks: playlists
Root: HKA; Subkey: "Software\Classes\HippoPlayer.Playlist"; ValueType: string; ValueName: ""; ValueData: "HippoPlayer playlist"; Flags: uninsdeletekeyifempty; Tasks: playlists
Root: HKA; Subkey: "Software\Classes\HippoPlayer.Playlist\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\HippoPlayer.exe,0"; Tasks: playlists
Root: HKA; Subkey: "Software\Classes\HippoPlayer.Playlist\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\HippoPlayer.exe"" ""%1"""; Tasks: playlists
Root: HKA; Subkey: "Software\HippoPlayer\Install"; ValueType: string; ValueName: "Location"; ValueData: "{app}"; Flags: uninsdeletekey

[Run]
Filename: "{app}\HippoPlayer.exe"; Description: "Launch HippoPlayer"; Flags: nowait postinstall skipifsilent
Filename: "{app}\HippoPlayer.exe"; Flags: nowait runasoriginaluser; Check: ShouldRelaunchAllUsers
Filename: "{app}\HippoPlayer.exe"; Flags: nowait; Check: ShouldRelaunchCurrentUser

[Code]
function ShouldRelaunch(): Boolean;
begin
  Result := ExpandConstant('{param:RELAUNCH|0}') = '1';
end;

function ShouldRelaunchAllUsers(): Boolean;
begin
  Result := ShouldRelaunch() and IsAdminInstallMode();
end;

function ShouldRelaunchCurrentUser(): Boolean;
begin
  Result := ShouldRelaunch() and not IsAdminInstallMode();
end;
