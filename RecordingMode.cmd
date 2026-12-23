@echo off
setlocal
echo 1. Windows low-latency recording (exclusive with inputs at 128/256)
echo 2. Windows shared audio for simultaneous playback
echo 3. Automatic (try Behringer ASIO first)
choice /c 123 /n /m "Choose 1, 2 or 3: "
if errorlevel 4 exit /b 1
if errorlevel 3 (set "mode=0") else if errorlevel 2 (set "mode=1") else if errorlevel 1 (set "mode=2") else exit /b 1
reg add "HKCU\Software\UMC22 Pulse" /v WindowsAudio /t REG_DWORD /d %mode% /f || exit /b 1
echo Reopen FL Studio to apply.
pause
