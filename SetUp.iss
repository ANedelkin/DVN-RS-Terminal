; Build with one of:
;   ISCC.exe /DArchitecture=x86 SetUp.iss
;   ISCC.exe /DArchitecture=x64 SetUp.iss

#include "DVN RS Terminal\ProductInfo.h"

#ifndef Architecture
  #error Architecture must be x86 or x64
#endif

#define VCRedistDir GetEnv("VC_REDIST_DIR")

#if VCRedistDir == ""
  #error VC_REDIST_DIR must point to a directory containing the x86 and x64 VC redistributable installers
#endif

#if Architecture == "x64"
  #define BuildDir "x64\Release"
  #define VCRedistName "VC_redist.x64.exe"
  #define InstallerArchitecture "x64"
  #define VCRuntimeRegistryKey "SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64"
#elif Architecture == "x86"
  #define BuildDir "Release"
  #define VCRedistName "VC_redist.x86.exe"
  #define InstallerArchitecture "x86"
  #define VCRuntimeRegistryKey "SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x86"
#else
  #error Architecture must be x86 or x64
#endif

[Setup]
AppId={#PRODUCT_APP_ID}
AppName={#PRODUCT_NAME}
AppVersion={#PRODUCT_VERSION}
AppPublisher={#PRODUCT_PUBLISHER}
DefaultDirName={autopf}\{#PRODUCT_NAME}
UninstallDisplayIcon={app}\{#PRODUCT_EXE_NAME}
#if Architecture == "x64"
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
#else
ArchitecturesAllowed=x86compatible
#endif
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=InstallerOutput
OutputBaseFilename=DVNRSTerminal_{#PRODUCT_VERSION}_Setup_{#InstallerArchitecture}
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BuildDir}\{#PRODUCT_EXE_NAME}"; DestDir: "{app}"; DestName: "{#PRODUCT_EXE_NAME}"; Flags: ignoreversion
Source: "{#VCRedistDir}\{#VCRedistName}"; DestDir: "{tmp}"

[Icons]
Name: "{autoprograms}\{#PRODUCT_NAME}"; Filename: "{app}\{#PRODUCT_EXE_NAME}"
Name: "{autodesktop}\{#PRODUCT_NAME}"; Filename: "{app}\{#PRODUCT_EXE_NAME}"; Tasks: desktopicon

[Run]
Filename: "{tmp}\{#VCRedistName}"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing Visual C++ Redistributable..."; Flags: runhidden; Check: ShouldInstallVC
Filename: "{app}\{#PRODUCT_EXE_NAME}"; Description: "{cm:LaunchProgram,{#StringChange(PRODUCT_NAME, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
function ShouldInstallVC: Boolean;
var
  installedValue: Cardinal;
begin
  try
    if RegValueExists(HKLM, '{#VCRuntimeRegistryKey}', 'Installed') and
       RegQueryDWordValue(HKLM, '{#VCRuntimeRegistryKey}', 'Installed', installedValue) then
      Result := (installedValue <> 1)
    else
      Result := True;
  except
    Result := True;
  end;
end;
