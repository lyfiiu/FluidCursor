; FluidCursor Inno Setup 6 Installer Script (UTF-8 with BOM)
; Builds FluidCursor-win64-setup.exe for Windows 10/11 x64

#ifndef MyAppVersion
  #define MyAppVersion "2.9.0"
#endif

#define MyAppName "FluidCursor"
#define MyAppPublisher "FluidCursor Contributors"
#define MyAppURL "https://github.com/lyfiiu/FluidCursor"
#define MyAppExeName "FluidCursor.exe"

[Setup]
AppId={{7A9E4C1B-5F82-4D9E-A3E1-8C4B6D2E9F10}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
VersionInfoVersion={#MyAppVersion}.0
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}
VersionInfoDescription=FluidCursor Setup
VersionInfoCopyright=MIT License - lyfiiu
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
AllowNoIcons=yes
PrivilegesRequired=admin
#if VER >= 0x06030000
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#else
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
#endif
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=FluidCursor-win64-setup
SetupIconFile=..\assets\FluidCursor.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UsePreviousAppDir=yes
UsePreviousTasks=yes
CloseApplications=no
RestartApplications=no
ShowLanguageDialog=auto

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
Name: "portuguese"; MessagesFile: "compiler:Languages\Portuguese.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[CustomMessages]
english.TaskAutoStart=Launch FluidCursor automatically when Windows starts
english.TaskUIAccess=Enable System UI Overlay (UIAccess — renders over Start Menu, Taskbar and IME)
english.TaskDesktopIcon=Create a desktop shortcut
english.UninstallRemoveConfig=Do you also want to delete your saved FluidCursor settings in %APPDATA%\FluidCursor?

chinesesimplified.TaskAutoStart=开机自动启动 FluidCursor
chinesesimplified.TaskUIAccess=启用系统界面覆盖（UIAccess，在开始菜单、任务栏与输入法之上正常显示）
chinesesimplified.TaskDesktopIcon=创建桌面快捷方式
chinesesimplified.UninstallRemoveConfig=是否同时删除保存在 %APPDATA%\FluidCursor 中的个人配置？

german.TaskAutoStart=FluidCursor automatisch mit Windows starten
german.TaskUIAccess=System-UI-Overlay aktivieren (UIAccess — über Startmenü, Taskleiste und IME)
german.TaskDesktopIcon=Desktop-Verknüpfung erstellen
german.UninstallRemoveConfig=Möchten Sie auch Ihre gespeicherten FluidCursor-Einstellungen in %APPDATA%\FluidCursor löschen?

spanish.TaskAutoStart=Iniciar FluidCursor automáticamente con Windows
spanish.TaskUIAccess=Activar superposición de interfaz del sistema (UIAccess — sobre Menú Inicio, barra de tareas e IME)
spanish.TaskDesktopIcon=Crear un acceso directo en el escritorio
spanish.UninstallRemoveConfig=¿Desea eliminar también la configuración guardada de FluidCursor en %APPDATA%\FluidCursor?

french.TaskAutoStart=Lancer FluidCursor automatiquement au démarrage de Windows
french.TaskUIAccess=Activer la superposition système (UIAccess — au-dessus du menu Démarrer, barre des tâches et IME)
french.TaskDesktopIcon=Créer un raccourci sur le bureau
french.UninstallRemoveConfig=Voulez-vous également supprimer vos paramètres FluidCursor enregistrés dans %APPDATA%\FluidCursor ?

italian.TaskAutoStart=Avvia FluidCursor automaticamente all'avvio di Windows
italian.TaskUIAccess=Abilita sovrapposizione UI di sistema (UIAccess — sopra menu Start, barra delle applicazioni e IME)
italian.TaskDesktopIcon=Crea un collegamento sul desktop
italian.UninstallRemoveConfig=Vuoi eliminare anche le impostazioni salvate di FluidCursor in %APPDATA%\FluidCursor?

portuguese.TaskAutoStart=Iniciar o FluidCursor automaticamente com o Windows
portuguese.TaskUIAccess=Ativar sobreposição da interface do sistema (UIAccess — sobre Menu Iniciar, barra de tarefas e IME)
portuguese.TaskDesktopIcon=Criar um atalho na área de trabalho
portuguese.UninstallRemoveConfig=Deseja excluir também as configurações salvas do FluidCursor em %APPDATA%\FluidCursor?

russian.TaskAutoStart=Запускать FluidCursor автоматически при входе в Windows
russian.TaskUIAccess=Включить системное наложение (UIAccess — поверх меню «Пуск», панели задач и IME)
russian.TaskDesktopIcon=Создать ярлык на рабочем столе
russian.UninstallRemoveConfig=Удалить также сохранённые настройки FluidCursor в %APPDATA%\FluidCursor?

[Tasks]
Name: "autostart"; Description: "{cm:TaskAutoStart}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "uiaccess"; Description: "{cm:TaskUIAccess}"; GroupDescription: "{cm:AdditionalIcons}"; Check: IsTargetInProgramFiles
Name: "desktopicon"; Description: "{cm:TaskDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\build\FluidCursor.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\locales\*.json"; DestDir: "{app}\locales"; Flags: ignoreversion
Source: "..\config.json"; DestDir: "{app}"; Flags: onlyifdoesntexist
Source: "..\restore_cursor.ps1"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.zh-CN.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FluidCursor"; ValueData: """{app}\{#MyAppExeName}"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
; Interactive wizard: checkbox on Finish page, launches non-elevated via explorer.exe so TokenUIAccess=1 works!
Filename: "{win}\explorer.exe"; Parameters: """{app}\{#MyAppExeName}"""; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
; Silent auto-upgrade (/SILENT or /VERYSILENT): automatically relaunch non-elevated via explorer.exe!
Filename: "{win}\explorer.exe"; Parameters: """{app}\{#MyAppExeName}"""; Flags: nowait skipifnotsilent

[Code]
const
  WM_CLOSE = $0010;
  SYNCHRONIZE = $00100000;
  SPI_SETCURSORS = $0057;

function FindWindowW(lpClassName: string; lpWindowName: Longint): Cardinal;
  external 'FindWindowW@user32.dll stdcall';
function PostMessageW(hWnd: Cardinal; Msg: Cardinal; wParam, lParam: Longint): Integer;
  external 'PostMessageW@user32.dll stdcall';
function GetWindowThreadProcessId(hWnd: Cardinal; var lpdwProcessId: Cardinal): Cardinal;
  external 'GetWindowThreadProcessId@user32.dll stdcall';
function OpenProcess(dwDesiredAccess: Cardinal; bInheritHandle: Integer; dwProcessId: Cardinal): Cardinal;
  external 'OpenProcess@kernel32.dll stdcall';
function WaitForSingleObject(hHandle: Cardinal; dwMilliseconds: Cardinal): Cardinal;
  external 'WaitForSingleObject@kernel32.dll stdcall';
function CloseHandle(hObject: Cardinal): Integer;
  external 'CloseHandle@kernel32.dll stdcall';
function SystemParametersInfoW(uiAction, uiParam: Cardinal; pvParam: Longint; fWinIni: Cardinal): Integer;
  external 'SystemParametersInfoW@user32.dll stdcall';

function NormalizePath(const P: string): string;
begin
  Result := Lowercase(RemoveBackslashUnlessRoot(P));
end;

function IsUnderDir(const Candidate, BaseDir: string): Boolean;
var
  C, B: string;
begin
  C := NormalizePath(Candidate);
  B := NormalizePath(BaseDir);
  Result := (B <> '') and (Length(C) >= Length(B)) and (Copy(C, 1, Length(B)) = B) and
            ((Length(C) = Length(B)) or (Copy(C, Length(B) + 1, 1) = '\'));
end;

function IsTargetInProgramFiles: Boolean;
var
  AppDir, Pf64, Pf32: string;
begin
  AppDir := WizardDirValue;
  Pf64 := ExpandConstant('{commonpf64}');
  Pf32 := ExpandConstant('{commonpf32}');
  Result := IsUnderDir(AppDir, Pf64) or IsUnderDir(AppDir, Pf32);
end;

procedure StopRunningFluidCursor;
var
  Hwnd, Pid, HProc: Cardinal;
  ResultCode: Integer;
begin
  { Gracefully close FluidCursorHost so it restores cursors cleanly }
  Hwnd := FindWindowW('FluidCursorHostWindowClass', 0);
  if Hwnd <> 0 then
  begin
    Pid := 0;
    GetWindowThreadProcessId(Hwnd, Pid);
    PostMessageW(Hwnd, WM_CLOSE, 0, 0);
    if Pid <> 0 then
    begin
      HProc := OpenProcess(SYNCHRONIZE, 0, Pid);
      if HProc <> 0 then
      begin
        WaitForSingleObject(HProc, 2500);
        CloseHandle(HProc);
      end;
    end;
    Sleep(250);
  end;

  { Ensure no lingering FluidCursor.exe locks remain (e.g. watchdog exiting) }
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM FluidCursor.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(250);

  { Always restore native Windows system cursors immediately }
  SystemParametersInfoW(SPI_SETCURSORS, 0, 0, 0);
end;

function PrepareToInstall(var NeedsRestart: Boolean): string;
begin
  StopRunningFluidCursor;
  Result := '';
end;

procedure CleanupAutoStartIfPointingTo(const ExePath: string);
var
  CurVal, TargetExe: string;
begin
  if RegQueryStringValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'FluidCursor', CurVal) then
  begin
    TargetExe := Lowercase(ExePath);
    if Pos(TargetExe, Lowercase(CurVal)) > 0 then
    begin
      RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'FluidCursor');
    end;
  end;
end;

procedure CleanupAutoStartIfPointingToApp;
begin
  CleanupAutoStartIfPointingTo(ExpandConstant('{app}\{#MyAppExeName}'));
end;

{ Issue #86: If the user previously enabled standalone one-click UIAccess from a custom/portable
  install, FluidCursor created a non-installer copy in C:\Program Files\FluidCursor (no unins000.exe).
  When installing/upgrading to another folder, migrate any config.json to %APPDATA%\FluidCursor and
  remove the stale Program Files copy so two versions never coexist. }
procedure CleanupStaleProgramFilesUIAccessCopy;
var
  PfDir, PfExe, PfCfg, AppDataDir, DstCfg: string;
begin
  PfDir := ExpandConstant('{commonpf64}\{#MyAppName}');
  if NormalizePath(ExpandConstant('{app}')) = NormalizePath(PfDir) then
    Exit;

  PfExe := PfDir + '\{#MyAppExeName}';
  if (not FileExists(PfExe)) or FileExists(PfDir + '\unins000.exe') then
    Exit;

  PfCfg := PfDir + '\config.json';
  AppDataDir := ExpandConstant('{userappdata}\{#MyAppName}');
  DstCfg := AppDataDir + '\config.json';
  if FileExists(PfCfg) and (not FileExists(DstCfg)) then
  begin
    ForceDirectories(AppDataDir);
    CopyFile(PfCfg, DstCfg, False);
  end;

  if not WizardIsTaskSelected('autostart') then
  begin
    CleanupAutoStartIfPointingTo(PfExe);
  end;

  DeleteFile(PfExe);
  if FileExists(PfCfg) and FileExists(DstCfg) then
    DeleteFile(PfCfg);
  if DirExists(PfDir + '\locales') then
    DelTree(PfDir + '\locales', True, True, True);
  RemoveDir(PfDir);
end;

procedure RunHelperInTemp(const Args: string);
var
  SrcExe, HelperExe: string;
  ResultCode: Integer;
begin
  SrcExe := ExpandConstant('{app}\{#MyAppExeName}');
  HelperExe := ExpandConstant('{tmp}\FluidCursor_setup_helper.exe');
  if FileExists(SrcExe) then
  begin
    if CopyFile(SrcExe, HelperExe, False) then
    begin
      Exec(HelperExe, Args, '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
      DeleteFile(HelperExe);
    end;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  TargetExe: string;
begin
  if CurStep = ssPostInstall then
  begin
    if not WizardIsTaskSelected('autostart') then
    begin
      CleanupAutoStartIfPointingToApp;
    end;

    CleanupStaleProgramFilesUIAccessCopy;

    TargetExe := ExpandConstant('{app}\{#MyAppExeName}');
    if WizardIsTaskSelected('uiaccess') and IsTargetInProgramFiles then
    begin
      RunHelperInTemp('--configure-uiaccess "' + TargetExe + '"');
    end
    else
    begin
      { Remove any stale local UIAccess cert if user disabled UIAccess }
      RunHelperInTemp('--cleanup-uiaccess-cert');
    end;
    SystemParametersInfoW(SPI_SETCURSORS, 0, 0, 0);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  AppDataDir: string;
begin
  if CurUninstallStep = usUninstall then
  begin
    StopRunningFluidCursor;
    RunHelperInTemp('--cleanup-uiaccess-cert');
    CleanupAutoStartIfPointingToApp;
  end
  else if CurUninstallStep = usPostUninstall then
  begin
    SystemParametersInfoW(SPI_SETCURSORS, 0, 0, 0);
    AppDataDir := ExpandConstant('{userappdata}\FluidCursor');
    if (not UninstallSilent) and DirExists(AppDataDir) then
    begin
      if MsgBox(CustomMessage('UninstallRemoveConfig'), mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        DelTree(AppDataDir, True, True, True);
      end;
    end;
  end;
end;
