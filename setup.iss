[Setup]
AppId=Scarlett2i2Personal
AppName=BS Scarlett 2i2
AppVersion=0.5.2
AppPublisher=Breathing Statue
VersionInfoVersion=0.5.2.0
VersionInfoCompany=Breathing Statue
AppCopyright=Copyright (C) 2026 Breathing Statue
MinVersion=10.0.22000
WizardStyle=modern
DisableWelcomePage=no
AlwaysRestart=yes
InfoBeforeFile=INSTALL.txt
DefaultDirName={autopf}\BS Scarlett 2i2
DefaultGroupName=BS Scarlett 2i2
UsePreviousGroup=no
DisableProgramGroupPage=yes
; Leave the audio session and Windows services alone during upgrades.
PrivilegesRequired=admin
CloseApplications=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#BuildDir}
OutputBaseFilename=BS-Scarlett-2i2-0.5.2-Setup
SetupIconFile=wrench-windows.ico
UninstallDisplayIcon={app}\ScarlettSettings.exe

[Messages]
WizardInfoBefore=Driver information and credits
WelcomeLabel1=BS Scarlett 2i2%nby Breathing Statue
WelcomeLabel2=Use your Scarlett 2i2 (3rd Gen) with an x64 DAW on Windows 11. You can also add a separate stereo output for Windows apps.%n%nBS Scarlett detects the connected interface automatically. Close your DAW and save your work before continuing.%n%nRestart Windows before using this version.
FinishedRestartLabel=Restart Windows to finish installing BS Scarlett 2i2. The new driver needs a restart before use. If you chose Windows playback, sign in again and select BS Scarlett 2i2 in Sound settings.
YesRadio=&Restart now
NoRadio=Restart &later

[Files]
Source: "{#BuildDir}\Release\ScarlettWindows.exe"; DestName: "SetupControl.exe"; Flags: dontcopy
Source: "{#CableZip}"; Flags: dontcopy nocompression
Source: "{#BuildDir}\Release\ScarlettPersonal.dll"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "{#BuildDir}\Release\ScarlettSettings.exe"; DestDir: "{app}"; Flags: ignoreversion restartreplace
Source: "{#BuildDir}\Release\ScarlettWindows.exe"; DestDir: "{app}"; Flags: ignoreversion restartreplace; Check: WithWindows
Source: "LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "THIRD_PARTY.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "docs\*.md"; DestDir: "{app}\docs"; Flags: ignoreversion
Source: "{#AsioLicense}"; DestDir: "{app}"; DestName: "ASIO-SDK-LICENSE.txt"; Flags: ignoreversion

[Registry]
Root: HKLM64; Subkey: "SOFTWARE\ASIO\Scarlett 2i2 Personal"; ValueType: none; Flags: deletekey
Root: HKLM64; Subkey: "SOFTWARE\ASIO\BS Scarlett 2i2"; ValueType: string; ValueName: "CLSID"; ValueData: "{{106C2CFB-821B-4398-ABC0-3E8971ABCA61}"; Flags: uninsdeletekey
Root: HKLM64; Subkey: "SOFTWARE\ASIO\BS Scarlett 2i2"; ValueType: string; ValueName: "Description"; ValueData: "BS Scarlett 2i2"
Root: HKLM64; Subkey: "SOFTWARE\Classes\CLSID\{{106C2CFB-821B-4398-ABC0-3E8971ABCA61}"; ValueType: string; ValueData: "BS Scarlett 2i2"; Flags: uninsdeletekey
Root: HKLM64; Subkey: "SOFTWARE\Classes\CLSID\{{106C2CFB-821B-4398-ABC0-3E8971ABCA61}\InprocServer32"; ValueType: string; ValueData: "{app}\ScarlettPersonal.dll"
Root: HKLM64; Subkey: "SOFTWARE\Classes\CLSID\{{106C2CFB-821B-4398-ABC0-3E8971ABCA61}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Both"

[Icons]
Name: "{group}\BS Scarlett 2i2 Settings"; Filename: "{app}\ScarlettSettings.exe"; IconFilename: "{app}\ScarlettSettings.exe"; IconIndex: 0
Name: "{group}\BS Scarlett 2i2 Windows Output"; Filename: "{app}\ScarlettWindows.exe"; Check: WithWindows
Name: "{group}\Reconnect BS Scarlett"; Filename: "{app}\ScarlettWindows.exe"; Parameters: "--reconnect"; Check: WithWindows

[UninstallRun]
Filename: "{app}\ScarlettWindows.exe"; Parameters: "--uninstall"; Flags: runhidden waituntilterminated skipifdoesntexist; RunOnceId: "DisableWindowsOutput"

[InstallDelete]
Type: files; Name: "{group}\BS Scarlett 2i2 Windows Output.lnk"; Check: not WithWindows
Type: files; Name: "{group}\Reconnect BS Scarlett.lnk"; Check: not WithWindows
Type: files; Name: "{app}\ScarlettWindows.exe"; Check: not WithWindows
Type: files; Name: "{commonprograms}\Scarlett 2i2 Personal\Scarlett Personal Settings.lnk"
Type: dirifempty; Name: "{commonprograms}\Scarlett 2i2 Personal"

#include "wizard.iss"
var
  ControlExtracted: Boolean;

procedure InitializeWizard;
begin
  CreateModePage;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Code: Integer;
  Folder: String;
begin
  Result := '';
  if not ControlExtracted then begin
    ExtractTemporaryFile('SetupControl.exe');
    ControlExtracted := True;
  end;
  if WithWindows and not CableInstalled then begin
    Folder := ExpandConstant('{tmp}\VBCABLE');
    Result := UnpackCable(Folder);
    if Result <> '' then Exit;
    if not Exec(Folder + '\VBCABLE_Setup_x64.exe', '', Folder, SW_SHOWNORMAL, ewWaitUntilTerminated, Code)
       or not CableInstalled then begin
      Result := 'VB-CABLE installation was cancelled or failed. Retry or go back and choose DAW only.';
      Exit;
    end;
  end;
  if not WithWindows and FileExists(ExpandConstant('{app}\ScarlettWindows.exe')) then begin
    if not ExecAsOriginalUser(ExpandConstant('{tmp}\SetupControl.exe'), '--uninstall', '',
                              SW_HIDE, ewWaitUntilTerminated, Code) or (Code <> 0) then
      Result := 'Could not remove the previous Windows output. Disable it in BS Scarlett Windows Output and retry.';
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Code: Integer;
begin
  if CurStep <> ssPostInstall then Exit;
  if not Exec(ExpandConstant('{tmp}\SetupControl.exe'), '--mark-restart', '', SW_HIDE,
              ewWaitUntilTerminated, Code) or (Code <> 0) then
    RaiseException('Could not set the restart requirement. Restart Windows before use.');
  if WithWindows then begin
    if not ExecAsOriginalUser(ExpandConstant('{tmp}\SetupControl.exe'), '--stage-windows', '',
                              SW_HIDE, ewWaitUntilTerminated, Code) then
      Code := -1;
    Log(Format('BS Scarlett Windows startup registration result %d', [Code]));
    if Code = 50 then
      SuppressibleMsgBox('Windows could not register BS Early Start. Audio will use regular Windows startup at sign-in.',
                         mbInformation, MB_OK, IDOK)
    else if Code <> 0 then
      MsgBox('After restart, open BS Scarlett 2i2 Windows Output and choose Enable output to finish setup.',
             mbInformation, MB_OK);
  end;
end;
