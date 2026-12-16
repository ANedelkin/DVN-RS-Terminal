# Installer Implementation Plan

## 1. Goal

Add a repeatable Windows installer build for DVN RS Terminal using the same
packaging pattern as `1117-1D3 Programmer`:

- Inno Setup 6 produces separate x86 and x64 setup executables.
- A PowerShell script builds both Release configurations and then compiles both
  installers.
- A CMD wrapper makes the build convenient to start from Explorer.
- Each installer contains the matching Microsoft Visual C++ Redistributable and
  installs it only when the matching runtime is not already registered.
- Product name, version, publisher, and executable name come from the existing
  `ProductInfo.h`, so application and installer metadata cannot drift apart.

The intended outputs for version `0.1.0` are:

```text
InstallerOutput\DVNRSTerminal_0.1.0_Setup_x86.exe
InstallerOutput\DVNRSTerminal_0.1.0_Setup_x64.exe
```

## 2. Confirmed project inputs

| Input | Current value / location |
| --- | --- |
| Solution | `DVN RS Terminal.sln` |
| Product project | `DVN RS Terminal\DVN RS Terminal.vcxproj` |
| Product metadata | `DVN RS Terminal\ProductInfo.h` |
| x86 Release output | `Release\DVN RS Terminal.exe` |
| x64 Release output | `x64\Release\DVN RS Terminal.exe` |
| wxWidgets environment variable | `WXWIN5` |
| x86 wxWidgets libraries | `%WXWIN5%\lib\vc_lib` |
| x64 wxWidgets libraries | `%WXWIN5%\lib\vc_x64_lib` |
| MSVC runtime linkage | Dynamic (`MultiThreadedDLL`) |
| Installer compiler | Inno Setup 6 (`ISCC.exe`) |
| Runtime package source | `VC_REDIST_DIR` |

The solution exposes `x86` to MSBuild and maps it to the project's `Win32`
configuration, so the build script should use `/p:Platform=x86`, matching the
reference project.

## 3. Files to add or change

### 3.1 `DVN RS Terminal\ProductInfo.h`

Add a stable, newly generated GUID for the installer identity:

```cpp
#define PRODUCT_APP_ID "{{NEW-GUID-HERE}"
```

Generate this value once and never change it for later releases. Keeping the
same `AppId` lets Inno Setup recognize upgrades and preserves one uninstall
entry. It must not reuse the GUID of any other DVN product.

Keep `PRODUCT_VERSION` as the single release-version source. The build script
will require its existing three-part `major.minor.patch` form. Continue updating
`PRODUCT_VERSION_RESOURCE` alongside it because the Windows executable resource
requires four numeric parts.

### 3.2 `SetUp.iss`

Create an Inno Setup script derived from the `1117-1D3 Programmer` script, with
the following project-specific values and behavior:

1. Include `DVN RS Terminal\ProductInfo.h`.
2. Require an `Architecture` compiler define whose value is `x86` or `x64`.
3. Read `VC_REDIST_DIR` and fail compilation with a clear message when it is
   missing.
4. Map each architecture to its application output and redistributable:

   | Define | Application directory | Runtime file | Runtime registry key |
   | --- | --- | --- | --- |
   | `x86` | `Release` | `VC_redist.x86.exe` | `SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x86` |
   | `x64` | `x64\Release` | `VC_redist.x64.exe` | `SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64` |

5. Populate `[Setup]` from `PRODUCT_APP_ID`, `PRODUCT_NAME`,
   `PRODUCT_VERSION`, and `PRODUCT_PUBLISHER`.
6. Install per-user with `PrivilegesRequired=lowest`, matching the reference
   product. Use `{autopf}\{#PRODUCT_NAME}` and Inno Setup's architecture mode so
   the x64 build uses the 64-bit Program Files location when elevation and
   system policy allow it.
7. Restrict the x64 setup to `x64compatible` Windows and the x86 setup to
   `x86compatible` Windows.
8. Install `DVN RS Terminal.exe`, create a Start menu shortcut, and offer an
   unchecked desktop-shortcut task.
9. Copy the architecture-matched redistributable to `{tmp}`. Run it with
   `/install /quiet /norestart` only when the matching registry `Installed`
   value is absent or not `1`.
10. Offer to launch DVN RS Terminal after an interactive install, but not during
    silent installation.
11. Write installers to `InstallerOutput` using this naming scheme:
    `DVNRSTerminal_{version}_Setup_{architecture}`.
12. Enable solid compression and the modern wizard style.

Do not package debug binaries, PDB files, source files, device drivers, or
wxWidgets DLLs. The current project links against wxWidgets libraries at build
time and the reference package contains only the application executable plus
the VC++ runtime bootstrapper.

### 3.3 `Build-Installers.ps1`

Create a strict, fail-fast build script based on the reference script.

Parameters:

```powershell
param(
    [string]$WxWidgetsDir = $env:WXWIN5,
    [string]$VCRedistDir = $env:VC_REDIST_DIR
)
```

Implementation sequence:

1. Resolve all repository paths relative to `$PSScriptRoot`.
2. Validate the solution, setup script, product header, wxWidgets include and
   x86/x64 library directories, and both VC redistributable executables.
3. Find MSBuild through Visual Studio Installer's `vswhere.exe`, requiring the
   MSBuild component. Emit an actionable error if Visual Studio 2022 with
   Desktop development with C++ is unavailable.
4. Find `ISCC.exe` on `PATH`, falling back to
   `%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe`.
5. Parse `PRODUCT_VERSION` from `ProductInfo.h` and reject versions that are not
   exactly three numeric components.
6. Set process-local `WXWIN5` and `VC_REDIST_DIR` values from the resolved
   parameters so MSBuild and Inno Setup see the same inputs.
7. Build `Release|x86`, then `Release|x64`, using MSBuild `/m`.
8. Verify both expected product executables exist.
9. Remove only the repository-local `InstallerOutput` directory after its
   absolute path is resolved and verified as a direct child of the repository.
10. Compile `SetUp.iss` once with `/DArchitecture=x86` and once with
    `/DArchitecture=x64`.
11. Verify both versioned setup files exist and print their absolute paths.
12. Return a nonzero exit code immediately when any command or validation
    fails.

The output cleanup in step 9 is intentionally limited to generated installers;
the script must not clean the Visual Studio output folders or overwrite source
files.

### 3.4 `Build-Installers.cmd`

Add the same thin wrapper used by the reference product:

- invoke `Build-Installers.ps1` with `-NoProfile` and `ExecutionPolicy Bypass`;
- forward all command-line arguments;
- preserve the PowerShell exit code;
- display a useful failure message;
- pause so a build launched from Explorer remains readable.

The PowerShell script remains the automation/CI entry point because the CMD
wrapper always pauses.

### 3.5 `.gitignore`

Add `/InstallerOutput/`. Installers are generated release artifacts and should
not be committed to source control.

### 3.6 `README.md` and `TODO.md`

Once the implementation and clean-machine test pass:

- document installer prerequisites and the one-command build procedure;
- document `WXWIN5`, `VC_REDIST_DIR`, Visual Studio 2022 C++ tools, and Inno
  Setup 6;
- explain the two generated architectures and recommend x64 for 64-bit Windows;
- mark the installer and VC++ runtime TODO items complete.

## 4. Implementation order

### Phase 1: Product identity

1. Generate and add the unique `PRODUCT_APP_ID`.
2. Confirm the application version and release filename are final.

Exit criterion: the metadata header contains every macro used by both the
resource script and Inno Setup.

### Phase 2: Installer definition

1. Add `SetUp.iss`.
2. Compile it manually for both architectures against existing Release binaries
   to catch preprocessor, path, and registry-check errors early.

Exit criterion: both setup executables compile and contain the correct program
binary and matching redistributable.

### Phase 3: Repeatable build automation

1. Add `Build-Installers.ps1` and `Build-Installers.cmd`.
2. Add the generated-output ignore rule.
3. Run the full build from a fresh PowerShell process.

Exit criterion: one command builds both application architectures and both
installers, and missing prerequisites fail before compilation with actionable
messages.

### Phase 4: Installation and upgrade verification

Run the test matrix below, correct any installer defects, and then update the
README and TODO.

Exit criterion: install, launch, upgrade, uninstall, and runtime handling pass
on supported clean Windows environments.

## 5. Verification matrix

### Automated/build-host checks

- Run `Build-Installers.ps1` with environment-variable defaults.
- Run it again with explicit `-WxWidgetsDir` and `-VCRedistDir` parameters.
- Confirm both filenames contain the version from `ProductInfo.h`.
- Inspect both setup files with Inno Setup or an archive inspection tool and
  confirm each contains only the expected EXE and matching redistributable.
- Verify executable properties show DVN RS Terminal, version `0.1.0`, and DVN
  Ltd.
- Build with each required input deliberately missing and confirm the error
  identifies that input.

### Clean Windows test matrix

| Scenario | x86 setup | x64 setup |
| --- | --- | --- |
| Compatible OS accepts installer | Required | Required |
| Incompatible architecture is rejected | N/A | Required on 32-bit Windows |
| VC++ runtime absent: runtime installs | Required | Required |
| VC++ runtime present: runtime is skipped | Required | Required |
| Start menu shortcut launches application | Required | Required |
| Optional desktop shortcut behaves correctly | Required | Required |
| Application opens and enumerates COM ports | Required | Required |
| Uninstall removes program and shortcuts | Required | Required |
| User data/settings, if any, are not unexpectedly removed | Required | Required |

### Upgrade check

1. Build and install a setup with an earlier test version.
2. Increment both version macros correctly and build the next version.
3. Install the newer setup over the older one.
4. Confirm there is one application installation and one uninstall entry, the
   new executable is present, and shortcuts still work.

### Hardware release check

After installation, perform the existing release checks with an ExD1100-1700:

1. Open the correct COM port at 9600 8-N-1 with no flow control.
2. Send `ping` followed by carriage return and receive `pong`.
3. Send `id` followed by carriage return and receive `1117-1D3`.
4. Close and reopen the connection, then uninstall after closing the program.

## 6. Acceptance criteria

The installer work is complete when all of the following are true:

- A single noninteractive PowerShell command produces x86 and x64 Release
  installers from a clean checkout with documented prerequisites.
- Installer filenames and Windows metadata use the version in `ProductInfo.h`.
- Each setup installs only its matching application architecture and VC++
  runtime package.
- Existing compatible VC++ runtimes are not needlessly reinstalled.
- The application launches from installed shortcuts and passes the serial
  hardware smoke test.
- Upgrade behavior retains one product identity and uninstall entry.
- Uninstall removes installed application files and shortcuts cleanly.
- Generated installers are excluded from Git.
- README build/release instructions are complete and the two installer-related
  TODO items are checked.

## 7. Deliberate exclusions

The first implementation should match the proven DVN packaging routine and not
expand scope. The following require separate decisions before addition:

- code-signing certificates and signing automation;
- automatic updates;
- a combined architecture-selecting bootstrapper;
- online download of the VC++ runtime during setup;
- CI publishing, checksums, release notes, or artifact retention policy;
- installation of serial-adapter drivers.

These can be layered onto the deterministic two-installer build after the base
package has passed the clean-machine and hardware checks.
