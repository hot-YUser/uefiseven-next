@echo off
setlocal EnableExtensions

rem =============================================================================
rem UefiSeven-Next release build (Windows x64)
rem =============================================================================
rem Builds the whole suite with MSVC x64 + CMake + Ninja, runs CTest, and stages
rem a portable bundle in dist\UefiSeven-Next-v<version>-win64\.
rem The version comes from project(VERSION) in CMakeLists.txt.
rem =============================================================================

set "REPO_ROOT=%~dp0.."
for %%I in ("%REPO_ROOT%") do set "REPO_ROOT=%%~fI"
set "BUILD_DIR=%REPO_ROOT%\build-release"

where cl.exe >nul 2>&1
if not errorlevel 1 goto :have_cl

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] MSVC not in PATH and vswhere.exe not found. Run from x64 Native Tools Command Prompt.
    exit /b 1
)
for /f "usebackq delims=" %%P in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS_DIR=%%P"
if not defined VS_DIR (
    echo [ERROR] No Visual Studio x64 C/C++ toolchain installation found.
    exit /b 1
)
call "%VS_DIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

:have_cl

echo [1/4] Configuring CMake (Release, static /MT)...
cmake -S "%REPO_ROOT%" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DUEFISEVEN_STATIC_RUNTIME=ON
if errorlevel 1 exit /b 1

echo [2/4] Building full UefiSeven-Next suite...
cmake --build "%BUILD_DIR%"
if errorlevel 1 exit /b 1

echo [3/4] Running all CTest suites...
ctest --test-dir "%BUILD_DIR%" --output-on-failure
if errorlevel 1 exit /b 1

set "U7_VER="
for /f "tokens=2" %%V in ('"%BUILD_DIR%\uefiseven-iso.exe" --version') do set "U7_VER=%%V"
if not defined U7_VER (
    echo [ERROR] Could not read the version from uefiseven-iso.exe --version
    exit /b 1
)
set "DIST_DIR=%REPO_ROOT%\dist\UefiSeven-Next-v%U7_VER%-win64"

echo [4/4] Staging portable bundle into "%DIST_DIR%"...
if exist "%DIST_DIR%" rmdir /s /q "%DIST_DIR%"
mkdir "%DIST_DIR%"
copy /y "%BUILD_DIR%\UefiSevenNext.efi"      "%DIST_DIR%\" >nul
copy /y "%BUILD_DIR%\UefiSevenNextDxe.efi"   "%DIST_DIR%\" >nul
copy /y "%BUILD_DIR%\u7gop.sys"              "%DIST_DIR%\" >nul
copy /y "%BUILD_DIR%\u7kbd.sys"              "%DIST_DIR%\" >nul
copy /y "%BUILD_DIR%\uefiseven-iso.exe"      "%DIST_DIR%\" >nul
copy /y "%BUILD_DIR%\uefiseven-deploy.exe"   "%DIST_DIR%\" >nul
copy /y "%REPO_ROOT%\scripts\Drag_ISO_Here.cmd" "%DIST_DIR%\" >nul
copy /y "%REPO_ROOT%\assets\UefiSeven.unattended.ini" "%DIST_DIR%\UefiSeven.ini" >nul
copy /y "%REPO_ROOT%\README.md"              "%DIST_DIR%\" >nul
copy /y "%REPO_ROOT%\LICENSE"                "%DIST_DIR%\" >nul

echo.
echo [SUCCESS] Portable UefiSeven-Next v%U7_VER% bundle staged at:
echo           %DIST_DIR%
dir /b "%DIST_DIR%"
endlocal
exit /b 0
