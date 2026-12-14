[Code]
var
  Mode: TInputOptionWizardPage;

function WithWindows: Boolean;
begin
  Result := Mode.SelectedValueIndex = 1;
end;

function CableInstalled: Boolean;
begin
  Result := RegKeyExists(HKLM64, 'SYSTEM\CurrentControlSet\Services\VBAudioVACMME');
end;

procedure CreateModePage;
begin
  Mode := CreateInputOptionPage(wpSelectDir, 'Where do you want to use your Scarlett?',
    'Both options include the x64 ASIO driver and settings panel.',
    'DAW only leaves Windows playback with your usual speakers.' + #13#10#13#10 +
    'DAW and Windows uses the standard VB-CABLE from VB-Audio. Setup reuses an existing cable or opens the included VB-Audio installer. Choose Install Driver there.' + #13#10#13#10 +
    'This assigns CABLE Input to BS Scarlett, disables CABLE In 16ch and adds a BS Early Start task for audio at sign-in. Choose DAW only if you need the cable elsewhere.',
    True, False);
  Mode.Add('DAW only');
  Mode.Add('DAW and Windows (includes VB-CABLE)');
  Mode.SelectedValueIndex := 0;
  if RegValueExists(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run',
                    'BS Scarlett 2i2 Windows Audio') then
    Mode.SelectedValueIndex := 1;
  if CompareText(ExpandConstant('{param:BSMODE|}'), 'windows') = 0 then
    Mode.SelectedValueIndex := 1;
end;

function UpdateReadyMemo(Space, NewLine, UserInfo, DirInfo, TypeInfo, Components, GroupInfo, Tasks: String): String;
begin
  Result := DirInfo + NewLine + NewLine + 'BS Scarlett 2i2 by Breathing Statue' + NewLine;
  if WithWindows then begin
    Result := Result + Space + 'DAW and Windows' + NewLine;
    if CableInstalled then
      Result := Result + Space + 'Reuse the existing VB-CABLE installation.'
    else
      Result := Result + Space + 'Install the included standard VB-CABLE package.';
    Result := Result + NewLine + Space + 'Use stereo playback and disable CABLE In 16ch.';
    Result := Result + NewLine + Space + 'Schedule BS Early Start for audio at sign-in.';
  end else
    Result := Result + Space + 'DAW only. Remove any previous BS Windows helper.';
  Result := Result + NewLine + NewLine + 'Restart Windows before using the driver.';
end;

function UnpackCable(const Folder: String): String;
var
  Code: Integer;
  Archive: String;
begin
  Result := '';
  Archive := ExpandConstant('{tmp}\VBCABLE_Driver_Pack46.zip');
  if not FileExists(Archive) then ExtractTemporaryFile('VBCABLE_Driver_Pack46.zip');
  if CompareText(GetSHA256OfFile(Archive), 'BC44E8974191A5A2427D6C979E2DAB08DBB09925F3F435DFA2F0BA3E45B6EB90') <> 0 then begin
    Result := 'The VB-CABLE package failed verification. Download a fresh installer.';
    Exit;
  end;
  if not ForceDirectories(Folder) or
     not Exec(ExpandConstant('{sys}\tar.exe'), '-xf "' + Archive + '"', Folder, SW_HIDE, ewWaitUntilTerminated, Code)
     or (Code <> 0) then begin
    Result := 'Unable to unpack VB-CABLE. You can install it separately or choose DAW only.';
    Exit;
  end;
  if CompareText(GetSHA256OfFile(Folder + '\VBCABLE_Setup_x64.exe'),
      '734C35DFA6D98F48782A451633CEB471166EC70D60482FD89A1123D0EE3C4F41') <> 0 then
    Result := 'The VB-CABLE installer failed verification.';
end;

