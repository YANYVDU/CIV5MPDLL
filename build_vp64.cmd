@echo off
rem build_vp64.cmd - one command for the 64-bit SP toolchain:
rem   1) the closed-library stubs (first run only; rebuilt from deps/ into BuildTemp\vp64build-rel)
rem   2) server.exe (64-bit host, x64 DLL in-process)
rem   3) the 32-bit proxy (CvGameCore_Expansion2.dll)
rem   4) shell_composite.dll
rem   5) the 64-bit game core (build_x64.cmd)
rem
rem Requires: VS2022 with MSVC and CMake/Ninja, Windows SDK 6.0A (mt.exe),
rem           LLVM clang-cl 19, Python 3.12, and the Steam game (DX11) for release/pack.
rem Everything it reads is in this checkout: 64bit\, exe-tables\, deps\.
setlocal
set "PYTHONIOENCODING=utf-8"
set "REPO=%~dp0"
set "C5_EXE_TABLES=%REPO%exe-tables"
set "DEPS=%REPO%BuildTemp\vp64build-rel"
set "DEPS_TGZ=%REPO%deps\vp64build-rel.tar.gz"
set "DLLSRC=%REPO%vp64\dll-src"
set "SRV=%REPO%BuildTemp\vp64server"
set "PRX=%REPO%BuildTemp\vp64proxy"
set "SHELL=%REPO%BuildTemp\vp64shell"
set "JOBS=%NUMBER_OF_PROCESSORS%"

rem ---- toolchain paths (change these two on a machine that differs) ----
set "LLVM_BIN=D:\Tools\LLVM\bin"
set "VS_CMAKE=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
if exist "%LLVM_BIN%\clang-cl.exe" set "PATH=%LLVM_BIN%;%PATH%"
if exist "%VS_CMAKE%\cmake.exe" set "PATH=%VS_CMAKE%;%PATH%"

echo [build_vp64] repo: %REPO%
echo [build_vp64] exe tables: %C5_EXE_TABLES%

if not exist "%C5_EXE_TABLES%\26577625\table.json" goto :no_tables
if exist "%DEPS%\stubs" goto :deps_ready
if exist "%DEPS_TGZ%" goto :untar_deps
if defined VP64_DEPS goto :use_env_deps
echo [build_vp64] deps missing: put vp64build-rel.tar.gz into deps\, or set VP64_DEPS to an unzipped vp64build-rel
goto :fail

:untar_deps
echo [build_vp64] deps: extracting %DEPS_TGZ% ...
if exist "%DEPS%" rmdir /s /q "%DEPS%"
if not exist "%REPO%BuildTemp" mkdir "%REPO%BuildTemp"
tar -xzf "%DEPS_TGZ%" -C "%REPO%BuildTemp"
if errorlevel 1 goto :fail
goto :deps_ready

:use_env_deps
set "DEPS=%VP64_DEPS%"
:deps_ready

:deps_ready
echo [build_vp64] server.exe...
python 64bit\server\build_server.py --src "%DLLSRC%" --out "%SRV%" --config release --offline --unlocked --deps "%DEPS%" --no-proxy
if errorlevel 1 goto :fail

echo [build_vp64] 32-bit proxy...
python 64bit\proxy\build_proxy.py --src "%DLLSRC%" --gen "%SRV%\gen" --out "%PRX%" --config release --unlocked --jobs %JOBS% --no-purity-test
if errorlevel 1 goto :fail

echo [build_vp64] shell_composite...
set "C5_SHELL_BUILD=%SHELL%"
pushd 64bit\shell
call build.cmd
if errorlevel 1 goto :fail_shell
popd

echo [build_vp64] 64-bit game core...
set "VP64_TOOLCHAIN=%REPO:~0,-1%"
set "VP64_STUBS=%DEPS%\stubs"
call build_x64.cmd release
if errorlevel 1 goto :fail

echo.
echo [build_vp64] done. Artifacts:
echo   x64 game core : BuildOutput\VS2022_Releasex64\CvGameCore_Expansion2.dll
echo   server        : %SRV%\bin
echo   proxy         : %PRX%\bin
echo   shell         : %SHELL%\bin
exit /b 0

:fail_shell
popd
goto :fail

:no_tables
echo [build_vp64] FAILED: exe-tables\26577625\table.json is missing
exit /b 1

:fail
echo [build_vp64] FAILED
exit /b 1

