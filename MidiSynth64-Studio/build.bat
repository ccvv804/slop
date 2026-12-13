@echo off
setlocal
cd /d "%~dp0"
cmake -S . -B build-x64 -G "Visual Studio 17 2022" -A x64 || exit /b 1
cmake --build build-x64 --config Release --parallel 1 || exit /b 1
ctest --test-dir build-x64 -C Release --output-on-failure || exit /b 1
echo Built build-x64\Release\MidiSynth64Studio.exe

