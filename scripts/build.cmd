@echo off
rem Builds and tests Tsuzuku from any shell (cmd, PowerShell, Git Bash).
rem Loads the Visual Studio x64 build environment first, so it also works in
rem shells that were not started from "Developer PowerShell for VS".
rem
rem Usage: scripts\build.cmd [action] [preset] [extra arguments...]
rem   action  configure | build (default) | test | format | format-check |
rem           clang-check (builds, then checks the sources with clang-cl,
rem           syntax only: some of what macOS and Linux CI would refuse) |
rem           package (builds a release preset, then makes the Windows
rem           packages in build\<preset>\package: scripts\package-windows.ps1)
rem   preset  CMake preset (default: dev, defined in CMakeUserPresets.json)
rem   extra   passed on to "cmake --build" (build) or "ctest" (test),
rem           for example: scripts\build.cmd test dev -R Settings
rem From Git Bash: cmd //c "scripts\build.cmd test"

setlocal EnableExtensions

rem Save the repository folder first: shift also shifts %0.
set "ROOT=%~dp0.."

set "ACTION=%~1"
if "%ACTION%"=="" set "ACTION=build"
set "PRESET=%~2"
if "%PRESET%"=="" set "PRESET=dev"

set "EXTRA="
shift
shift
:collect_args
if "%~1"=="" goto args_done
set "EXTRA=%EXTRA% %1"
shift
goto collect_args
:args_done

cd /d "%ROOT%"

call :find_visual_studio || exit /b 1

rem VCPKG_ROOT is missing in shells started before it was set: read the user
rem variable. findstr, not find: Git Bash puts its Unix find first on PATH.
if not defined VCPKG_ROOT (
    for /f "tokens=2,*" %%a in ('reg query HKCU\Environment /v VCPKG_ROOT 2^>nul ^| findstr /c:"REG_"') do set "VCPKG_ROOT=%%b"
)
if not defined VCPKG_ROOT goto no_vcpkg

rem VsDevCmd runs vswhere.exe from the current folder, which fails when
rem NoDefaultCurrentDirectoryInExePath is set; put the Installer folder on PATH.
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
rem VsDevCmd also points VCPKG_ROOT at the vcpkg bundled with Visual Studio
rem (vcpkg-init.cmd); keep ours, which the vcpkg.json baseline expects.
set "TSUZUKU_VCPKG_ROOT=%VCPKG_ROOT%"
call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo >nul
if errorlevel 1 goto no_devcmd
set "VCPKG_ROOT=%TSUZUKU_VCPKG_ROOT%"

if /i "%ACTION%"=="configure" goto configure
if /i "%ACTION%"=="build" goto build
if /i "%ACTION%"=="test" goto test
if /i "%ACTION%"=="format" goto format
if /i "%ACTION%"=="format-check" goto format_check
if /i "%ACTION%"=="clang-check" goto clang_check
if /i "%ACTION%"=="package" goto package
echo error: unknown action "%ACTION%". Use configure, build, test, format, format-check, clang-check or package.
exit /b 1

:configure
cmake --preset %PRESET%
exit /b %errorlevel%

:build
call :ensure_configured || exit /b 1
cmake --build --preset %PRESET%%EXTRA%
exit /b %errorlevel%

:test
call :ensure_configured || exit /b 1
rem "||" also catches negative exit codes, which "if errorlevel 1" misses:
rem Ninja passes on the exit code of a failed command, for example -1.
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET%%EXTRA%
exit /b %errorlevel%

:format
call :find_clang_format || exit /b 1
for /r src %%f in (*.cpp *.h) do "%CLANG_FORMAT%" -i "%%f"
for /r tests %%f in (*.cpp *.h) do "%CLANG_FORMAT%" -i "%%f"
for /r tools %%f in (*.cpp *.h) do "%CLANG_FORMAT%" -i "%%f"
for /r fuzz %%f in (*.cpp *.h) do "%CLANG_FORMAT%" -i "%%f"
echo Formatted src, tests, tools and fuzz.
exit /b 0

:format_check
call :find_clang_format || exit /b 1
set "UNFORMATTED="
for /r src %%f in (*.cpp *.h) do "%CLANG_FORMAT%" --dry-run --Werror "%%f" || set "UNFORMATTED=1"
for /r tests %%f in (*.cpp *.h) do "%CLANG_FORMAT%" --dry-run --Werror "%%f" || set "UNFORMATTED=1"
for /r tools %%f in (*.cpp *.h) do "%CLANG_FORMAT%" --dry-run --Werror "%%f" || set "UNFORMATTED=1"
for /r fuzz %%f in (*.cpp *.h) do "%CLANG_FORMAT%" --dry-run --Werror "%%f" || set "UNFORMATTED=1"
if defined UNFORMATTED goto unformatted
echo All files are formatted.
exit /b 0

:clang_check
call :ensure_configured || exit /b 1
rem Built first: the checks need the headers Qt generates.
cmake --build --preset %PRESET% || exit /b 1
set "CLANG_CL=%VSINSTALL%\VC\Tools\Llvm\x64\bin\clang-cl.exe"
if not exist "%CLANG_CL%" goto no_clang_cl
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\clang-check.ps1 -BuildDir "build\%PRESET%" -ClangCl "%CLANG_CL%"
exit /b %errorlevel%

:package
call :ensure_configured || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\package-windows.ps1 -BuildDir "build\%PRESET%"
exit /b %errorlevel%

rem Sets VSINSTALL to the newest Visual Studio or Build Tools with the C++ x64
rem tools. Delayed expansion keeps the parentheses in "Program Files (x86)" from
rem breaking the for statement; the outer quotes survive cmd /c quote stripping.
:find_visual_studio
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto no_vswhere
setlocal EnableDelayedExpansion
set "FOUND="
for /f "usebackq delims=" %%i in (`""!VSWHERE!" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath"`) do set "FOUND=%%i"
endlocal & set "VSINSTALL=%FOUND%"
if not defined VSINSTALL goto no_msvc
exit /b 0

:ensure_configured
if exist "build\%PRESET%\CMakeCache.txt" exit /b 0
cmake --preset %PRESET%
exit /b %errorlevel%

:find_clang_format
set "CLANG_FORMAT=%VSINSTALL%\VC\Tools\Llvm\x64\bin\clang-format.exe"
if exist "%CLANG_FORMAT%" exit /b 0
echo error: clang-format.exe not found. Install the "C++ Clang Compiler for Windows" component with the Visual Studio Installer.
exit /b 1

:no_clang_cl
echo error: clang-cl.exe not found. Install the "C++ Clang Compiler for Windows" component with the Visual Studio Installer.
exit /b 1

:unformatted
echo error: some files are not formatted. Run: scripts\build.cmd format
exit /b 1

:no_vswhere
echo error: vswhere.exe not found. Install Build Tools for Visual Studio or Visual Studio.
exit /b 1

:no_msvc
echo error: no Visual Studio installation with the C++ x64 build tools was found.
exit /b 1

:no_vcpkg
echo error: VCPKG_ROOT is not set. See docs\BUILD.md.
exit /b 1

:no_devcmd
echo error: VsDevCmd.bat failed to set up the build environment.
exit /b 1
