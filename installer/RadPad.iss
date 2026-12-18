; Inno Setup script for RadPad (Inno Setup 6.3 or later). The Release build runs it (see the CreateInstaller target
; in RadPad\RadPad.vcxproj), passing these on the command line:
;   /DPlatform=x64  /DSourceDir=<folder of files to install>  /DOutputDir=<where to write setup>
; SourceDir is the folder the build stages the files needed to run RadPad in, the same ones the zip has
; (see StagePackageFiles and PackageExclude in RadPad\RadPad.vcxproj), so this script installs all of it.
; The version is RadPad.exe's (from RadPad\Version.h); /DAppVersion=<version> overrides it.
;
; A ReleaseShared build also passes /DFramework=1 and the Windows App Runtime's details, read from the Windows App
; SDK's Runtime NuGet package (see WindowsAppSdkRuntimePackage in RadPad\RadPad.vcxproj):
;   /DRuntimeRelease=2.7.0  /DRuntimeMajorMinor=2.7  /DRuntimePackage=Microsoft.WindowsAppRuntime.2  /DRuntimeMinVersion=2.7.0.0
; RuntimeRelease and RuntimeMajorMinor pick Microsoft's runtime installer to download; RuntimePackage is the runtime's
; framework package, and RuntimeMinVersion the oldest version of it that will do.
; That makes RadPad-<platform>-setup.exe, for the build that uses the shared Windows App Runtime rather
; than carrying its own copy. It installs that runtime too if the PC doesn't have it (see [Code] at the end).
;
; It can also be built by hand with ISCC.exe, after a Release build, for example from the repository root:
;   ISCC installer\RadPad.iss /DPlatform=x64 /DSourceDir=%CD%\dist\package\x64Release\RadPad

#if Ver < EncodeVer(6, 3, 0)
  #error Inno Setup 6.3 or later is needed (for the x64compatible architecture identifier).
#endif
#ifndef SourceDir
  #error SourceDir must name the folder of files to install, e.g. /DSourceDir=<repository>\dist\package\x64Release\RadPad
#endif
#if !FileExists(SourceDir + "\RadPad.exe")
  #error RadPad.exe isn't in SourceDir
#endif
#ifndef AppVersion
  #define AppVersion GetStringFileInfo(SourceDir + "\RadPad.exe", "ProductVersion")
#endif
#if AppVersion == ""
  #error RadPad.exe has no ProductVersion in its version resource
#endif
#ifndef Platform
  #define Platform "x64"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist"
#endif
#ifdef Framework
  #if !Defined(RuntimeRelease) || !Defined(RuntimeMajorMinor) || !Defined(RuntimePackage) || !Defined(RuntimeMinVersion)
    #error Framework=1 needs RuntimeRelease, RuntimeMajorMinor, RuntimePackage and RuntimeMinVersion (the ReleaseShared build passes them).
  #endif
#endif
; Recorded in the registry, so installing the other variant can uninstall this one first (see [Code]).
#ifdef Framework
  #define Variant "shared"
#else
  #define Variant "full"
#endif

[Setup]
; AppId identifies RadPad to Windows across versions, so a new installer upgrades the old install.
; Never change it.
; Both variants share it, so installing one replaces the other. Its uninstall key is named in [Code].
AppId={{6E3F2B8A-9C41-4D7E-A5B2-3F8C1D0E7A64}
AppName=RadPad
AppVersion={#AppVersion}
AppVerName=RadPad {#AppVersion}
; The version resource of the setup .exe itself, numbers only (AppVersion may have a label, such as 1.1.0-beta).
VersionInfoVersion={#GetVersionNumbersString(SourceDir + "\RadPad.exe")}
VersionInfoProductVersion={#GetVersionNumbersString(SourceDir + "\RadPad.exe")}
VersionInfoProductTextVersion={#AppVersion}
VersionInfoDescription=RadPad Setup
; Installs for the current user, without needing administrator rights, into
; %LOCALAPPDATA%\Programs\RadPad. The user can choose to install for everyone instead.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
DefaultDirName={autopf}\RadPad
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
#ifdef Framework
OutputBaseFilename=RadPad-{#Platform}-setup
#else
OutputBaseFilename=RadPad-{#Platform}-full-setup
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
#ifdef Framework
; Only listed when the PC doesn't have a suitable Windows App Runtime.
Name: "runtime"; Description: "Download and install the Windows App Runtime {#RuntimeMajorMinor} from Microsoft (about 120 MB). RadPad needs it."; \
    GroupDescription: "Required component:"; Check: RuntimeMissing
#endif

[Files]
; The files needed to run RadPad, as staged by the build.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
; The built-in language definitions and themes, so those of the version being installed replace them all. Otherwise
; installing an older version over a newer one leaves the newer one's files, which it may not understand (such as a
; tokenizer it doesn't have). The user's own are in %LOCALAPPDATA%\RadPad and aren't touched.
Type: files; Name: "{app}\Languages\*.json"
Type: files; Name: "{app}\Themes\*.json"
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
; The date and time pickers (their translations, in the language folders, are deleted in [Code]), and the metadata
; of SDK features RadPad doesn't use.
Type: files; Name: "{app}\Microsoft.UI.Xaml.Phone.dll"
Type: files; Name: "{app}\Microsoft.UI.Designer.dll"
Type: files; Name: "{app}\Microsoft.Windows.AppNotifications.winmd"
Type: files; Name: "{app}\Microsoft.Windows.AppNotifications.Builder.winmd"
Type: files; Name: "{app}\Microsoft.Windows.BadgeNotifications.winmd"
Type: files; Name: "{app}\Microsoft.Windows.ApplicationModel.Background.winmd"
Type: files; Name: "{app}\Microsoft.Windows.ApplicationModel.Background.UniversalBGTask.winmd"
Type: files; Name: "{app}\Microsoft.Windows.AppLifecycle.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Media.Capture.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Storage.Pickers.winmd"
Type: files; Name: "{app}\Microsoft.Windows.System.Power.winmd"
Type: files; Name: "{app}\Microsoft.Security.Authentication.OAuth.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Security.AccessControl.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Management.Deployment.winmd"
Type: files; Name: "{app}\Microsoft.Windows.Storage.winmd"
Type: files; Name: "{app}\Microsoft.Windows.System.winmd"
#ifndef Framework
; Only the framework version uses the bootstrapper.
Type: files; Name: "{app}\Microsoft.WindowsAppRuntime.Bootstrap.dll"
#endif
; Windows App SDK 1.7 files that 2.7 doesn't have.
Type: files; Name: "{app}\DWriteCore.dll"
Type: files; Name: "{app}\Microsoft.Graphics.Imaging*"
Type: files; Name: "{app}\Microsoft.Graphics.Internal.Imaging.winmd"
Type: files; Name: "{app}\Microsoft.Windows.PrivateCommon.winmd"
Type: files; Name: "{app}\Microsoft.WindowsAppRuntime.Insights.Resource.dll"
Type: files; Name: "{app}\SessionHandleIPCProxyStub.dll"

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
#define Extensions "txt log md markdown text c c++ cc cfg cjs conf config cpp cs csproj css csx cts cxx editorconfig filters gitconfig go h hh hpp htm html hxx idl inf ini inl ipp ixx java json jsonc jsx less lua manifest mjs mts nuspec plist properties props ps1 psd1 psm1 py pyi pyw rc rc2 resx rs scss sql svg targets ts tsx vbproj vcxproj webmanifest xaml xhtml xml xsd xsl xslt"
; One pair of entries per extension. Rest (the extensions not done yet) is advanced in the #for itself, as a
; #define inside the #sub would make a new variable there and leave the loop's unchanged.
#define Rest
#sub AddExtension
  #define Ext Copy(Rest, 1, Pos(" ", Rest) - 1)
Root: HKA; Subkey: "Software\Classes\.{#Ext}\OpenWithProgids"; ValueType: string; ValueName: "RadPad.Document"; ValueData: ""; Flags: uninsdeletevalue; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: string; ValueName: ".{#Ext}"; ValueData: ""; Tasks: openwith
#endsub
#for {Rest = Extensions + " "; Len(Rest) > 0; Rest = Copy(Rest, Pos(" ", Rest) + 1, Len(Rest))} AddExtension
; Types that run when double-clicked (batch files, .reg, .js) aren't in the list: with RadPad among their "Open with"
; programs, double-clicking one asks which program to use instead of running it. Remove the entries an earlier
; version added.
Root: HKA; Subkey: "Software\Classes\.bat\OpenWithProgids"; ValueType: none; ValueName: "RadPad.Document"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\.cmd\OpenWithProgids"; ValueType: none; ValueName: "RadPad.Document"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\.reg\OpenWithProgids"; ValueType: none; ValueName: "RadPad.Document"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\.js\OpenWithProgids"; ValueType: none; ValueName: "RadPad.Document"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: none; ValueName: ".bat"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: none; ValueName: ".cmd"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: none; ValueName: ".reg"; Flags: deletevalue
Root: HKA; Subkey: "Software\Classes\Applications\RadPad.exe\SupportedTypes"; ValueType: none; ValueName: ".js"; Flags: deletevalue
; "Edit with RadPad" for any file. On Windows 11 it's under "Show more options".
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad"; ValueType: string; ValueData: "Edit with RadPad"; Flags: uninsdeletekey; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad"; ValueType: string; ValueName: "Icon"; ValueData: "{app}\RadPad.exe,0"; Tasks: contextmenu
Root: HKA; Subkey: "Software\Classes\*\shell\RadPad\command"; ValueType: string; ValueData: """{app}\RadPad.exe"" ""%1"""; Tasks: contextmenu
; "radpad" in the Run box, Explorer's address bar, "start radpad" and Start-Process, as the MSIX's execution alias
; gives the Store version. It doesn't put RadPad on PATH.
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\RadPad.exe"; ValueType: string; ValueData: "{app}\RadPad.exe"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\RadPad.exe"; ValueType: string; ValueName: "Path"; ValueData: "{app}"
; Which variant is installed (RadPad itself keeps nothing in the registry).
Root: HKA; Subkey: "Software\RadPad"; ValueType: string; ValueName: "InstalledVariant"; ValueData: "{#Variant}"; Flags: uninsdeletevalue uninsdeletekeyifempty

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
#endif

[Code]
#ifdef Framework
// The framework version needs the Windows App Runtime {#RuntimeMajorMinor}, version {#RuntimeMinVersion} or later, for
// its architecture. If the PC doesn't have it, the Tasks page lists the "runtime" task, ticked. With it ticked,
// clicking Install downloads Microsoft's runtime installer and runs it quietly, before RadPad's files are installed.
// Without the runtime, RadPad offers the download itself when it starts.
var
  DownloadPage: TDownloadWizardPage;
  RuntimeState: Integer; // 0 not checked yet, 1 installed, 2 missing
  RuntimeDownloaded: Boolean;

// Whether Windows itself can add the runtime to an unpackaged app (Dynamic Dependencies, in Windows 11 24H2, build
// 26100, and later). The bootstrapper (Microsoft.WindowsAppRuntime.Bootstrap.dll) then uses that and doesn't need
// the DDLM package. It checks for kernelbase.dll's TryCreatePackageDependency2 export, which arrived in that build
// (see MddWin11.h and IsWindowsVersion.h in the Windows App SDK source). Earlier Windows 11 versions need the DDLM
// as Windows 10 does.
function OsHasDynamicDependencies(): Boolean;
var
  Version: TWindowsVersion;
begin
  GetWindowsVersionEx(Version);
  Result := Version.Build >= 26100;
end;

// 0 when the runtime is installed, 1 when it isn't, 2 when that can't be told.
function CheckRuntime(): Integer;
var
  Script, NeedDdlm: String;
  ResultCode: Integer;
begin
  // The framework package ({#RuntimePackage}) for this architecture, at least version {#RuntimeMinVersion} and with
  // the same major version, and before Windows 11 24H2 the package that lets unpackaged apps use it (the DDLM).
  // DDLMs of the 1.x runtimes are numbered 5001.x, 8000.x and so on, so the major version must match. The script
  // exits with 10 or 11, because PowerShell exits with 1 itself when it can't run the script.
  if OsHasDynamicDependencies() then
    NeedDdlm := '$false'
  else
    NeedDdlm := '$true';
  Script :=
    'try { ' +
      '$min = [version]''{#RuntimeMinVersion}''; ' +
      '$found = { param($name) [bool](Get-AppxPackage -Name $name | Where-Object { ' +
        '$v = [version]$_.Version; $_.Architecture -eq ''{#RuntimeArchitecture}'' -and $v.Major -eq $min.Major -and $v -ge $min }) }; ' +
      'if (-not (& $found ''{#RuntimePackage}'')) { exit 11 }; ' +
      'if (' + NeedDdlm + ' -and -not (& $found ''Microsoft.WinAppRuntime.DDLM.*'')) { exit 11 }; ' +
      'exit 10 ' +
    '} catch { exit 12 }';
  // The 64-bit PowerShell on 64-bit Windows: Get-AppxPackage doesn't work in the 32-bit one.
  if Exec(ExpandConstant('{sysnative}\WindowsPowerShell\v1.0\powershell.exe'),
          '-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "' + Script + '"',
          '', SW_HIDE, ewWaitUntilTerminated, ResultCode) and (ResultCode >= 10) and (ResultCode <= 12) then
    Result := ResultCode - 10
  else
    Result := 2;
  Log(Format('Windows App Runtime {#RuntimeMajorMinor} >= {#RuntimeMinVersion} ({#RuntimeArchitecture}) check, DDLM needed: %s: %d (0 installed, 1 missing, 2 unknown)', [NeedDdlm, Result]));
end;

// Whether the runtime needs installing: the Check for the "runtime" task. Checked once; when it can't be told,
// it's assumed to be there.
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

// When Install is clicked with the "runtime" task ticked: downloads the runtime installer and runs it, for the
// current user, or for everyone when installing for all users. Silent installs come here too, and their
// questions take the default answer: install RadPad anyway.
function NextButtonClick(CurPageID: Integer): Boolean;
var
  ResultCode: Integer;
begin
  Result := True;
  if (CurPageID <> wpReady) or not WizardIsTaskSelected('runtime') or not RuntimeMissing() then
    exit;
  DownloadPage.Clear;
  DownloadPage.Add('{#RuntimeInstallerUrl}', 'WindowsAppRuntimeInstall.exe', '');
  DownloadPage.Show;
  try
    if not RuntimeDownloaded then
    begin
      try
        DownloadPage.Download;
        RuntimeDownloaded := True;
      except
        // Cancelled: stay on the Ready page, from where Back leads to the task, to untick it.
        if DownloadPage.AbortedByUser then
          Result := False
        else
        begin
          Log('Downloading the Windows App Runtime failed: ' + GetExceptionMessage);
          Result := SuppressibleMsgBox('The Windows App Runtime {#RuntimeMajorMinor}, which RadPad needs, couldn''t be downloaded:' + #13#10 +
                                       AddPeriod(GetExceptionMessage) + #13#10#13#10 +
                                       'Install RadPad anyway? It will offer to download the runtime when it starts.',
                                       mbError, MB_YESNO, IDYES) = IDYES;
        end;
        exit;
      end;
    end;

    DownloadPage.SetText('Installing the Windows App Runtime {#RuntimeMajorMinor}...', '');
    DownloadPage.SetProgress(0, 0);
    if Exec(ExpandConstant('{tmp}\WindowsAppRuntimeInstall.exe'), '--quiet', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
      Log(Format('Windows App Runtime installer exit code: 0x%.8x', [ResultCode]))
    else
      Log('Windows App Runtime installer couldn''t be started: ' + SysErrorMessage(ResultCode));
    // Judged by whether it's installed now, rather than the exit code: installing for everyone can fail and fall
    // back to the current user, which is enough.
    if CheckRuntime() = 1 then
      Result := SuppressibleMsgBox('The Windows App Runtime {#RuntimeMajorMinor}, which RadPad needs, couldn''t be installed.' + #13#10#13#10 +
                                   'Install RadPad anyway? It will offer to download the runtime when it starts.',
                                   mbError, MB_YESNO, IDYES) = IDYES
    else
      RuntimeState := 1;
  finally
    DownloadPage.Hide;
  end;
end;
#endif

// Installing an older version over a newer one asks first: it's usually the wrong installer.

// Compares versions such as 1.2.0 and 1.2.0-beta: negative when A is older than B, 0 when the same, positive when
// newer. The numbers are compared first; with the same numbers, a version with a pre-release label is older than one
// without, and two labels are compared as text.
function CompareVersions(A, B: String): Integer;
var
  LabelA, LabelB, PartA, PartB: String;
  P: Integer;
begin
  P := Pos('-', A);
  if P > 0 then begin LabelA := Copy(A, P, MaxInt); A := Copy(A, 1, P - 1); end;
  P := Pos('-', B);
  if P > 0 then begin LabelB := Copy(B, P, MaxInt); B := Copy(B, 1, P - 1); end;
  Result := 0;
  while (Result = 0) and ((A <> '') or (B <> '')) do
  begin
    P := Pos('.', A);
    if P = 0 then P := Length(A) + 1;
    PartA := Copy(A, 1, P - 1);
    Delete(A, 1, P);
    P := Pos('.', B);
    if P = 0 then P := Length(B) + 1;
    PartB := Copy(B, 1, P - 1);
    Delete(B, 1, P);
    Result := StrToIntDef(PartA, 0) - StrToIntDef(PartB, 0);
  end;
  if Result = 0 then
  begin
    if (LabelA = '') and (LabelB <> '') then
      Result := 1
    else if (LabelA <> '') and (LabelB = '') then
      Result := -1
    else
      Result := CompareText(LabelA, LabelB);
  end;
end;

// Before the wizard is shown (after the install-for choice, so HKA names the right registry hive). A silent
// install goes ahead.
function InitializeSetup(): Boolean;
var
  Installed: String;
begin
  Result := True;
  if not RegQueryStringValue(HKA, 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E3F2B8A-9C41-4D7E-A5B2-3F8C1D0E7A64}_is1',
                             'DisplayVersion', Installed) then
    exit;
  if CompareVersions(Installed, '{#AppVersion}') > 0 then
  begin
    Log('RadPad ' + Installed + ' is installed, newer than {#AppVersion}');
    Result := SuppressibleMsgBox('RadPad ' + Installed + ' is installed, which is newer than the version this installs, {#AppVersion}.' + #13#10#13#10 +
                                 'Replace it with the older version?',
                                 mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDYES) = IDYES;
  end;
end;

// Installing over the other variant (full or shared) uninstalls that first, so none of its files are left
// behind, such as the full version's copy of the Windows App SDK runtime.

// The installed variant. Older installers recorded 'self-contained' or 'framework' instead, and the first ones
// didn't record it at all, but only the full version has the runtime's files.
function InstalledVariant(InstallLocation: String): String;
begin
  if not RegQueryStringValue(HKA, 'Software\RadPad', 'InstalledVariant', Result) then
  begin
    if FileExists(AddBackslash(InstallLocation) + 'Microsoft.UI.Xaml.dll') then
      Result := 'full'
    else
      Result := 'shared';
  end
  else if CompareText(Result, 'self-contained') = 0 then
    Result := 'full'
  else if CompareText(Result, 'framework') = 0 then
    Result := 'shared';
end;

procedure UninstallOtherVariant();
var
  UninstallKey, Uninstaller, InstallLocation, Variant: String;
  ResultCode, I: Integer;
begin
  UninstallKey := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E3F2B8A-9C41-4D7E-A5B2-3F8C1D0E7A64}_is1';
  if not RegQueryStringValue(HKA, UninstallKey, 'UninstallString', Uninstaller) or
     not RegQueryStringValue(HKA, UninstallKey, 'InstallLocation', InstallLocation) then
    exit;
  Variant := InstalledVariant(InstallLocation);
  if CompareText(Variant, '{#Variant}') = 0 then
    exit;
  Log('Uninstalling the ' + Variant + ' version first');
  Uninstaller := RemoveQuotes(Uninstaller);
  if not Exec(Uninstaller, '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    Log('The uninstaller couldn''t be started: ' + SysErrorMessage(ResultCode));
    exit;
  end;
  // The uninstaller runs a copy of itself and returns at once; that copy deletes unins*.exe last. Wait for it
  // (up to 30 seconds), so it can't remove files this installs.
  for I := 1 to 60 do
  begin
    if not FileExists(Uninstaller) then
      break;
    Sleep(500);
  end;
end;

// Just before files are installed: by then Setup has closed a running RadPad (CloseApplications), so the
// uninstaller isn't left with files in use, which it would otherwise delete at the next restart.
// Earlier versions installed the date and time pickers' translations, one in each language folder
// ({app}\en-us\Microsoft.UI.Xaml.Phone.dll.mui and so on): [InstallDelete] can't name files in every folder.
procedure DeleteUnusedTranslations();
var
  Folder: TFindRec;
  Mui: String;
begin
  if FindFirst(ExpandConstant('{app}\*'), Folder) then
  try
    repeat
      if (Folder.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0) and (Folder.Name <> '.') and (Folder.Name <> '..') then
      begin
        Mui := ExpandConstant('{app}\') + Folder.Name + '\Microsoft.UI.Xaml.Phone.dll.mui';
        if FileExists(Mui) then
          DeleteFile(Mui);
      end;
    until not FindNext(Folder);
  finally
    FindClose(Folder);
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    UninstallOtherVariant();
    DeleteUnusedTranslations();
  end;
end;
