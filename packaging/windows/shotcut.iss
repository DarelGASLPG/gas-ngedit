; -- shotcut.iss --
; Copyright (c) 2024-2026 Meltytech, LLC

; This program is free software: you can redistribute it and/or modify
; it under the terms of the GNU General Public License as published by
; the Free Software Foundation, either version 3 of the License, or
; (at your option) any later version.
;
; This program is distributed in the hope that it will be useful,
; but WITHOUT ANY WARRANTY; without even the implied warranty of
; MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
; GNU General Public License for more details.
;
; You should have received a copy of the GNU General Public License
; along with this program.  If not, see <http://www.gnu.org/licenses/>.

[Setup]
AppVersion=YY.MM.DD
AppPublisher=GAS NGEDIT
AppName=GAS NGEDIT
WizardStyle=modern dynamic
DefaultDirName={autopf}\GAS NGEDIT
; Handled in NextButtonClick(wpSelectDir) after ensuring a \GAS NGEDIT subdirectory.
DirExistsWarning=no
; Since no icons will be created in "{group}", we don't need the wizard
; to ask for a Start Menu folder name:
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\gasngedit.exe
LicenseFile=Shotcut\COPYING.txt
Compression=lzma2
SolidCompression=no
OutputDir=userdocs:Inno Setup Examples Output
ChangesAssociations=yes
PrivilegesRequiredOverridesAllowed=commandline dialog
; "ArchitecturesAllowed=x64" specifies that Setup cannot run on
; anything but x64.
ArchitecturesAllowed=x64compatible
; "ArchitecturesInstallIn64BitMode=x64" requests that the install be
; done in "64-bit mode" on x64, meaning it should use the native
; 64-bit Program Files directory and the 64-bit view of the registry.
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex="GAS NGEDIT Running Mutex"
OutputBaseFilename=gasngedit-setup
UninstallDisplayName=GAS NGEDIT
VersionInfoCopyright="Copyright (c) 2012-2026 Meltytech, LLC"
WizardSmallImageFile="shotcut-logo-64.png"
WizardSmallImageFileDynamicDark="shotcut-logo-64.png"
WizardImageStretch=yes
ShowLanguageDialog=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
en.StartMenu=Create Start Menu Shortcut
en.AssociateMltXml=Associate *.mlt files with GAS NGEDIT
en.DesktopIcon=Create Desktop Shortcut (Icon)
en.ClearGasNgeditSettings=Remove GAS NGEDIT Settings From Registry
en.RemoveOldProgramFiles=Remove Old Program Files
en.InstallingGasNgedit=Installing GAS NGEDIT...
en.StartGasNgedit=Start GAS NGEDIT

[Tasks]
Name: startMenu; Description: "{cm:StartMenu}"
Name: associateExtension; Description: "{cm:AssociateMltXml}"; Check: IsAdminInstallMode
Name: desktopIcon; Description: "{cm:DesktopIcon}"; Flags: unchecked
Name: removeOldProgramFiles; Description: "{cm:RemoveOldProgramFiles}"; Check: CanRemoveOldProgramFiles
Name: removeSettings; Description: "{cm:ClearGasNgeditSettings}"; Flags: unchecked

; Only when upgrading an existing GAS NGEDIT installation in a "GAS NGEDIT"
; directory, including files left by an installer this uninstaller no
; longer tracks. Remove that directory before the new tree is copied.
[InstallDelete]
Type: filesandordirs; Name: "{app}"; Tasks: removeOldProgramFiles; Check: CanRemoveOldProgramFiles

[Files]
Source: "Shotcut\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs uninsremovereadonly

[Icons]
Name: "{autoprograms}\GAS NGEDIT"; Filename: "{app}\gasngedit.exe"; Tasks: startMenu
Name: "{autodesktop}\GAS NGEDIT"; Filename: "{app}\gasngedit.exe"; Tasks: desktopIcon

[Registry]
; Associate .mlt files (requires ChangesAssociations=yes)
Root: HKCR; Subkey: ".mlt"; ValueType: string; ValueName: ""; ValueData: "GasNgedit.mlt"; Flags: uninsdeletekey; Check: IsAdminInstallMode; Tasks: associateExtension
Root: HKCR; Subkey: "GasNgedit.mlt"; ValueType: string; ValueName: ""; ValueData: ""; Flags: uninsdeletekey; Check: IsAdminInstallMode; Tasks: associateExtension
Root: HKCR; Subkey: "GasNgedit.mlt\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\gasngedit.exe"" ""%1"""; Check: IsAdminInstallMode; Tasks: associateExtension
Root: HKCU; Subkey: "Software\GASNGEDIT\GasNgedit"; Tasks: removeSettings; AfterInstall: RemoveGasNgeditSettings()

[Run]
Filename: "{app}\gasngedit.exe"; Description: "{cm:StartGasNgedit}"; Flags: postinstall nowait skipifsilent

[Code]
var
  DownloadPage: TDownloadWizardPage;

procedure RemoveGasNgeditSettings();
begin
  RegDeleteKeyIncludingSubkeys(HKEY_CURRENT_USER, 'Software\GASNGEDIT\GasNgedit');
end;

function IsGasNgeditInstallDir(const Dir: String): Boolean;
begin
  Result := FileExists(AddBackslash(Dir) + 'shotcut.exe');
end;

function HasGasNgeditDirName(const Dir: String): Boolean;
begin
  Result := CompareText(ExtractFileName(RemoveBackslashUnlessRoot(Dir)), 'GAS NGEDIT') = 0;
end;

function IsSameDir(const Dir, ConstantName: String): Boolean;
begin
  Result :=
    CompareText(
      RemoveBackslashUnlessRoot(Dir),
      RemoveBackslashUnlessRoot(ExpandConstant(ConstantName))) = 0;
end;

function CanRemoveOldProgramFiles(): Boolean;
var
  Dir: String;
begin
  Result := False;
  Dir := RemoveBackslashUnlessRoot(ExpandConstant('{app}'));
  if not IsGasNgeditInstallDir(Dir) then
    Exit;
  { Require an existing GAS NGEDIT installation inside a "GAS NGEDIT" directory,
    and refuse redirected user folders even if named "GAS NGEDIT". }
  Result :=
    HasGasNgeditDirName(Dir) and
    (not IsSameDir(Dir, '{userdocs}')) and
    (not IsSameDir(Dir, '{commondocs}')) and
    (not IsSameDir(Dir, '{userdesktop}')) and
    (not IsSameDir(Dir, '{commondesktop}'));
  if not Result then
    Log('Not removing "' + Dir + '" because it is not a GAS NGEDIT application directory');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Dir: String;
begin
  Result := True;
  if CurPageID = wpSelectDir then
  begin
    Dir := RemoveBackslashUnlessRoot(WizardDirValue);
    if (not IsGasNgeditInstallDir(Dir)) and (not HasGasNgeditDirName(Dir)) then
    begin
      Dir := AddBackslash(Dir) + 'GAS NGEDIT';
      WizardForm.DirEdit.Text := Dir;
    end;
    if DirExists(Dir) and (not IsGasNgeditInstallDir(Dir)) then
    begin
      Result :=
        SuppressibleMsgBox(
          FmtMessage(SetupMessage(msgDirExists), [Dir]),
          mbConfirmation,
          MB_YESNO,
          IDYES) = IDYES;
    end;
  end;
end;

procedure InitializeWizard();
var
  CustomStatusLabel: TNewStaticText;
begin
  // Hide radio buttons on License page and pre-select "accept" to enable "next" button
  WizardForm.LicenseAcceptedRadio.Checked := True;
  WizardForm.LicenseAcceptedRadio.Visible := False;
  WizardForm.LicenseNotAcceptedRadio.Visible := False;
  WizardForm.LicenseLabel1.Visible := False;
  WizardForm.LicenseMemo.Top := WizardForm.LicenseLabel1.Top;
  WizardForm.LicenseMemo.Height :=
    WizardForm.LicenseNotAcceptedRadio.Top +
    WizardForm.LicenseNotAcceptedRadio.Height -
    WizardForm.LicenseMemo.Top - ScaleY(5);

  WizardForm.FilenameLabel.Visible := False;
  WizardForm.StatusLabel.Visible := False;

  WizardForm.ProgressGauge.Top := WizardForm.InstallingPage.Height - ScaleY(60);

  CustomStatusLabel := TNewStaticText.Create(WizardForm);
  CustomStatusLabel.Parent := WizardForm.InstallingPage;
  CustomStatusLabel.Caption := ExpandConstant('{cm:InstallingGasNgedit}');
  CustomStatusLabel.Font.Size := CustomStatusLabel.Font.Size + 4;
  CustomStatusLabel.Font.Style := [fsBold];
  CustomStatusLabel.AutoSize := True;
  CustomStatusLabel.Top :=
    WizardForm.ProgressGauge.Top - CustomStatusLabel.Height - ScaleY(8);
  CustomStatusLabel.Left :=
    WizardForm.ProgressGauge.Left +
    ((WizardForm.ProgressGauge.Width - CustomStatusLabel.Width) div 2);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = wpInstalling then
  begin;
    Log('Removing old installer registry keys');
    RegDeleteKeyIncludingSubkeys(HKEY_LOCAL_MACHINE, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\GAS NGEDIT');
    RegDeleteKeyIncludingSubkeys(HKEY_LOCAL_MACHINE, 'SOFTWARE\GAS NGEDIT');
  end;
end;
