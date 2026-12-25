; FlowAlbum Windows Installer Script (Inno Setup 6)
; Builds a self-contained, zero-dependency, modern Windows 10/11 Setup executable.

#define MyAppName "FlowAlbum"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "FlowAlbum"
#define MyAppExeName "FlowAlbum.exe"

[Setup]
AppId={{9A7B6D1E-42C8-4F91-B32E-8C5F4A0E12D9}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\build
OutputBaseFilename=FlowAlbum-Setup-v{#MyAppVersion}
SetupIconFile=..\assets\flowalbum.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
DisableProgramGroupPage=yes
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Default.isl"

[Messages]
SetupWindowTitle=安装 — %1
WelcomeLabel1=欢迎安装 [name]
WelcomeLabel2=即将把 [name/ver] 安装到这台电脑上。%n%nFlowAlbum V1.0 是一款原生高性能专辑音乐播放器，支持全格式无损音频与 CUE 分轨、Apple Music 级逐字动态歌词、3D 书脊唱片柜与 7 大主题、本地专辑标签/封面编辑与批量补全、10 段 GEQ/PEQ、双耳机同步输出以及实体 CD 播放与抓轨。%n%n点击「下一步」继续安装。
ClickNext=点击「下一步」继续，或点击「取消」退出安装。
ButtonBack=< 上一步(&B)
ButtonNext=下一步(&N) >
ButtonInstall=开始安装(&I)
ButtonCancel=取消
ButtonFinish=完成(&F)
ButtonBrowse=浏览(&R)...
WizardSelectDir=选择安装位置
SelectDirDesc=您希望将 [name] 安装到哪里？
SelectDirLabel3=安装程序将把 [name] 安装到以下文件夹中。
SelectDirBrowseLabel=若要继续，请点击「下一步」。如需更改安装位置，请点击「浏览」。
DiskSpaceGBLabel=至少需要 [gb] GB 的可用磁盘空间。
DiskSpaceMBLabel=至少需要 [mb] MB 的可用磁盘空间。
WizardSelectTasks=选择附加任务
SelectTasksDesc=您希望执行哪些附加操作？
SelectTasksLabel2=请选择安装 [name] 时要执行的附加任务，然后点击「下一步」。
WizardReady=准备安装
ReadyLabel1=安装程序已准备好将 [name] 安装到您的电脑中。
ReadyLabel2a=点击「开始安装」继续，或点击「上一步」检查或更改设置。
WizardInstalling=正在安装
InstallingLabel=正在安装 [name]，请稍候...
FinishedHeadingLabel=[name] 安装完成
FinishedLabelNoIcons=[name] 已成功安装到您的电脑上。
FinishedLabel=[name] 已成功安装到您的电脑上。您可以通过桌面或开始菜单快捷方式随时打开它。
ClickFinish=点击「完成」退出安装向导。
RunEntryShellExec=打开 %1

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加快捷方式:"

[Files]
Source: "..\build\dist_stage\FlowAlbum\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\{#MyAppExeName}"
Name: "{group}\卸载 {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; IconFilename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "立即启动 {#MyAppName}"; Flags: nowait postinstall skipifsilent
