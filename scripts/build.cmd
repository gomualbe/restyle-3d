@echo off
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novswhere

rem the "(x86)" in the path would end the for-in clause, so run vswhere from its own folder
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
for /f "usebackq delims=" %%i in (`.\vswhere.exe -latest -property installationPath`) do set "VSPATH=%%i"
popd
if not defined VSPATH goto :novs

call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 goto :novcvars

cd /d "%~dp0.." || exit /b 1

cmake --preset win-clang
if errorlevel 1 exit /b %errorlevel%

cmake --build --preset win-clang %*
exit /b %errorlevel%

:novswhere
echo error: vswhere.exe not found 1>&2
exit /b 1
:novs
echo error: no Visual Studio installation found 1>&2
exit /b 1
:novcvars
echo error: vcvars64.bat failed 1>&2
exit /b 1
