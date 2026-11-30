@echo off
rem bundle-kit.cmd - 打包 64 位补丁运行时 kit（转发到 bundle-release-kit.ps1）
setlocal
set "PS=powershell"
where pwsh >nul 2>&1 && set "PS=pwsh"
"%PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0bundle-release-kit.ps1" %*
exit /b %ERRORLEVEL%
