@echo off
REM build-windows.bat - Build ZooGantt.fmx64 with MSVC (x64 only).
REM
REM   build-windows.bat        -> build\ZooGantt.fmx64 (64-bit, FileMaker 16+/19+)
REM
REM x64 only: the editor needs the WebView2 runtime, which does not exist for the
REM legacy 32-bit FileMaker (11-15) generation, and headless hosts return #NOGUI.
REM No external DLL (WebView2 loader is statically linked).
REM
REM This file is ASCII-only with CRLF endings on purpose: cmd.exe requires CRLF and
REM mis-parses non-ASCII (CP932) bytes in batch files. Keep it ASCII.
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "TARGET_NAME=ZooGantt"

set "VCVARS_REL=VC\Auxiliary\Build\vcvars64.bat"
set "FMWRAPPER_LIB=Libraries\win64\FMWrapper.lib"
set "FMX_HEADERS=Headers"
set "OUT_EXT=fmx64"
set "EDITOR_INC=/I third_party\webview2\include"
set "EDITOR_LIBS=third_party\webview2\x64\WebView2LoaderStatic.lib ole32.lib oleaut32.lib shell32.lib version.lib user32.lib gdi32.lib"

if not exist "%FMWRAPPER_LIB%" (echo [ERROR] %FMWRAPPER_LIB% not found & exit /b 1)
if not exist "src\gantt_bundle.h" (echo [ERROR] src\gantt_bundle.h missing. Run tools\embed_gantt.py & exit /b 1)

echo Output: build\%TARGET_NAME%.%OUT_EXT%

REM --- locate MSVC environment via vswhere ---
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo [ERROR] vswhere not found. Install Visual Studio Build Tools. & exit /b 1)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -find %VCVARS_REL%`) do set "VCVARS=%%i"
if not defined VCVARS (echo [ERROR] %VCVARS_REL% not found. & exit /b 1)
call "%VCVARS%" >nul

if not exist build mkdir build

REM classic resource (.rc): Server preflights VERSIONINFO before loading.
rc /nologo /fo build\%TARGET_NAME%.res src\ZooGantt.rc
if errorlevel 1 (echo [ERROR] resource compile failed & exit /b 1)

echo.
echo === Compiling glue + linking %TARGET_NAME%.%OUT_EXT% [x64] ===
cl /std:c++17 /utf-8 /EHsc /O2 /MT /nologo /W3 /LD ^
   /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS ^
   /I src /I %FMX_HEADERS% %EDITOR_INC% ^
   src\ZooGantt.cpp src\gantt_win.cpp ^
   /Fo:build\ /Fe:build\%TARGET_NAME%.%OUT_EXT% ^
   /link build\%TARGET_NAME%.res %FMWRAPPER_LIB% advapi32.lib %EDITOR_LIBS%
if errorlevel 1 (echo [ERROR] glue compile/link failed & exit /b 1)

echo.
echo === Exported entry point (expect FMExternCallProc) ===
dumpbin /nologo /exports build\%TARGET_NAME%.%OUT_EXT% | findstr /i "FMExternCallProc"
echo === DLL dependencies ===
dumpbin /nologo /dependents build\%TARGET_NAME%.%OUT_EXT% | findstr /i ".dll"
echo.
echo Built: build\%TARGET_NAME%.%OUT_EXT%
