; HeatControl — установщик для простого пользователя (Inno Setup 6).
; Сборка: python tools/make_release.py  (передаёт /DAppVersion=<версия>)
; Либо вручную:
;   "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe" /DAppVersion=0.4.6 installer\HeatControl.iss

#ifndef AppVersion
#define AppVersion "0.4.47"
#endif

#define MyAppName "HeatControl"
#define MyAppExeName "HeatControl.exe"

[Setup]
AppId=HeatControl.TPM251
AppName={#MyAppName}
AppVersion={#AppVersion}
AppVerName={#MyAppName} {#AppVersion}
AppPublisher=HeatControl
VersionInfoVersion={#AppVersion}.0
VersionInfoProductVersion={#AppVersion}.0
VersionInfoProductName={#MyAppName}
VersionInfoDescription=Установщик {#MyAppName}
DefaultDirName=C:\hc
UsePreviousAppDir=no
DefaultGroupName={#MyAppName}
DisableDirPage=no
DisableProgramGroupPage=yes
DisableWelcomePage=yes
; Первая страница установщика — та же памятка READ_ME.txt, которая кладётся
; в папку программы. В её начале указаны логин и пароль для первого входа.
InfoBeforeFile=READ_ME.txt
AllowNoIcons=yes
PrivilegesRequired=admin
OutputDir=..\release
OutputBaseFilename=HeatControl_Setup_{#AppVersion}
SetupIconFile=..\resources\icons\tmr251.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#ifndef NoAppMutex
AppMutex=HeatControl
#endif
CloseApplications=no
RestartApplications=no

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Messages]
WizardInfoBefore=HeatControl — памятка перед установкой
InfoBeforeLabel=Прочитайте памятку: в начале указаны логин и пароль для первого входа.
InfoBeforeClickLabel=Нажмите «Далее», чтобы выбрать папку и продолжить установку.
ShowReadmeCheck=Открыть README (логин и пароль для первого входа)

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: checkedonce

[Files]
Source: "..\build\HeatControl.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "READ_ME.txt"; DestDir: "{app}"; Flags: ignoreversion isreadme
Source: "..\history.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\data\help\*"; DestDir: "{app}\data\help"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\build\data\sounds\*"; DestDir: "{app}\data\sounds"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\build\data\seed\*"; DestDir: "{app}\data\seed"; Flags: ignoreversion recursesubdirs createallsubdirs

[Dirs]
; Обычный пользователь должен иметь возможность писать в папку программы:
; иначе встроенное онлайн-обновление не сможет заменить exe и ресурсы.
Name: "{app}"; Permissions: users-modify

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{group}\Удалить {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent
