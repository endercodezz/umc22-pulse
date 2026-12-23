@echo off
cd /d "%~dp0"
Check.exe profiles
if errorlevel 1 (echo Check failed. See above.) else (echo All buffer tests PASSED.)
pause
