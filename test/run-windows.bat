@echo off
rem Runs the control tests with Visual Studio Build Tools 2022. GitHub runs them with g++.
setlocal
rem Some PATH entries break vcvars64.bat, so use a minimal PATH for this script only.
set "PATH=%SystemRoot%\System32;%SystemRoot%"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cd /d "%~dp0"
cl /nologo /EHsc /W4 test_control.cpp /Fe:test_control.exe && "%~dp0test_control.exe"
