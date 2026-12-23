@echo off
setlocal
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\Tools\VsDevCmd.bat" -arch=x64 -no_logo
rc /nologo panel.rc || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /LD panel.res UMC22Pulse.cpp user32.lib /Fe:UMC22Pulse.dll || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /DTEST UMC22Pulse.cpp user32.lib /Fe:Check.exe || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /DRESET_TEST UMC22Pulse.cpp user32.lib /Fe:ResetTest.exe || exit /b 1
ResetTest.exe || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /DQUEUE_TEST UMC22Pulse.cpp user32.lib /Fe:QueueTest.exe || exit /b 1
QueueTest.exe || exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /DMIC_TEST UMC22Pulse.cpp user32.lib /Fe:MicTest.exe || exit /b 1
MicTest.exe local list
echo Build complete. Run Test.cmd for output or MicCheck.cmd for microphone levels.







