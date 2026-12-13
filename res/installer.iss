; Inno Setup script for Dell Toolbox.
; Build on Windows (after a portable build produced stage\dell-toolbox):
;   ISCC res\installer.iss /DStageDir=stage\dell-toolbox /DAppVersion=1.0
; Output: dist\DellToolbox-<version>-setup.exe

#define AppName "Dell Toolbox"
#define AppExe "dell-toolbox.exe"
#ifndef AppVersion
#define AppVersion "0.0.0-dev"
#endif
#ifndef StageDir
#define StageDir "stage\dell-toolbox"
#endif

[Setup]
AppId={{7A6E2D9B-52C4-4B8A-9C31-D3F0A1B2C701}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=dell-toolbox contributors (unofficial zh-CN localization)
AppPublisherURL=https://github.com/XiaoliChan/dell-toolbox
AppSupportURL=https://github.com/XiaoliChan/dell-toolbox
AppUpdatesURL=https://github.com/XiaoliChan/dell-toolbox/releases
AppComments={cm:UnofficialNote}
UninstallDisplayName={cm:UninstallName}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DefaultDirName={autopf64}\Dell Toolbox
DefaultGroupName={#AppName}
; the app itself requires administrator (UAC manifest)
PrivilegesRequired=admin
OutputBaseFilename=DellToolbox-{#AppVersion}-setup
OutputDir=dist
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
Uninstallable=yes

[Languages]
; Simplified Chinese first: Windows picks it automatically on a Chinese system,
; the language dialog stays available for English users.
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
english.UnofficialNote=Unofficial Simplified Chinese localization of Dell Toolbox (GPLv3). Original project by XiaoliChan.
english.UninstallName=Dell Toolbox (unofficial zh-CN)
chinesesimplified.UnofficialNote=Dell Toolbox 非官方简体中文汉化版（GPLv3 开源许可）。原作者：XiaoliChan。
chinesesimplified.UninstallName=Dell Toolbox 中文版（非官方）

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
; runascurrentuser: launch with Setup's elevated token - the app's manifest
; requires administrator, and postinstall runs de-elevated by default
; (CreateProcess failed; code 740).
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent runascurrentuser

[UninstallRun]
; remove the autostart scheduled task the app may have created
Filename: "schtasks"; Parameters: "/Delete /TN DellToolbox /F"; Flags: runhidden; RunOnceId: "DelAutostartTask"
