@echo off
rem build_x64.cmd - build the x64 game core (CvGameCore_Expansion2.dll) of this repository.
rem
rem   build_x64.cmd            release (default)
rem   build_x64.cmd release
rem   build_x64.cmd debug
rem   build_x64.cmd clean      delete the x64 output folders (the repository's and the scratch one)
rem
rem The compile itself is tools\x64-dll\build.py from the VP64 toolchain: clang-cl 19 + lld-link, the closed
rem libraries' stubs, MSVC /O2 for CvGame.cpp (the clang-cl -O2 int3) and the SP64 version resource. This script
rem names the paths the toolchain and the machine need, forwards the build's exit code and copies the artifacts
rem into BuildOutput\VS2022_<Configuration>x64 for the solution (build.py refuses a --out inside --src, so the build
rem itself runs in %TEMP% and only its outputs are copied here; BuildOutput/ is in .gitignore).
rem
rem Overrides (environment):
rem   VP64_TOOLCHAIN  the toolchain root that holds 64bit\tools\x64-dll\build.py   (default %TEMP%\vp64src1)
rem   VP64_STUBS      the stubs folder of the toolchain's release/debug build    (default %TEMP%\vp64build-rel|dbg\stubs)
rem   VP64_X64_TMP    the scratch build folder (default %TEMP%\mpdll-x64-<configuration>-vs)
setlocal
set "REPO=%~dp0"
set "REPO=%REPO:~0,-1%"
set "CFG=%~1"
if /i "%CFG%"=="" set "CFG=release"
if /i "%CFG%"=="clean" goto :clean
if /i "%CFG%"=="release" goto :paths
if /i "%CFG%"=="debug" goto :paths
echo build_x64.cmd: unknown configuration "%CFG%" ^(release or debug^)
exit /b 2

:paths
if "%VP64_TOOLCHAIN%"=="" set "VP64_TOOLCHAIN=%TEMP%\vp64src1"
if /i "%CFG%"=="release" (
  if "%VP64_STUBS%"=="" set "VP64_STUBS=%TEMP%\vp64build-rel\stubs"
  set "OUTDIR=%REPO%\BuildOutput\VS2022_Releasex64"
) else (
  if "%VP64_STUBS%"=="" set "VP64_STUBS=%TEMP%\vp64build-dbg\stubs"
  set "OUTDIR=%REPO%\BuildOutput\VS2022_Debugx64"
)
if "%VP64_X64_TMP%"=="" set "VP64_X64_TMP=%TEMP%\mpdll-x64-%CFG%-vs"
set "BUILD_PY=%VP64_TOOLCHAIN%\64bit\tools\x64-dll\build.py"
if not exist "%BUILD_PY%" (
  echo build_x64.cmd: no build.py at "%BUILD_PY%": set VP64_TOOLCHAIN to the 64bit toolchain root
  exit /b 2
)
if not exist "%VP64_STUBS%" (
  echo build_x64.cmd: no stubs at "%VP64_STUBS%": set VP64_STUBS to the toolchain's stubs folder
  exit /b 2
)
set "PYTHONIOENCODING=utf-8"
echo build_x64: %CFG% -- scratch %VP64_X64_TMP% -- artifacts %OUTDIR%
python "%BUILD_PY%" --config %CFG% --out "%VP64_X64_TMP%" --stubs "%VP64_STUBS%" --src "%REPO%" --unlocked
if errorlevel 1 (
  echo build_x64: FAILED
  exit /b 1
)
if not exist "%VP64_X64_TMP%\CvGameCore_Expansion2.dll" (
  echo build_x64: FAILED: the build reported OK but wrote no CvGameCore_Expansion2.dll in "%VP64_X64_TMP%"
  exit /b 1
)
if not exist "%OUTDIR%" mkdir "%OUTDIR%"
copy /y "%VP64_X64_TMP%\CvGameCore_Expansion2.dll" "%OUTDIR%\" >nul
if exist "%VP64_X64_TMP%\CvGameCore_Expansion2.pdb" copy /y "%VP64_X64_TMP%\CvGameCore_Expansion2.pdb" "%OUTDIR%\" >nul
if exist "%VP64_X64_TMP%\build-summary.json" copy /y "%VP64_X64_TMP%\build-summary.json" "%OUTDIR%\" >nul
if exist "%VP64_X64_TMP%\link.log" copy /y "%VP64_X64_TMP%\link.log" "%OUTDIR%\" >nul
echo build_x64: OK: %OUTDIR%\CvGameCore_Expansion2.dll
exit /b 0

:clean
if exist "%REPO%\BuildOutput\VS2022_Releasex64" rd /s /q "%REPO%\BuildOutput\VS2022_Releasex64"
if exist "%REPO%\BuildOutput\VS2022_Debugx64" rd /s /q "%REPO%\BuildOutput\VS2022_Debugx64"
if exist "%TEMP%\mpdll-x64-release-vs" rd /s /q "%TEMP%\mpdll-x64-release-vs"
if exist "%TEMP%\mpdll-x64-debug-vs" rd /s /q "%TEMP%\mpdll-x64-debug-vs"
echo build_x64: cleaned the x64 output folders
exit /b 0
