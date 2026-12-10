@echo off
setlocal EnableExtensions EnableDelayedExpansion

rem =====================================================================
rem  WstTJTools one-click build script (MSVC 2019 x86 + Qt 5.15.2 x86)
rem
rem  What it does:
rem    1. clean build-cmake and dist
rem    2. configure with CMake (Visual Studio 16 2019 / Win32)
rem    3. build Release (exe + Qt GUI dll)
rem    4. install to dist with ALL runtime dependencies
rem       (Qt5Core/Gui/Widgets, platforms/styles plugins, MSVC + UCRT)
rem    5. create WstTJTools_win32.zip and copy it to the project root
rem    6. remove the temporary dist folder (the zip is self-contained)
rem
rem  Usage:
rem    build_win32.bat              (double-click also works)
rem    build_win32.bat --no-pause   (for CI / automation)
rem
rem  Optional environment variable:
rem    QT5_DIR  - Qt5 cmake dir; default .toolchain\qt\5.15.2\msvc2019\lib\cmake\Qt5
rem =====================================================================

cd /d "%~dp0"
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "BUILD=%ROOT%\build-cmake"
set "DIST=%ROOT%\dist"
set "PF86=%ProgramFiles(x86)%"

set "NOPAUSE="
if /i "%~1"=="--no-pause" set "NOPAUSE=1"

rem do not keep MSBuild worker nodes alive after a failed build
set "MSBUILDDISABLENODEREUSE=1"

rem ---------------------------------------------------------------------
rem 1. locate Visual Studio 2019 with C++ x86/x64 tools
rem ---------------------------------------------------------------------
set "VSPATH="
set "VSWHERE=%PF86%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
)

if not defined VSPATH if exist "%PF86%\Microsoft Visual Studio\2019\Professional" set "VSPATH=%PF86%\Microsoft Visual Studio\2019\Professional"
if not defined VSPATH if exist "%PF86%\Microsoft Visual Studio\2019\Enterprise"  set "VSPATH=%PF86%\Microsoft Visual Studio\2019\Enterprise"
if not defined VSPATH if exist "%PF86%\Microsoft Visual Studio\2019\Community"   set "VSPATH=%PF86%\Microsoft Visual Studio\2019\Community"
if not defined VSPATH (
    echo [ERROR] Visual Studio 2019 with C++ tools not found.
    echo         Install "Desktop development with C++" for VS 2019.
    goto :error
)
echo [INFO] Visual Studio: %VSPATH%

rem ---------------------------------------------------------------------
rem 2. locate cmake / cpack (PATH first, then VS bundled copy)
rem ---------------------------------------------------------------------
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "CPACK=cpack"
where cpack >nul 2>nul
if errorlevel 1 set "CPACK=%VSPATH%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cpack.exe"

"%CMAKE%" --version >nul 2>nul
if errorlevel 1 (
    echo [ERROR] cmake.exe not found or not usable.
    goto :error
)
"%CPACK%" --version >nul 2>nul
if errorlevel 1 (
    echo [ERROR] cpack.exe not found or not usable.
    goto :error
)

rem ---------------------------------------------------------------------
rem 3. locate Qt5
rem ---------------------------------------------------------------------
if not defined QT5_DIR set "QT5_DIR=%ROOT%\.toolchain\qt\5.15.2\msvc2019\lib\cmake\Qt5"
if not exist "%QT5_DIR%\Qt5Config.cmake" (
    echo [ERROR] Qt5 not found: "%QT5_DIR%"
    echo         Set the QT5_DIR environment variable to the Qt5 cmake folder,
    echo         for example: set QT5_DIR=C:\Qt\5.15.2\msvc2019\lib\cmake\Qt5
    goto :error
)
echo [INFO] Qt5: %QT5_DIR%

rem ---------------------------------------------------------------------
rem 4. clean
rem ---------------------------------------------------------------------
echo.
echo [1/6] Cleaning build folders...
if exist "%BUILD%" rmdir /s /q "%BUILD%"
if exist "%DIST%"  rmdir /s /q "%DIST%"
mkdir "%BUILD%" 2>nul
mkdir "%DIST%"  2>nul

rem ---------------------------------------------------------------------
rem 5. configure
rem ---------------------------------------------------------------------
echo [2/6] Configuring CMake ^(Visual Studio 16 2019 / Win32^)...
"%CMAKE%" -S "%ROOT%" -B "%BUILD%" -G "Visual Studio 16 2019" -A Win32 ^
    "-DQt5_DIR=%QT5_DIR%" ^
    "-DCMAKE_INSTALL_PREFIX=%DIST%"
if errorlevel 1 goto :error

rem ---------------------------------------------------------------------
rem 6. build
rem ---------------------------------------------------------------------
echo [3/6] Building Release...
"%CMAKE%" --build "%BUILD%" --config Release --parallel
if errorlevel 1 goto :error

rem ---------------------------------------------------------------------
rem 7. install (exe + dll + Qt runtime + plugins + MSVC/UCRT)
rem ---------------------------------------------------------------------
echo [4/6] Installing to dist with all runtime dependencies...
"%CMAKE%" --install "%BUILD%" --config Release
if errorlevel 1 goto :error
if not exist "%DIST%\WstTJTools.exe" (
    echo [ERROR] %DIST%\WstTJTools.exe was not generated.
    goto :error
)

rem ---------------------------------------------------------------------
rem 8. package zip and copy to project root
rem ---------------------------------------------------------------------
echo [5/6] Creating zip package...
"%CPACK%" --config "%BUILD%\CPackConfig.cmake" -C Release -B "%BUILD%"
if errorlevel 1 goto :error
if not exist "%BUILD%\WstTJTools_win32.zip" (
    echo [ERROR] zip package was not generated.
    goto :error
)
copy /y "%BUILD%\WstTJTools_win32.zip" "%ROOT%\WstTJTools_win32.zip" >nul
if errorlevel 1 goto :error

rem ---------------------------------------------------------------------
rem 9. remove the temporary install folder (zip already contains everything)
rem ---------------------------------------------------------------------
echo [6/6] Removing temporary dist folder...
if exist "%DIST%" rmdir /s /q "%DIST%" 2>nul
if exist "%DIST%" echo [WARN] dist folder could not be fully removed.

echo.
echo ==================================================
echo  Build finished
echo    ZIP : %ROOT%\WstTJTools_win32.zip
echo ==================================================
echo  The zip already contains:
echo    - WstTJTools.exe / WstTJToolsGui.dll
echo    - Qt5Core / Qt5Gui / Qt5Widgets DLLs
echo    - platforms\qwindows.dll, styles\qwindowsvistastyle.dll, qt.conf
echo    - MSVC runtime and UCRT DLLs
echo ==================================================
echo.
if not defined NOPAUSE pause
endlocal
exit /b 0

:error
echo.
echo [FAILED] Build aborted.
echo.
if not defined NOPAUSE pause
endlocal
exit /b 1
