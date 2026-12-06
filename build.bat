@echo off
rem Build on Windows with Visual Studio (C++ workload).
rem Run this from "x64 Native Tools Command Prompt for VS", in the project folder.
rem The programs are written to build\ (build\p2p_peer.exe is the peer).

where cl >nul 2>nul
if errorlevel 1 (
    echo cl.exe not found. Open "x64 Native Tools Command Prompt for VS" and run build.bat there.
    exit /b 1
)

set FLAGS=/nologo /std:c++17 /EHsc /O2 /W4 /DNOMINMAX
if not exist build\obj mkdir build\obj

echo Building the p2p library...
cl %FLAGS% /c src\common\*.cpp src\net\*.cpp src\protocol\*.cpp src\peer\*.cpp /Fobuild\obj\ || exit /b 1
lib /nologo /OUT:build\p2p.lib build\obj\*.obj || exit /b 1

echo Building p2p_peer.exe...
cl %FLAGS% src\main.cpp /Fobuild\obj\main.obj /Febuild\p2p_peer.exe build\p2p.lib ws2_32.lib || exit /b 1

echo Building tools and tests...
for %%f in (tools\*.cpp tests\*.cpp) do (
    cl %FLAGS% %%f /Fobuild\obj\%%~nf.obj /Febuild\%%~nf.exe build\p2p.lib ws2_32.lib || exit /b 1
)

echo.
echo Done. Start a peer with:  build\p2p_peer.exe 5001
