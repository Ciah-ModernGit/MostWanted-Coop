@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

set "VSINSTALL="
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
        set "VSINSTALL=%%I"
    )
)

if defined VSINSTALL if exist "!VSINSTALL!\VC\Auxiliary\Build\vcvarsall.bat" (
    set "VCVARS=!VSINSTALL!\VC\Auxiliary\Build\vcvarsall.bat"
)

if "%VCVARS%"=="" (
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
    if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
    if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat"
    if exist "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat" set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
)

if "%VCVARS%"=="" (
    echo [ERROR] Visual Studio C++ x86 tools were not found.
    echo Install Visual Studio 2022 Build Tools with "Desktop development with C++".
    exit /b 1
)

call "%VCVARS%" x86 >nul
if errorlevel 1 (
    echo [ERROR] vcvarsall.bat x86 failed.
    exit /b 1
)

set "CMAKE_EXE="
where cmake >nul 2>nul
if not errorlevel 1 set "CMAKE_EXE=cmake"
if "%CMAKE_EXE%"=="" if defined VSINSTALL if exist "!VSINSTALL!\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" set "CMAKE_EXE=!VSINSTALL!\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if "%CMAKE_EXE%"=="" (
    echo [ERROR] CMake was not found. Install CMake or the Visual Studio CMake component.
    exit /b 1
)

set "GEN=NMake Makefiles"
where ninja >nul 2>nul
if not errorlevel 1 set "GEN=Ninja"

rem The build folder may contain a cache from a different generator/toolchain.
rem Remove only generated build output before configuring a clean Win32 build.
if exist build rmdir /s /q build

 echo [BUILD] Generator: %GEN% ^| Target: Win32 x86 Release
"%CMAKE_EXE%" -S . -B build -G "%GEN%" -DCMAKE_BUILD_TYPE=Release
if errorlevel 1 exit /b 1

"%CMAKE_EXE%" --build build --config Release
if errorlevel 1 exit /b 1

if not exist "build\NFSMWCoopCareer.asi" (
    echo [ERROR] Build finished without NFSMWCoopCareer.asi.
    exit /b 1
)
if not exist "build\CoopCoreTests.exe" (
    echo [ERROR] Build finished without CoopCoreTests.exe.
    exit /b 1
)

echo [BUILD] Success.
echo [BUILD] Plugin : build\NFSMWCoopCareer.asi
echo [BUILD] Tests  : build\CoopCoreTests.exe
exit /b 0
