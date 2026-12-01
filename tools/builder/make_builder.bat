@echo off
rem Rebuilds builder.exe (the release zip already includes it) into the top-level folder.
setlocal
cd /d "%~dp0" || exit /b 1
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if "%VSDIR%"=="" (echo Visual Studio C++ build tools not found & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rc /nologo /fo builder.res builder.rc || exit /b 1
cl /nologo /O2 /MT /W3 /D_CRT_SECURE_NO_WARNINGS builder.c builder.res /Fe:..\..\builder.exe /link bcrypt.lib comdlg32.lib || exit /b 1
del builder.obj builder.res
echo builder.exe OK
