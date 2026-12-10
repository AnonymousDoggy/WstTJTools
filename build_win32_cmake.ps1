# WstTJTools local CMake build/package script (Windows + MSVC 2019 x86)
# Usage: powershell -ExecutionPolicy Bypass -File build_win32_cmake.ps1
param(
    [string]$Qt5Dir = "",
    [switch]$NoClean
)

$ErrorActionPreference = 'Stop'
$Root = $PSScriptRoot
$BuildDir = Join-Path $Root 'build-cmake'
$DistDir = Join-Path $Root 'dist-cmake'

function Find-Tool([string]$Name, [string[]]$ExtraCandidates) {
    $cmd = Get-Command $Name -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($c in $ExtraCandidates) {
        if (Test-Path $c) { return $c }
    }
    return ""
}

# ---- locate Visual Studio 2019 ----
$vswhere = "C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe"
$vsPath = ""
if (Test-Path $vswhere) {
    $vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath) | Select-Object -First 1
}
if (-not $vsPath) {
    foreach ($p in @("C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional",
                     "C:\Program Files (x86)\Microsoft Visual Studio\2019\Enterprise",
                     "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community")) {
        if (Test-Path $p) { $vsPath = $p; break }
    }
}
if (-not $vsPath) { throw "Visual Studio 2019 with C++ tools not found" }

$cmakeExt = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin'
$cmake = Find-Tool 'cmake' @((Join-Path $cmakeExt 'cmake.exe'))
$cpack = Find-Tool 'cpack' @((Join-Path $cmakeExt 'cpack.exe'))
if (-not $cmake) { throw "cmake.exe not found" }
if (-not $cpack) { throw "cpack.exe not found" }

# ---- locate Qt5 ----
if (-not $Qt5Dir) {
    $Qt5Dir = Join-Path $Root '.toolchain\qt\5.15.2\msvc2019\lib\cmake\Qt5'
}
if (-not (Test-Path (Join-Path $Qt5Dir 'Qt5Config.cmake'))) { throw "Qt5 not found: $Qt5Dir" }

Write-Host "[1/4] configure CMake (Visual Studio 16 2019 / Win32)" -ForegroundColor Cyan
if (-not $NoClean) {
    Remove-Item -Recurse -Force $BuildDir, $DistDir -ErrorAction SilentlyContinue
}
New-Item -ItemType Directory -Force -Path $BuildDir, $DistDir | Out-Null

& $cmake -S $Root -B $BuildDir -G "Visual Studio 16 2019" -A Win32 `
    "-DQt5_DIR=$Qt5Dir" `
    "-DCMAKE_INSTALL_PREFIX=$DistDir"
if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }

Write-Host "[2/4] build (Release)" -ForegroundColor Cyan
& $cmake --build $BuildDir --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "build failed" }

Write-Host "[3/4] install to dist-cmake" -ForegroundColor Cyan
& $cmake --install $BuildDir --config Release
if ($LASTEXITCODE -ne 0) { throw "install failed" }

Write-Host "[4/4] cpack zip" -ForegroundColor Cyan
& $cpack --config (Join-Path $BuildDir 'CPackConfig.cmake') -C Release -B $BuildDir
if ($LASTEXITCODE -ne 0) { throw "package failed" }

$zip = Join-Path $BuildDir 'WstTJTools_win32.zip'
if (-not (Test-Path $zip)) { throw "package not generated: $zip" }

Write-Host ""
Write-Host "Build finished:" -ForegroundColor Green
Write-Host "  install dir: $DistDir"
Write-Host "  package:     $zip"
