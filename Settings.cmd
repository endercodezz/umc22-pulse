@echo off
cd /d "%~dp0"
Check.exe panel
if errorlevel 1 pause
