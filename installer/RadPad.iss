; Inno Setup script for RadPad. The Release build runs it (see the CreateInstaller target in
; RadPad\RadPad.vcxproj), passing these on the command line:
;   /DAppVersion=1.0.0  /DPlatform=x64  /DSourceDir=<folder of files to install>  /DOutputDir=<where to write setup>
; SourceDir is the folder the build stages the files needed to run RadPad in, the same ones the zip has
; (see StagePackageFiles and PackageExclude in RadPad\RadPad.vcxproj), so this script installs all of it.
;
; A ReleaseShared build also passes /DFramework=1 and the Windows App SDK's versions, read from its NuGet package:
;   /DRuntimeRelease=1.7.260224002  /DRuntimeMajorMinor=1.7  /DRuntimeMinVersion=7000.785.2325.0
; That makes RadPad-<platform>-framework-setup.exe, for the build that uses the shared Windows App Runtime rather
; than carrying its own copy. It installs that runtime too if the PC doesn't have it (see [Code] at the end).
;
; It can also be built by hand with ISCC.exe from the repository root, after a Release build.
; Needs Inno Setup 6.1 or later, for downloading the runtime.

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
#ifndef RuntimeRelease
  #define RuntimeRelease "1.7.260224002"
#endif
#ifndef RuntimeMajorMinor
  #define RuntimeMajorMinor "1.7"
#endif
#ifndef RuntimeMinVersion
  #define RuntimeMinVersion "7000.785.2325.0"
#endif
#if Ver < EncodeVer(6, 1, 0)
  #error Inno Setup 6.1 or later is needed.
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
  #define RuntimeArchitecture "x86"
#elif Platform == "ARM64"
  #define RuntimeArchitecture "arm64"
#else
  #define RuntimeArchitecture "x64"
#endif
; Microsoft's installer for the Windows App Runtime release RadPad was built with.
#define RuntimeInstallerUrl "https://aka.ms/windowsappsdk/" + RuntimeMajorMinor + "/" + RuntimeRelease + "/windowsappruntimeinstall-" + RuntimeArchitecture + ".exe"

[Code]
// The framework version needs the Windows App Runtime {#RuntimeMajorMinor}, version {#RuntimeMinVersion} or later, for
// its architecture. If the PC doesn't have it, the installer downloads Microsoft's runtime installer and runs it
// quietly before installing RadPad: for the current user, or for everyone when installing for all users (as
// administrator). If that fails, RadPad is installed anyway; it offers the download itself when it starts.
var
  DownloadPage: TDownloadWizardPage;
  RuntimeState: Integer; // 0 not checked yet, 1 installed, 2 missing
  RuntimeDownloaded: Boolean;

// 0 when the runtime is installed, 1 when it isn't, 2 when that can't be told.
function CheckRuntime(): Integer;
var
  Script: String;
  ResultCode: Integer;
begin
  // The framework package for this architecture, new enough. Windows 10 also needs the package that lets
  // unpackaged apps use it (the DDLM); Windows 11 has that built in.
  Script :=
    'try { ' +
      '$min = [version]''{#RuntimeMinVersion}''; ' +
      '$found = { param($name) [bool](Get-AppxPackage -Name $name | Where-Object { $_.Architecture -eq ''{#RuntimeArchitecture}'' -and [version]$_.Version -ge $min }) }; ' +
      'if (-not (& $found ''Microsoft.WindowsAppRuntime.{#RuntimeMajorMinor}'')) { exit 1 }; ' +
      'if ([Environment]::OSVersion.Version.Build -lt 22000 -and -not (& $found ''Microsoft.WinAppRuntime.DDLM.*'')) { exit 1 }; ' +
      'exit 0 ' +
    '} catch { exit 2 }';
  // The 64-bit PowerShell on 64-bit Windows: Get-AppxPackage doesn't work in the 32-bit one.
  if Exec(ExpandConstant('{sysnative}\WindowsPowerShell\v1.0\powershell.exe'),
          '-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "' + Script + '"',
          '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode >= 0) and (ResultCode <= 2) then
    Result := ResultCode
  else
    Result := 2;
  Log(Format('Windows App Runtime {#RuntimeMajorMinor} >= {#RuntimeMinVersion} ({#RuntimeArchitecture}) check: %d', [Result]));
end;

// Whether the runtime needs installing. Checked once; when it can't be told, it's assumed to be there.
function RuntimeMissing(): Boolean;
begin
  if RuntimeState = 0 then
  begin
    if CheckRuntime() = 1 then
      RuntimeState := 2
    else
      RuntimeState := 1;
  end;
  Result := RuntimeState = 2;
end;

procedure InitializeWizard();
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), 'Downloading the Windows App Runtime {#RuntimeMajorMinor}, which RadPad needs...', nil);
end;

// Interactive installs download it with a progress page when Install is clicked.
function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = wpReady) and RuntimeMissing() and not RuntimeDownloaded then
  begin
    DownloadPage.Clear;
    DownloadPage.Add('{#RuntimeInstallerUrl}', 'WindowsAppRuntimeInstall.exe', '');
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
        RuntimeDownloaded := True;
      except
        if not DownloadPage.AbortedByUser then
          Log('Downloading the Windows App Runtime failed: ' + GetExceptionMessage);
        Result := MsgBox('The Windows App Runtime {#RuntimeMajorMinor}, which RadPad needs, couldn''t be downloaded:' + #13#10 +
                         AddPeriod(GetExceptionMessage) + #13#10#13#10 +
                         'Install RadPad anyway? It will offer to download the runtime when it starts.',
                         mbConfirmation, MB_YESNO) = IDYES;
      end;
    finally
      DownloadPage.Hide;
    end;
  end;
end;

// Installs the runtime before RadPad's files. Silent installs download it here, without a progress page.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Result := '';
  if not RuntimeMissing() then
    exit;
  if not RuntimeDownloaded then
  begin
    try
      DownloadTemporaryFile('{#RuntimeInstallerUrl}', 'WindowsAppRuntimeInstall.exe', '', nil);
      RuntimeDownloaded := True;
    except
      Log('Downloading the Windows App Runtime failed: ' + GetExceptionMessage);
    end;
  end;
  if RuntimeDownloaded then
  begin
    WizardForm.PreparingLabel.Caption := 'Installing the Windows App Runtime {#RuntimeMajorMinor}...';
    WizardForm.PreparingLabel.Visible := True;
    if Exec(ExpandConstant('{tmp}\WindowsAppRuntimeInstall.exe'), '--quiet', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
      Log(Format('Windows App Runtime installer exit code: 0x%.8x', [ResultCode]))
    else
      Log('Windows App Runtime installer couldn''t be started: ' + SysErrorMessage(ResultCode));
    WizardForm.PreparingLabel.Visible := False;
  end;
  // Judged by whether it's installed now, rather than the exit code: installing for everyone can fail and fall
  // back to the current user, which is enough.
  if CheckRuntime() = 1 then
    SuppressibleMsgBox('The Windows App Runtime {#RuntimeMajorMinor}, which RadPad needs, couldn''t be installed. ' +
                       'RadPad will be installed anyway, and will offer to download the runtime when it starts.',
                       mbInformation, MB_OK, IDOK)
  else
    RuntimeState := 1;
end;
#endif
