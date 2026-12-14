; Non-elevated check for the shared wizard and payload. No system changes.
[Setup]
AppName=BS Scarlett package check
AppVersion=0.4.0
DefaultDirName={tmp}\PackageCheck
OutputDir={#BuildDir}
OutputBaseFilename=VerifyPackage
PrivilegesRequired=lowest
CreateAppDir=no
Uninstallable=no
CloseApplications=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Files]
Source: "{#BuildDir}\Release\ScarlettWindows.exe"; DestName: "SetupControl.exe"; Flags: dontcopy
Source: "{#CableZip}"; Flags: dontcopy nocompression

#include "wizard.iss"
procedure InitializeWizard;
var
  Folder, Error: String;
begin
  CreateModePage;
  Mode.SelectedValueIndex := 0;
  if WithWindows then RaiseException('DAW-only selection failed');
  Mode.SelectedValueIndex := 1;
  if not WithWindows then RaiseException('Windows selection failed');
  ExtractTemporaryFile('SetupControl.exe');
  if not FileExists(ExpandConstant('{tmp}\SetupControl.exe')) then RaiseException('Missing control');
  Folder := ExpandConstant('{tmp}\VBCABLE');
  Error := UnpackCable(Folder);
  if Error <> '' then RaiseException(Error);
  if not FileExists(Folder + '\vbaudio_cable64arm_win10.sys') then RaiseException('Missing ARM64 driver');
  if not FileExists(Folder + '\readme.txt') then RaiseException('Missing licence');
  Log('PASS: both mode selections, control program, VB-CABLE archive, vendor setup, ARM64 driver and licence');
end;
