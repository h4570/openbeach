# Configures and builds the project with the CMake bundled with Visual Studio 2026
# (the generator "Visual Studio 18 2026" needs CMake >= 4.2).
#   ./build.ps1                     -> x64 Debug (build/x64)
#   ./build.ps1 -Config release     -> RelWithDebInfo
#   ./build.ps1 -Arch arm64         -> arm64 Debug (build/arm64)
#   ./build.ps1 -Test               -> build, then run the unit tests (ctest, no game; docs/testing/unit-tests.md)
param(
    [ValidateSet('debug', 'release')][string]$Config = 'debug',
    [ValidateSet('x64', 'arm64')][string]$Arch = 'x64',
    [switch]$Test
)
$ErrorActionPreference = 'Stop'

# An arm64 build needs the ARM64 MSVC tools; an x64 one the x86/x64 cross tools.
$tools = if ($Arch -eq 'arm64') { 'Microsoft.VisualStudio.Component.VC.Tools.ARM64' } else { 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64' }
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires $tools -property installationPath
$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
if (-not (Test-Path $cmake)) { throw "CMake not found in Visual Studio installation: $vs" }

Push-Location $PSScriptRoot
try {
    & $cmake --preset $Arch
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    & $cmake --build --preset "$Arch-$Config"
    if ($LASTEXITCODE -or -not $Test) { exit $LASTEXITCODE }
    & (Join-Path (Split-Path $cmake) 'ctest.exe') --preset "$Arch-$Config"
    exit $LASTEXITCODE
} finally {
    Pop-Location
}
