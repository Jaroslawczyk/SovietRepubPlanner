@echo off
rem Builds build\route_test.exe (the offline check of src\route_core.h).
setlocal
cd /d "%~dp0\.."
set "VCVARS="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%i\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
call "%VCVARS%" >nul || exit /b 1
if not exist build\obj mkdir build\obj
cl /nologo /O2 /MT /EHsc /utf-8 /std:c++17 /W3 /Fobuild\obj\ /Febuild\route_test.exe tools\route_test.cpp || exit /b 1
echo OK: build\route_test.exe
