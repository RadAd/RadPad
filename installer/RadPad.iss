; Inno Setup script for RadPad. The Release build runs it (see the CreateInstaller target in
; RadPad\RadPad.vcxproj), passing these on the command line:
;   /DAppVersion=1.0.0  /DPlatform=x64  /DSourceDir=<folder of files to install>  /DOutputDir=<where to write setup>
; SourceDir is the folder the build stages the files needed to run RadPad in, the same ones the zip has
; (see StagePackageFiles and PackageExclude in RadPad\RadPad.vcxproj), so this script installs all of it.
; and, for a ReleaseShared build, /DFramework=1. That makes RadPad-<platform>-framework-setup.exe, for the
; build that uses the shared Windows App Runtime rather than carrying its own copy.
; It can also be built by hand with ISCC.exe from the repository root, after a Release build.

#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
#ifndef Platform
  #define Platform "x64"
#endif
#ifndef SourceDir
  #define SourceDir "..\RadPad\RadPad\x64\Release\package\RadPad"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif

[Setup]
; AppId identifies RadPad to Windows across versions, so a new installer upgrades the old install.
; Never change it.
AppId={{6E3F2B8A-9C41-4D7E-A5B2-3F8C1D0E7A64}
AppName=RadPad
AppVersion={#AppVersion}
AppVerName=RadPad {#AppVersion}
VersionInfoVersion={#AppVersion}
; Installs for the current user, without needing administrator rights, into
; %LOCALAPPDATA%\Programs\RadPad. The user can choose to install for everyone instead.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\RadPad
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
#ifdef Framework
OutputBaseFilename=RadPad-{#Platform}-framework-setup
#else
OutputBaseFilename=RadPad-{#Platform}-setup
#endif
SetupIconFile=..\RadPad\RadPad.ico
UninstallDisplayIcon={app}\RadPad.exe
UninstallDisplayName=RadPad
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
; Close a running RadPad before replacing its files.
CloseApplications=force
ChangesAssociations=yes
#if Platform == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#elif Platform == "ARM64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
#endif
MinVersion=10.0.17763

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked
Name: "openwith"; Description: "Add RadPad to ""Open with"" for text and code files"
Name: "contextmenu"; Description: "Add ""Edit with RadPad"" when right-clicking any file"; Flags: unchecked

[Files]
; The files needed to run RadPad, as staged by the build.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; Files earlier versions installed that RadPad doesn't need (see PackageExclude in RadPad\RadPad.vcxproj).
Type: files; Name: "{app}\Microsoft.Web.WebView2.Core.*"
Type: files; Name: "{app}\Microsoft.UI.Xaml\Assets\map.html"
Type: files; Name: "{app}\Microsoft.Windows.AI.*"
Type: files; Name: "{app}\Microsoft.Windows.Workloads*"
Type: files; Name: "{app}\Microsoft.Windows.Private.Workloads.*"
Type: files; Name: "{app}\workloads*.json"
Type: filesandordirs; Name: "{app}\NpuDetect"
Type: files; Name: "{app}\Microsoft.Windows.Vision*.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Internal.Vision.winmd"
Type: files; Name: "{app}\Microsoft.Windows.SemanticSearch.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Widgets.*"
Type: files; Name: "{app}\Microsoft.Windows.PushNotifications.winmd"
Type: files; Name: "{app}\PushNotificationsLongRunningTask.ProxyStub.dll"
Type: files; Name: "{app}\WindowsAppSdk.AppxDeploymentExtensions*"
Type: files; Name: "{app}\WindowsAppRuntime.DeploymentExtensions.OneCore.dll"
Type: files; Name: "{app}\WindowsAppRuntime.png"
Type: files; Name: "{app}\RestartAgent.exe"
#ifdef Framework
; Installing this over the self-contained version: remove that version's copy of the Windows App SDK
; runtime, so only the shared runtime is used. The files this installer needs are copied afterwards.
Type: files; Name: "{app}\*.dll"
Type: files; Name: "{app}\*.winmd"
Type: files; Name: "{app}\*.pri"
Type: filesandordirs; Name: "{app}\Microsoft.UI.Xaml"
; The runtime's translations, in folders named after languages (en-us, zh-CN, sr-Latn-RS...).
Type: filesandordirs; Name: "{app}\*-*"
#endif

[Icons]
Name: "{autoprograms}\RadPad"; Filename: "{app}\RadPad.exe"
Name: "{autodesktop}\RadPad"; Filename: "{app}\RadPad.exe"; Tasks: desktopicon

[Registry]
; "Open with": a file type for RadPad, listed for each extension without becoming its default program.
; HKA is HKEY_CURRENT_USER for a per-user install and HKEY_LOCAL_MACHINE for an all-users one.
Root: HKA; Subkey: "Software\Classes\RadPad.Document"; ValueType: string; ValueData: "RadPad document"; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\RadPad.Document\DefaultIcon"; ValueType: string; ValueData: "{app}\RadPad.exe,0"; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\RadPad.Document\shell\open\command"; ValueType: string; ValueData: """{app}\RadPad.exe"" ""%1"""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "RadPad"; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\shell\open\command"; ValueType: string; ValueData: """{app}\RadPad.exe"" ""%1"""; Tasks: openwith
#define Extensions "txt log md markdown text bat c c++ cc cfg cjs cmd conf config cpp cs csproj css csx cts cxx editorconfig filters gitconfig go h hh hpp htm html hxx idl inf ini inl ipp ixx java js json jsonc jsx less manifest mjs mts nuspec plist properties props ps1 psd1 psm1 py pyi pyw rc rc2 reg resx rs scss sql svg targets ts tsx vbproj vcxproj webmanifest xaml xhtml xml xsd xsl xslt"
; One pair of entries per extension. Rest (the extensions not done yet) is advanced in the #for itself, as a
; #define inside the #sub would make a new variable there and leave the loop's unchanged.
#define Rest
#sub AddExtension
  #define Ext Copy(Rest, 1, Pos(" ", Rest) - 1)
Root: HKA; Subkey: "Software\Classes\.{#Ext}\OpenWithProgids"; ValueType: string; ValueName: "RadPad.Document"; ValueData: ""; Flags: uninsdeletevalue; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: string; ValueName: ".{#Ext}"; ValueData: ""; Tasks: openwith
#endsub
#for {Rest = Extensions + " "; Len(Rest) > 0; Rest = Copy(Rest, Pos(" ", Rest) + 1, Len(Rest))} AddExtension
; "Edit with RadPad" for any file. On Windows 11 it's under "Show more options".
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad"; ValueType: string; ValueData: "Edit with RadPad"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\RadPad.exe,0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad\command"; ValueType: string; ValueData: """{app}\RadPad.exe"" ""%1"""; Tasks: contextmenu

[Run]
Filename: "{app}\RadPad.exe"; Description: "Start RadPad"; Flags: nowait postinstall skipifsilent

; Settings in %LOCALAPPDATA%\RadPad are the user's, so uninstalling leaves them.

#ifdef Framework
#if Platform == "Win32"
  #define RuntimeArchitecture "X86"
#else
  #define RuntimeArchitecture Platform
#endif
[Code]
// This version needs the Windows App Runtime 1.7 (or a later 1.x). RadPad itself offers to download it when
// it starts without it, but the installer says so up front. Installation goes ahead either way.
function WindowsAppRuntimeInstalled(): Boolean;
var
  ResultCode: Integer;
begin
  // Exit code 0 when a 1.7 runtime package for this architecture is installed for the user. If PowerShell
  // can't be run, assume it's there rather than warn wrongly.
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -Command "if (Get-AppxPackage -Name Microsoft.WindowsAppRuntime.1.7 | Where-Object Architecture -eq ''{#RuntimeArchitecture}'') { exit 0 } else { exit 1 }"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := True
  else
    Result := ResultCode = 0;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ErrorCode: Integer;
begin
  if (CurStep = ssPostInstall) and not WizardSilent() and not WindowsAppRuntimeInstalled() then
  begin
    if MsgBox('RadPad needs the Windows App Runtime 1.7, which isn''t installed on this PC.' + #13#10#13#10 +
              'Open the download page now? Choose the Windows App Runtime installer for 1.7 ({#Platform}).',
              mbConfirmation, MB_YESNO) = IDYES then
      ShellExec('open', 'https://learn.microsoft.com/windows/apps/windows-app-sdk/downloads', '', '', SW_SHOWNORMAL, ewNoWait, ErrorCode);
  end;
end;
#endif
