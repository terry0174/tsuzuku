; The Windows installer of Tsuzuku (docs/milestones/M20-packaging-release.md),
; for Inno Setup 7. scripts/package-windows.ps1 compiles it from the packaged
; folder:
;   ISCC /DVersion=<version> /DSourceDir=<package\Tsuzuku> /DOutputDir=<package>
;
; Installed for the current user (no administrator) or, chosen at the start,
; for all users. Windows 10 and 11 let no program make itself the default one
; for a type: the types ticked register Tsuzuku as a program that opens them
; ("Open with", Default apps), and the user chooses. The extensions follow
; ImageExtensions() and ArchiveExtensions() (src/vfs/VfsNode.cpp);
; tests/resources/test_WindowsInstaller.cpp checks that they agree.

#ifndef Version
  #error Version is not defined: ISCC /DVersion=...
#endif
#ifndef SourceDir
  #error SourceDir is not defined: ISCC /DSourceDir=...
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
; Never change: Windows tells installations of Tsuzuku apart by it.
AppId={{4DADED65-4485-493E-9816-64A43240ED41}
AppName=Tsuzuku
AppVersion={#Version}
AppVerName=Tsuzuku {#Version}
AppPublisher=terry0174
AppPublisherURL=https://github.com/terry0174/tsuzuku
AppSupportURL=https://github.com/terry0174/tsuzuku/issues
AppUpdatesURL=https://github.com/terry0174/tsuzuku/releases
AppCopyright=Copyright (C) 2026 terry0174
VersionInfoVersion={#Version}
DefaultDirName={autopf}\Tsuzuku
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Qt 6 needs Windows 10 1809.
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=Tsuzuku-{#Version}-windows-x64-setup
SetupIconFile=tsuzuku.ico
UninstallDisplayIcon={app}\tsuzuku.exe
UninstallDisplayName=Tsuzuku
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
ChangesAssociations=yes
; Tsuzuku running while it is updated: closed first (the Restart Manager).
; While it is removed, the uninstaller asks that it be closed
; (InitializeUninstall() below): CloseApplications applies to installing
; only.
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesetraditional"; MessagesFile: "compiler:Languages\ChineseTraditional.isl"
Name: "chinesesimplified"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"

[CustomMessages]
english.AppDescription=A viewer for manga and pictures, in folders and archives
chinesetraditional.AppDescription=看漫畫與圖片的程式，資料夾與壓縮檔都可以
chinesesimplified.AppDescription=看漫画和图片的程序，文件夹和压缩包都可以
english.AssociationsGroup=Open these with Tsuzuku:
chinesetraditional.AssociationsGroup=以 Tsuzuku 開啟：
chinesesimplified.AssociationsGroup=用 Tsuzuku 打开：
english.AssociateImages=Pictures (JPEG, PNG, GIF, WebP, AVIF, JPEG XL, TIFF, BMP)
chinesetraditional.AssociateImages=圖片（JPEG、PNG、GIF、WebP、AVIF、JPEG XL、TIFF、BMP）
chinesesimplified.AssociateImages=图片（JPEG、PNG、GIF、WebP、AVIF、JPEG XL、TIFF、BMP）
english.AssociateComics=Comic archives (.cbz, .cbr, .cb7, .cbt)
chinesetraditional.AssociateComics=漫畫的壓縮檔（.cbz、.cbr、.cb7、.cbt）
chinesesimplified.AssociateComics=漫画压缩包（.cbz、.cbr、.cb7、.cbt）
english.AssociateArchives=Other archives (.zip, .rar, .7z, .tar)
chinesetraditional.AssociateArchives=其他壓縮檔（.zip、.rar、.7z、.tar）
chinesesimplified.AssociateArchives=其他压缩包（.zip、.rar、.7z、.tar）
english.FolderMenu=Open with Tsuzuku in the context menu of folders
chinesetraditional.FolderMenu=資料夾的右鍵選單加上「以 Tsuzuku 開啟」
chinesesimplified.FolderMenu=在文件夹的右键菜单中加入“用 Tsuzuku 打开”
english.OpenWithTsuzuku=Open with Tsuzuku
chinesetraditional.OpenWithTsuzuku=以 Tsuzuku 開啟
chinesesimplified.OpenWithTsuzuku=用 Tsuzuku 打开
english.ImageType=Picture
chinesetraditional.ImageType=圖片
chinesesimplified.ImageType=图片
english.ComicType=Comic archive
chinesetraditional.ComicType=漫畫的壓縮檔
chinesesimplified.ComicType=漫画压缩包
english.ArchiveType=Archive
chinesetraditional.ArchiveType=壓縮檔
chinesesimplified.ArchiveType=压缩包
english.CloseFirst=Tsuzuku is running. Close it, then click Retry to remove it.
chinesetraditional.CloseFirst=Tsuzuku 正在執行。請先關閉它，再按「重試」移除。
chinesesimplified.CloseFirst=Tsuzuku 正在运行。请先关闭它，再点击“重试”移除。

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "folders"; Description: "{cm:FolderMenu}"
Name: "images"; Description: "{cm:AssociateImages}"; GroupDescription: "{cm:AssociationsGroup}"
Name: "comics"; Description: "{cm:AssociateComics}"; GroupDescription: "{cm:AssociationsGroup}"
Name: "archives"; Description: "{cm:AssociateArchives}"; GroupDescription: "{cm:AssociationsGroup}"; Flags: unchecked

; Before an upgrade, Qt's plugin folders go whole: Qt loads every plugin it
; finds in them, also one an earlier version installed that this one does
; not bring (the image formats left out since M31, cmake/Install.cmake) or
; that Qt or vcpkg renamed (M31.5). scripts/package-windows.ps1 checks that
; each folder of the package but translations is here. Only when a Tsuzuku
; is in the folder already (an upgrade): a first install into a folder of
; other programs takes nothing of theirs (M31.5's code review). A DLL in the
; program's own folder that a version no longer brings would be listed by
; its name (none yet): the folder may be shared with other programs.
[InstallDelete]
Type: filesandordirs; Name: "{app}\iconengines"; Check: TsuzukuInstalledHere
Type: filesandordirs; Name: "{app}\imageformats"; Check: TsuzukuInstalledHere
Type: filesandordirs; Name: "{app}\platforms"; Check: TsuzukuInstalledHere
Type: filesandordirs; Name: "{app}\styles"; Check: TsuzukuInstalledHere

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\Tsuzuku"; Filename: "{app}\tsuzuku.exe"
Name: "{autodesktop}\Tsuzuku"; Filename: "{app}\tsuzuku.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\tsuzuku.exe"; Description: "{cm:LaunchProgram,Tsuzuku}"; Flags: nowait postinstall skipifsilent

[Registry]
; HKA: the machine's classes when installed for all users, the user's
; otherwise. Removed with the program.
; The program, for "Open with" (every type it reads, ticked or not).
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "Tsuzuku"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\DefaultIcon"; ValueType: string; ValueData: "{app}\tsuzuku.exe,0"
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\shell\open\command"; ValueType: string; ValueData: """{app}\tsuzuku.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".jpg"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".jpeg"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".jpe"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".jfif"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".png"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".gif"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".webp"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".avif"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".jxl"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".tif"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".tiff"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".bmp"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".cbz"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".cbr"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".cb7"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".cbt"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".zip"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".rar"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".7z"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\tsuzuku.exe\SupportedTypes"; ValueType: string; ValueName: ".tar"; ValueData: ""

; The kinds of files, as the types ticked are opened.
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Image"; ValueType: string; ValueData: "{cm:ImageType}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Image\DefaultIcon"; ValueType: string; ValueData: "{app}\tsuzuku.exe,0"
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Image\shell\open\command"; ValueType: string; ValueData: """{app}\tsuzuku.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Comic"; ValueType: string; ValueData: "{cm:ComicType}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Comic\DefaultIcon"; ValueType: string; ValueData: "{app}\tsuzuku.exe,0"
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Comic\shell\open\command"; ValueType: string; ValueData: """{app}\tsuzuku.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Archive"; ValueType: string; ValueData: "{cm:ArchiveType}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Archive\DefaultIcon"; ValueType: string; ValueData: "{app}\tsuzuku.exe,0"
Root: HKA; Subkey: "Software\Classes\Tsuzuku.Archive\shell\open\command"; ValueType: string; ValueData: """{app}\tsuzuku.exe"" ""%1"""

; Default apps: the program and the types ticked.
Root: HKA; Subkey: "Software\Tsuzuku"; Flags: uninsdeletekeyifempty
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities"; ValueType: string; ValueName: "ApplicationName"; ValueData: "Tsuzuku"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "{cm:AppDescription}"
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: "{app}\tsuzuku.exe,0"
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "Tsuzuku"; ValueData: "Software\Tsuzuku\Capabilities"; Flags: uninsdeletevalue

Root: HKA; Subkey: "Software\Classes\.jpg\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jpg"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.jpeg\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jpeg"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.jpe\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jpe"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.jfif\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jfif"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.png\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".png"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.gif\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".gif"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.webp\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".webp"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.avif\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".avif"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.jxl\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".jxl"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.tif\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tif"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.tiff\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tiff"; ValueData: "Tsuzuku.Image"; Tasks: images
Root: HKA; Subkey: "Software\Classes\.bmp\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Image"; ValueData: ""; Flags: uninsdeletevalue; Tasks: images
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".bmp"; ValueData: "Tsuzuku.Image"; Tasks: images

Root: HKA; Subkey: "Software\Classes\.cbz\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Comic"; ValueData: ""; Flags: uninsdeletevalue; Tasks: comics
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".cbz"; ValueData: "Tsuzuku.Comic"; Tasks: comics
Root: HKA; Subkey: "Software\Classes\.cbr\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Comic"; ValueData: ""; Flags: uninsdeletevalue; Tasks: comics
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".cbr"; ValueData: "Tsuzuku.Comic"; Tasks: comics
Root: HKA; Subkey: "Software\Classes\.cb7\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Comic"; ValueData: ""; Flags: uninsdeletevalue; Tasks: comics
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".cb7"; ValueData: "Tsuzuku.Comic"; Tasks: comics
Root: HKA; Subkey: "Software\Classes\.cbt\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Comic"; ValueData: ""; Flags: uninsdeletevalue; Tasks: comics
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".cbt"; ValueData: "Tsuzuku.Comic"; Tasks: comics

Root: HKA; Subkey: "Software\Classes\.zip\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Archive"; ValueData: ""; Flags: uninsdeletevalue; Tasks: archives
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".zip"; ValueData: "Tsuzuku.Archive"; Tasks: archives
Root: HKA; Subkey: "Software\Classes\.rar\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Archive"; ValueData: ""; Flags: uninsdeletevalue; Tasks: archives
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".rar"; ValueData: "Tsuzuku.Archive"; Tasks: archives
Root: HKA; Subkey: "Software\Classes\.7z\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Archive"; ValueData: ""; Flags: uninsdeletevalue; Tasks: archives
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".7z"; ValueData: "Tsuzuku.Archive"; Tasks: archives
Root: HKA; Subkey: "Software\Classes\.tar\OpenWithProgids"; ValueType: string; ValueName: "Tsuzuku.Archive"; ValueData: ""; Flags: uninsdeletevalue; Tasks: archives
Root: HKA; Subkey: "Software\Tsuzuku\Capabilities\FileAssociations"; ValueType: string; ValueName: ".tar"; ValueData: "Tsuzuku.Archive"; Tasks: archives

; The context menu of folders.
Root: HKA; Subkey: "Software\Classes\Directory\shell\Tsuzuku"; ValueType: string; ValueData: "{cm:OpenWithTsuzuku}"; Flags: uninsdeletekey; Tasks: folders
Root: HKA; Subkey: "Software\Classes\Directory\shell\Tsuzuku"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\tsuzuku.exe"",0"; Tasks: folders
Root: HKA; Subkey: "Software\Classes\Directory\shell\Tsuzuku\command"; ValueType: string; ValueData: """{app}\tsuzuku.exe"" ""%1"""; Tasks: folders

[Code]
// [Registry] writes only the ticked tasks' entries: installing again or
// upgrading with a task not ticked any more, what an earlier install
// registered for it would stay (M20-R2, docs/milestones/M21-post-1.0-fixes.md).
// Once installed, it is removed: every type registered is a value of
// Capabilities\FileAssociations (the extension, its class as data), so those
// of the classes whose task is not ticked go, and the folders' menu when its
// task is not ticked. tests/resources/test_WindowsInstaller.cpp checks that
// every task of [Registry] is handled here.

const
  AssociationsKey = 'Software\Tsuzuku\Capabilities\FileAssociations';
  FolderMenuKey = 'Software\Classes\Directory\shell\Tsuzuku';

// The task that registers the types of a class; empty for another class.
function TaskOfClass(const ProgId: String): String;
begin
  Result := '';
  if ProgId = 'Tsuzuku.Image' then Result := 'images';
  if ProgId = 'Tsuzuku.Comic' then Result := 'comics';
  if ProgId = 'Tsuzuku.Archive' then Result := 'archives';
end;

procedure RemoveUntickedRegistrations();
var
  Extensions: TArrayOfString;
  ProgId, Task: String;
  I: Integer;
begin
  if RegGetValueNames(HKA, AssociationsKey, Extensions) then
    for I := 0 to GetArrayLength(Extensions) - 1 do
      if RegQueryStringValue(HKA, AssociationsKey, Extensions[I], ProgId) then
      begin
        Task := TaskOfClass(ProgId);
        if (Task <> '') and not WizardIsTaskSelected(Task) then
        begin
          RegDeleteValue(HKA, 'Software\Classes\' + Extensions[I] + '\OpenWithProgids', ProgId);
          RegDeleteValue(HKA, AssociationsKey, Extensions[I]);
        end;
      end;
  if not WizardIsTaskSelected('folders') then
    RegDeleteKeyIncludingSubkeys(HKA, FolderMenuKey);
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
    RemoveUntickedRegistrations();
end;

// A Tsuzuku in the folder being installed into: an upgrade, which clears
// Qt's plugin folders first ([InstallDelete]).
function TsuzukuInstalledHere(): Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\tsuzuku.exe'));
end;

// Tsuzuku running while it is removed: its files in use could not be
// deleted, and they stayed without an uninstaller (M31.5,
// docs/milestones/M31.5-ui-platform-fixes.md). The installed program holds
// mutexes of these names while it runs, in its session and in every
// session (src/core/RunningMark.h): asked to close it first. With the
// message boxes suppressed (silent), the removal ends there.
const
  RunningMutexes = 'TsuzukuRunning,Global\TsuzukuRunning';

function InitializeUninstall(): Boolean;
begin
  Result := True;
  while CheckForMutexes(RunningMutexes) do
    if SuppressibleMsgBox(CustomMessage('CloseFirst'), mbError, MB_RETRYCANCEL, IDCANCEL) = IDCANCEL then
    begin
      Result := False;
      Exit;
    end;
end;
