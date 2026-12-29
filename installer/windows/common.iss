; What the Setup files of all plugins here have in common. Julienne.iss and Tahdistin.iss say which
; plugin it is, and are what ISCC builds. With WithApp there is also a program of its own, and the user ticks
; which of the two to install.

#ifndef AppVersion
  #error Give the version: /DAppVersion=0.1.0
#endif
#ifndef Files
  #error Give the folder with the built files: /DFiles=...
#endif
#ifndef OutputName
  #define OutputName PluginName + "-Windows-x64-Setup"
#endif

; The plugin goes into every FL Studio that is ticked, up to this many.
#define FlSlots 8

[Setup]
; Never change AppId: it is how a new version finds and replaces the old one.
AppId={#PluginId}
AppName={#PluginName}
AppVersion={#AppVersion}
AppVerName={#PluginName} {#AppVersion}
AppPublisher={#PluginName}
AppPublisherURL={#PluginPage}
AppSupportURL={#PluginPage}
AppUpdatesURL={#PluginPage}
VersionInfoVersion={#AppVersion}
VersionInfoProductName={#PluginName}
VersionInfoDescription={#PluginName} Setup
UninstallDisplayName={#PluginName}
UninstallDisplayIcon={app}\{#PluginName}.ico
DefaultDirName={autopf64}\{#PluginName}
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=no
LicenseFile=..\..\LICENSE.txt
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
SetupIconFile=..\art\{#PluginName}.ico
WizardStyle=modern
WizardImageFile=..\art\{#PluginArt}wizard.png
WizardSmallImageFile=..\art\{#PluginArt}wizard-small.png
OutputBaseFilename={#OutputName}
OutputDir=.
SetupLogging=yes
#ifdef WithApp
ShowComponentSizes=no

[Types]
Name: "custom"; Description: "What you tick"; Flags: iscustom

[Components]
Name: "app"; Description: "The {#PluginName} app, which works without FL Studio"; Types: custom
Name: "plugin"; Description: "The plugin for FL Studio"; Types: custom
#endif

[Messages]
SetupWindowTitle={#PluginName} {#AppVersion}
WelcomeLabel1={#PluginName} {#AppVersion}
#ifdef WithApp
WizardSelectComponents=What to install
SelectComponentsDesc=The app, the plugin for FL Studio, or both?
SelectComponentsLabel2=Both do the same with a take. The app records from your sound card, and the plugin works inside FL Studio. You can run this again later to add the other one.
WelcomeLabel2={#PluginWhat}%n%nYou can install it as an app of its own, as a plugin for FL Studio, or both. An older {#PluginName} is replaced. Your takes and projects stay as they are.%n%nClose {#PluginName} and FL Studio before you go on.
#else
WelcomeLabel2={#PluginWhat}%n%nThis puts it where FL Studio looks for its plugins. An older {#PluginName} is replaced, also one that you copied there by hand. Your projects stay as they are.%n%nClose FL Studio before you go on.
#endif
FinishedHeadingLabel={#PluginName} is ready
FinishedLabelNoIcons=In FL Studio, open Options, Manage plugins, and click Find installed plugins. {#PluginName} is then among the {#PluginKind}.
FinishedLabel=In FL Studio, open Options, Manage plugins, and click Find installed plugins. {#PluginName} is then among the {#PluginKind}.
ClickFinish=

[Files]
#sub FlFile
Source: "{#Files}\{#PluginName}\*"; DestDir: "{code:FlTarget|{#Slot}}"; Check: UseFl({#Slot}); Flags: ignoreversion recursesubdirs createallsubdirs
#endsub
#define Slot
#for {Slot = 0; Slot < FlSlots; Slot++} FlFile
#ifdef WithApp
Source: "{#Files}\app\{#PluginName}.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion
#endif
Source: "..\art\{#PluginName}.ico"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\docs\{#PluginName} Users Guide.pdf"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\LICENSE.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; DestName: "THIRD_PARTY_NOTICES.txt"; Flags: ignoreversion

[Icons]
#ifdef WithApp
Name: "{autoprograms}\{#PluginName}"; Filename: "{app}\{#PluginName}.exe"; Components: app
#endif
Name: "{autoprograms}\{#PluginName} User's Guide"; Filename: "{app}\{#PluginName} Users Guide.pdf"

[Run]
#ifdef WithApp
; Not with Setup's administrator rights: Windows lets nobody drop a file on such a program.
Filename: "{app}\{#PluginName}.exe"; Description: "Open {#PluginName}"; Components: app; Flags: postinstall nowait skipifsilent runasoriginaluser
; Not ticked by itself, or it would cover the program.
Filename: "{app}\{#PluginName} Users Guide.pdf"; Description: "Open the user's guide"; Components: app; Flags: postinstall shellexec nowait skipifsilent skipifdoesntexist unchecked
  #define GuideFor "Components: not app; "
#else
  #define GuideFor ""
#endif
Filename: "{app}\{#PluginName} Users Guide.pdf"; Description: "Open the user's guide"; {#GuideFor}Flags: postinstall shellexec nowait skipifsilent skipifdoesntexist

[UninstallDelete]
; Setup leaves a folder that was there before it, so one made by hand would stay behind empty.
#sub FlFolder
Type: dirifempty; Name: "{code:FlTarget|{#Slot}}"; Check: UseFl({#Slot})
#endsub
#for {Slot = 0; Slot < FlSlots; Slot++} FlFolder

[Code]
const
  PluginsFolder = '\Plugins\Fruity\{#PluginFolder}';

var
  FlFolders: TStringList;       // every FL Studio found, without a backslash at the end
  FlPage: TInputOptionWizardPage;

function PluginWanted: Boolean;
begin
#ifdef WithApp
  Result := WizardIsComponentSelected('plugin');
#else
  Result := True;
#endif
end;

procedure AddFl(Folder: String);
begin
  Folder := RemoveBackslashUnlessRoot(Trim(Folder));
  if (Folder <> '') and (FlFolders.Count < {#FlSlots}) and DirExists(Folder + PluginsFolder)
     and (FlFolders.IndexOf(Folder) < 0) then
    FlFolders.Add(Folder);
end;

{ FL Studio notes the folder it was installed to for the user who runs it. That is one version
  at most, and Setup may be running as another user, so Program Files is searched as well.
  /FL="folder" adds one by hand. }
procedure FindFl;
var
  Found: TFindRec;
  Base, Folder: String;
begin
  FlFolders := TStringList.Create;
  AddFl(ExpandConstant('{param:FL}'));
  Base := ExpandConstant('{commonpf64}\Image-Line');
  if FindFirst(Base + '\FL Studio*', Found) then
  try
    repeat
      if Found.Attributes and FILE_ATTRIBUTE_DIRECTORY <> 0 then
        AddFl(Base + '\' + Found.Name);
    until not FindNext(Found);
  finally
    FindClose(Found);
  end;
  if RegQueryStringValue(HKCU, 'Software\Image-Line\Shared\Paths', 'Install path', Folder) then
    AddFl(Folder);
end;

function InitializeSetup: Boolean;
var
  I: Integer;
begin
  FindFl;
  for I := 0 to FlFolders.Count - 1 do
    Log('FL Studio found: ' + FlFolders[I]);
  if FlFolders.Count = 0 then
    Log('No FL Studio found');
  Result := True;
end;

procedure ShowFl(From: Integer);
var
  I: Integer;
begin
  for I := From to FlFolders.Count - 1 do
  begin
    FlPage.Add(FlFolders[I]);
    FlPage.Values[I] := True;
  end;
end;

procedure AddFlByHand(Sender: TObject);
var
  Folder: String;
  Known: Integer;
begin
  Folder := ExpandConstant('{commonpf64}');
  if not BrowseForFolder('Choose the folder FL Studio is installed in.', Folder, False) then
    Exit;
  Known := FlFolders.Count;
  AddFl(Folder);
  if FlFolders.Count > Known then
    ShowFl(Known)
  else
    MsgBox('There is no FL Studio in that folder, or it is in the list already. The right folder has FL64.exe in it.', mbInformation, MB_OK);
end;

procedure InitializeWizard;
var
  Button: TNewButton;
  Text: String;
begin
  if FlFolders.Count = 0 then
    Text := 'No FL Studio was found. Click "Another folder" and choose the one it is installed in.'
  else
    Text := 'Each version of FL Studio has its own folder. After you install a new one, run this again.';
  FlPage := CreateInputOptionPage(wpSelectComponents, 'FL Studio', 'Which FL Studio gets the plugin?', Text, False, True);
  Button := TNewButton.Create(FlPage);
  Button.Parent := FlPage.Surface;
  Button.Caption := '&Another folder...';
  Button.Width := ScaleX(120);
  Button.Height := WizardForm.NextButton.Height;
  Button.Top := FlPage.SurfaceHeight - Button.Height;
  Button.OnClick := @AddFlByHand;
  FlPage.CheckListBox.Height := Button.Top - ScaleY(8) - FlPage.CheckListBox.Top;
  ShowFl(0);
#ifdef WithApp
  WizardForm.ComponentsDiskSpaceLabel.Visible := False;
  { Without an FL Studio the plugin is there to be ticked, but not by itself. }
  if (FlFolders.Count = 0) and (ExpandConstant('{param:COMPONENTS}') = '') then
    WizardSelectComponents('!plugin');
#endif
end;

function UseFl(Slot: Integer): Boolean;
begin
  Result := PluginWanted and (Slot < FlFolders.Count) and FlPage.Values[Slot];
end;

function FlTarget(Slot: String): String;
var
  I: Integer;
begin
  I := StrToInt(Slot);
  if I < FlFolders.Count then
    Result := FlFolders[I] + PluginsFolder + '\{#PluginName}'
  else
    Result := ExpandConstant('{tmp}');
end;

{ One FL Studio needs no question. }
function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = FlPage.ID) and ((FlFolders.Count = 1) or not PluginWanted);
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  I: Integer;
begin
  Result := True;
#ifdef WithApp
  if (CurPageID = wpSelectComponents) and (WizardSelectedComponents(False) = '') then
  begin
    SuppressibleMsgBox('Tick the app, the plugin, or both.', mbInformation, MB_OK, IDOK);
    Result := False;
  end;
#endif
  if CurPageID <> FlPage.ID then
    Exit;
  Result := False;
  for I := 0 to FlFolders.Count - 1 do
    Result := Result or FlPage.Values[I];
  if not Result then
    SuppressibleMsgBox('Tick at least one FL Studio, or click "Another folder" to add yours.', mbInformation, MB_OK, IDOK);
end;

function IsHeld(FileName: String): Boolean;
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

{ A plugin that is open in FL Studio can't be replaced. Windows, or a virus scanner, can hold a program for
  a moment after it was closed, so what is only that gets five seconds to pass. }
function InUse(FileName: String): Boolean;
var
  I: Integer;
begin
  Result := IsHeld(FileName);
  I := 0;
  while Result and (I < 25) do
  begin
    Sleep(200);
    Result := IsHeld(FileName);
    I := I + 1;
  end;
  if Result then
    Log('In use: ' + FileName)
  else if I > 0 then
    Log(Format('Free after %d ms: %s', [200 * I, FileName]));
end;

function AnythingInUse: Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 0 to FlFolders.Count - 1 do
    Result := Result or (UseFl(I) and InUse(FlTarget(IntToStr(I)) + '\{#PluginName}_x64.dll'));
end;

#ifdef WithApp
{ The same for the program while it runs. }
function AppInUse: Boolean;
begin
  Result := InUse(ExpandConstant('{app}\{#PluginName}.exe'));
end;

{ Windows found the program open, and the user let Setup close it, which happens right after CurStepChanged. }
function AppGetsClosed: Boolean;
begin
  Result := WizardForm.PreparingYesRadio.Visible and WizardForm.PreparingYesRadio.Checked;
  Log(Format('Closing it: asked %d, yes %d', [Ord(WizardForm.PreparingYesRadio.Visible), Ord(WizardForm.PreparingYesRadio.Checked)]));
end;

function InitializeUninstall: Boolean;
begin
  Result := True;
  while Result and AppInUse do
    Result := SuppressibleMsgBox('{#PluginName} is open. Close it and choose Retry. Your latest take is kept.',
                                 mbError, MB_RETRYCANCEL, IDCANCEL) = IDRETRY;
end;

{ The page before installing: what was ticked, without the "setup type" that nobody chose. }
function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo, MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := MemoComponentsInfo;
end;

{ What to do next depends on what was installed. }
procedure CurPageChanged(CurPageID: Integer);
var
  Text: String;
begin
  if CurPageID <> wpFinished then
    Exit;
  if WizardIsComponentSelected('app') then
    Text := '{#PluginName} is in the Start menu.';
  if PluginWanted then
  begin
    if Text <> '' then
      Text := Text + #13#10#13#10;
    Text := Text + 'For the plugin, open Options, Manage plugins in FL Studio, and click Find installed plugins. {#PluginName} is then among the {#PluginKind}.';
  end;
  WizardForm.FinishedLabel.Caption := Text;
end;
#endif

{ Before anything is changed: all files must be free, or nothing is installed at all. Setup has
  by now offered to close the programs that Windows knows are using them. }
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep <> ssInstall then
    Exit;
#ifdef WithApp
  while WizardIsComponentSelected('app') and not AppGetsClosed and AppInUse do
    if SuppressibleMsgBox('{#PluginName} is open. Close it and choose Retry. Your latest take is kept.',
                          mbError, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
      Abort;
#endif
  while AnythingInUse do
    if SuppressibleMsgBox('{#PluginName} is open in FL Studio. Save your project, close FL Studio, and choose Retry.',
                          mbError, MB_RETRYCANCEL, IDCANCEL) <> IDRETRY then
      Abort;
end;
