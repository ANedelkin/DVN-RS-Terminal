[CmdletBinding()]
param(
    [string]$WxWidgetsDir = $env:WXWIN5,
    [string]$VCRedistDir = $env:VC_REDIST_DIR
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repositoryRoot = [System.IO.Path]::GetFullPath($PSScriptRoot)
$solution = Join-Path $repositoryRoot 'DVN RS Terminal.sln'
$setupScript = Join-Path $repositoryRoot 'SetUp.iss'
$productInfo = Join-Path $repositoryRoot 'DVN RS Terminal\ProductInfo.h'
$installerOutput = Join-Path $repositoryRoot 'InstallerOutput'
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$defaultIscc = Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe'

function Assert-PathExists {
    param(
        [Parameter(Mandatory)]
        [string]$Path,

        [Parameter(Mandatory)]
        [string]$Description
    )

    if (-not (Test-Path -LiteralPath $Path)) {
        throw "$Description was not found: $Path"
    }
}

function Invoke-BuildCommand {
    param(
        [Parameter(Mandatory)]
        [string]$FilePath,

        [Parameter(Mandatory)]
        [string[]]$Arguments
    )

    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "Command failed with exit code $LASTEXITCODE`: $FilePath"
    }
}

if ([string]::IsNullOrWhiteSpace($WxWidgetsDir)) {
    throw 'WXWIN5 is not configured. Set it or pass -WxWidgetsDir.'
}

if ([string]::IsNullOrWhiteSpace($VCRedistDir)) {
    throw 'VC_REDIST_DIR is not configured. Set it or pass -VCRedistDir.'
}

$WxWidgetsDir = [System.IO.Path]::GetFullPath($WxWidgetsDir)
$VCRedistDir = [System.IO.Path]::GetFullPath($VCRedistDir)

Assert-PathExists $solution 'Visual Studio solution'
Assert-PathExists $setupScript 'Inno Setup script'
Assert-PathExists $productInfo 'Product information file'
Assert-PathExists (Join-Path $WxWidgetsDir 'include') 'wxWidgets include directory'
Assert-PathExists (Join-Path $WxWidgetsDir 'lib\vc_lib') 'wxWidgets x86 library directory'
Assert-PathExists (Join-Path $WxWidgetsDir 'lib\vc_x64_lib') 'wxWidgets x64 library directory'
Assert-PathExists (Join-Path $VCRedistDir 'VC_redist.x86.exe') 'x86 Visual C++ redistributable'
Assert-PathExists (Join-Path $VCRedistDir 'VC_redist.x64.exe') 'x64 Visual C++ redistributable'
Assert-PathExists $vswhere 'Visual Studio locator'

$msbuild = & $vswhere -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' |
    Select-Object -First 1

if ([string]::IsNullOrWhiteSpace($msbuild)) {
    throw 'MSBuild was not found. Install Visual Studio 2022 with Desktop development with C++.'
}

$isccCommand = Get-Command 'ISCC.exe' -ErrorAction SilentlyContinue
$iscc = if ($isccCommand) { $isccCommand.Source } else { $defaultIscc }
Assert-PathExists $iscc 'Inno Setup compiler'

$header = Get-Content -LiteralPath $productInfo -Raw
$versionMatch = [regex]::Match($header, '#define\s+PRODUCT_VERSION\s+"(\d+\.\d+\.\d+)"')
if (-not $versionMatch.Success) {
    throw 'PRODUCT_VERSION must use a three-part version such as 0.1.0.'
}
$version = $versionMatch.Groups[1].Value

$env:WXWIN5 = $WxWidgetsDir
$env:VC_REDIST_DIR = $VCRedistDir

Write-Host 'Building Release|x86...'
Invoke-BuildCommand $msbuild @(
    $solution,
    '/m',
    '/p:Configuration=Release',
    '/p:Platform=x86'
)

Write-Host 'Building Release|x64...'
Invoke-BuildCommand $msbuild @(
    $solution,
    '/m',
    '/p:Configuration=Release',
    '/p:Platform=x64'
)

$x86Program = Join-Path $repositoryRoot 'Release\DVN RS Terminal.exe'
$x64Program = Join-Path $repositoryRoot 'x64\Release\DVN RS Terminal.exe'
Assert-PathExists $x86Program 'x86 program output'
Assert-PathExists $x64Program 'x64 program output'

$installerOutputFullPath = [System.IO.Path]::GetFullPath($installerOutput)
$installerOutputParent = [System.IO.Directory]::GetParent($installerOutputFullPath)
if (-not $installerOutputParent -or
    -not [string]::Equals($installerOutputParent.FullName, $repositoryRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "Installer output must be a direct child of the repository: $installerOutputFullPath"
}

if (Test-Path -LiteralPath $installerOutputFullPath) {
    Remove-Item -LiteralPath $installerOutputFullPath -Recurse -Force
}

Write-Host 'Building x86 installer...'
Invoke-BuildCommand $iscc @('/DArchitecture=x86', $setupScript)

Write-Host 'Building x64 installer...'
Invoke-BuildCommand $iscc @('/DArchitecture=x64', $setupScript)

$x86Installer = Join-Path $installerOutputFullPath "DVNRSTerminal_${version}_Setup_x86.exe"
$x64Installer = Join-Path $installerOutputFullPath "DVNRSTerminal_${version}_Setup_x64.exe"
Assert-PathExists $x86Installer 'x86 installer'
Assert-PathExists $x64Installer 'x64 installer'

Write-Host ''
Write-Host "Installers built successfully for version $version`:"
Write-Host "  $x86Installer"
Write-Host "  $x64Installer"
