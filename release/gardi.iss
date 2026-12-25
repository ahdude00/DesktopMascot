; Gardi kurulumu (Inno Setup 6). Yalnızca kuran kullanıcının klasörüne kurulur, yönetici izni istemez.
;   ISCC /DSurum=1.2.3 /DSurumSayi=1.2.3 /DKaynak=C:\...\Gardi /DCikti=C:\...\dist release\gardi.iss

[Setup]
AppId={{9E3B6B0E-6E0B-4B7C-9C53-6C1B7C1D7A25}
AppName=Gardi
AppVersion={#Surum}
AppVerName=Gardi {#Surum}
AppPublisher=ahdude00
AppPublisherURL=https://github.com/ahdude00/DesktopMascot
VersionInfoVersion={#SurumSayi}
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\Gardi
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
SetupIconFile=..\src\app\gardi.ico
UninstallDisplayIcon={app}\Gardi.exe
OutputDir={#Cikti}
OutputBaseFilename=Gardi-{#Surum}-kurulum
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
; Çalışan Gardi'yi aşağıdaki kod kapatır
CloseApplications=no

[Languages]
Name: "tr"; MessagesFile: "compiler:Languages\Turkish.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
tr.Baslangic=Windows açılınca Gardi de başlasın
en.Baslangic=Start Gardi with Windows
tr.Masaustu=Masaüstüne kısayol koy
en.Masaustu=Create a desktop shortcut

[Tasks]
Name: "baslangic"; Description: "{cm:Baslangic}"; Flags: unchecked
Name: "masaustu"; Description: "{cm:Masaustu}"; Flags: unchecked

[Files]
Source: "{#Kaynak}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\Gardi"; Filename: "{app}\Gardi.exe"
Name: "{userdesktop}\Gardi"; Filename: "{app}\Gardi.exe"; Tasks: masaustu

[Registry]
; Gardi'nin menüsündeki "Windows ile başlat" da aynı değeri kullanır
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "Gardi"; ValueData: """{app}\Gardi.exe"""; Tasks: baslangic
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "Gardi"; Flags: dontcreatekey uninsdeletevalue

[Run]
Filename: "{app}\Gardi.exe"; Description: "{cm:LaunchProgram,Gardi}"; Flags: nowait postinstall skipifsilent

[Code]
// Açık Gardi dosyalarını kilitler: güncellemeden ve kaldırmadan önce kapatılır
procedure GardiyiKapat;
var
  Sonuc: Integer;
begin
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/im Gardi.exe /f', '', SW_HIDE, ewWaitUntilTerminated, Sonuc);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  GardiyiKapat;
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Sonuc: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    GardiyiKapat;
    // Claude Code artık olmayan bir programı çağırmasın: yalnızca bu kopyanın satırları silinir
    Exec(ExpandConstant('{app}\Gardi.exe'), '--claude-disconnect', '', SW_HIDE, ewWaitUntilTerminated, Sonuc);
  end;
end;
