@echo off
rem trinix.cmd - runs trinix.ps1 beside it: the default execution policy
rem of Windows does not run a .ps1 directly. Arguments pass through.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0trinix.ps1" %*
exit /b %ERRORLEVEL%
