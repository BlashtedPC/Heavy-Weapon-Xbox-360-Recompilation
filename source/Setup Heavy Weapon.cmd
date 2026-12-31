@echo off
powershell.exe -NoProfile -STA -ExecutionPolicy Bypass -File "%~dp0tools\Setup.ps1" -PromptForBuildTools %*
pause
