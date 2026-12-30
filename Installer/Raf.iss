; Raf installer. Needs Inno Setup 6.3 or newer.
;
;   iscc Installer\Raf.iss
;   iscc /DBundle="C:\path\to\Raf.vst3" /O"C:\output" Installer\Raf.iss
;
; package.ps1 calls it with the freshly built plugin.

#define AppName "Raf"
#define AppVersion "2.5.0"
#ifndef Bundle
  #define Bundle "..\Raf.vst3"
#endif

[Setup]
AppId={{6E0D7C52-3B8F-4E0B-9C1A-5A7F2D94B316}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Raf Audio
AppPublisherURL=https://pegahertz.github.io/raf/
VersionInfoVersion={#AppVersion}
VersionInfoDescription=Modular FX Rack for FL Studio
LicenseFile=..\LICENSE
OutputDir=..\dist
OutputBaseFilename=Raf-{#AppVersion}-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

; 64-bit Windows 10 or later. The plugin always goes to the shared VST3 folder.
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
DefaultDirName={commoncf64}\VST3\Raf.vst3
UsePreviousAppDir=no
DirExistsWarning=no
DisableDirPage=yes
DisableProgramGroupPage=yes

; The uninstaller lives outside the plugin bundle
UninstallFilesDir={commonpf64}\Raf
UninstallDisplayName={#AppName} {#AppVersion} (VST3)

; Never close the user's DAW: the script below asks instead
CloseApplications=no
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "turkish"; MessagesFile: "compiler:Languages\Turkish.isl"

[Files]
Source: "{#Bundle}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\LICENSE"; DestDir: "{commonpf64}\Raf"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\THIRD_PARTY_LICENSES.md"; DestDir: "{commonpf64}\Raf"; Flags: ignoreversion

[UninstallDelete]
Type: dirifempty; Name: "{app}"
Type: dirifempty; Name: "{commonpf64}\Raf"

[Messages]
english.FinishedLabelNoIcons=Raf is installed. In FL Studio open Options > Manage plugins and click Find installed plugins. Raf then appears among the effects.
turkish.FinishedLabelNoIcons=Raf kuruldu. FL Studio'da Options > Manage plugins penceresini açıp Find installed plugins'e tıkla. Raf efektlerin arasında görünür.

[CustomMessages]
english.FlRunning=FL Studio is running.%n%nYou can continue, but if Raf is loaded in the open project its file is locked and cannot be replaced. It is safer to save your project and close FL Studio first.%n%nContinue?
turkish.FlRunning=FL Studio açık.%n%nDevam edebilirsin, ama açık projede Raf yüklüyse dosyası kilitlidir ve değiştirilemez. Önce projeni kaydedip FL Studio'yu kapatman daha güvenli.%n%nDevam edilsin mi?
english.FileLocked=Raf is in use by another program, most likely your DAW.%n%nSave your project, close the program and choose Retry.
turkish.FileLocked=Raf şu anda başka bir program tarafından kullanılıyor, büyük olasılıkla DAW'ın.%n%nProjeni kaydet, programı kapat ve Yeniden Dene'yi seç.
english.NotInstalled=Raf was not changed because its file is in use. Close your DAW and run the installer again.
turkish.NotInstalled=Raf'ın dosyası kullanımda olduğu için hiçbir şey değiştirilmedi. DAW'ını kapatıp kurulumu yeniden çalıştır.

[Code]
const
  FlMainWindow = 'TFruityLoopsMainForm';

function PluginFile: String;
begin
  Result := ExpandConstant('{commoncf64}\VST3\Raf.vst3\Contents\x86_64-win\Raf.vst3');
end;

{ A loaded plugin cannot be opened for writing }
function IsLocked(const FileName: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if not FileExists(FileName) then
    Exit;
  try
    Stream := TFileStream.Create(FileName, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := True;
  end;
end;

{ True once the file is free, False if the user gives up }
function WaitUntilFree: Boolean;
begin
  Result := True;
  while IsLocked(PluginFile) do
    if SuppressibleMsgBox(CustomMessage('FileLocked'), mbInformation, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
    begin
      Result := False;
      Exit;
    end;
end;

function InitializeSetup: Boolean;
begin
  Result := True;
  if FindWindowByClassName(FlMainWindow) <> 0 then
    Result := SuppressibleMsgBox(CustomMessage('FlRunning'), mbInformation, MB_YESNO, IDYES) = IDYES;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not WaitUntilFree then
    Result := CustomMessage('NotInstalled');
end;

function InitializeUninstall: Boolean;
begin
  Result := WaitUntilFree;
end;
