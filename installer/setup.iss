#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif
[Setup]
AppName=DAW Recorder
AppVersion={#AppVersion}
SetupIconFile=icon.ico
UninstallDisplayIcon={app}\DAW Recorder.exe
AppPublisher=AdsMusic
DefaultDirName={autopf}\DAW Recorder
DefaultGroupName=DAW Recorder
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..
OutputBaseFilename=DawRecorder-Windows-Setup
Compression=lzma2
SolidCompression=yes

[Files]
Source: "..\out\DAW Recorder.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\out\ffmpeg.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\out\Recorder Send.vst3\*"; DestDir: "{commoncf64}\VST3\Recorder Send.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\DAW Recorder"; Filename: "{app}\DAW Recorder.exe"
Name: "{autodesktop}\DAW Recorder"; Filename: "{app}\DAW Recorder.exe"
