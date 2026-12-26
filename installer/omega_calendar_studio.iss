; Inno Setup script for Omega Calendar Studio (Windows x64)
#ifndef MyAppVersion
  #define MyAppVersion "2.4.0"
#endif
#define MyAppName "Omega Calendar Studio"
#define MyAppPublisher "Omega Offset Printers"
#define MyAppExeName "omega-calendar-studio.exe"

[Setup]
AppId={{8D6B5F2E-3B61-4C4B-9C4D-9E71D23F2027}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
OutputBaseFilename=OmegaCalendarStudio-Setup-{#MyAppVersion}-x64
OutputDir=..\release
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
SetupIconFile=..\resources\brand\calendar.ico
WizardImageFile=welcome.bmp
WizardSmallImageFile=badge.bmp
WizardImageStretch=yes
DisableWelcomePage=no
DisableDirPage=no
DisableReadyPage=no
DisableProgramGroupPage=no
UninstallDisplayIcon={app}\{#MyAppExeName}
AppPublisherURL=https://github.com/pastemedia/Omega-Calendar-Designer
AppUpdatesURL=https://github.com/pastemedia/Omega-Calendar-Designer/releases/latest
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription={#MyAppName} Setup
VersionInfoVersion={#MyAppVersion}
VersionInfoProductVersion={#MyAppVersion}
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog

[Files]
Source: "..\dist\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent

[Messages]
WelcomeLabel1=Install Omega Calendar Studio {#MyAppVersion}
WelcomeLabel2=Design multilingual calendars and prepare them for print.%n%nAuthor   SB Luwang%nPublisher   {#MyAppPublisher}%n%nChoose an installation folder and shortcuts on the following screens. Studio checks GitHub for updates once a day on startup. You can turn this off in Help.
FinishedLabel=Omega Calendar Studio is ready. Open a calendar project or choose New calendar to get started.
