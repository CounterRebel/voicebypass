@echo off
setlocal
set R=C:\Users\habib\voicebypass
set G=C:\Program Files\UnrealTournament\Engine\Binaries\Win64
set L=%USERPROFILE%\Documents\UnrealTournament\Saved\Logs\VoiceBypass.probe.log
fltmc >nul 2>&1 || (powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs" & exit /b)
tasklist /fi "imagename eq UE4-Win64-Shipping.exe" 2>nul | find /i "UE4-Win64-Shipping.exe" >nul
if not errorlevel 1 (echo GAME RUNNING - close it & pause & exit /b 1)
cd /d "%R%"
del /f /q build\version.dll 2>nul
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (echo VCVARS FAILED & pause & exit /b 1)
cl /nologo /LD /O2 /EHsc /std:c++17 /D_WIN32_WINNT=0x0601 /D_CRT_SECURE_NO_WARNINGS /I third_party\MinHook\include /I third_party\MinHook\src src\core.cpp src\hooks.cpp src\proxy.cpp third_party\MinHook\src\hook.c third_party\MinHook\src\buffer.c third_party\MinHook\src\trampoline.c third_party\MinHook\src\hde\hde64.c /link /DEF:version.def /OUT:build\version.dll
if errorlevel 1 (echo. & echo BUILD FAILED - paste above & pause & exit /b 1)
if not exist build\version.dll (echo NO OUTPUT & pause & exit /b 1)
echo BUILD OK
copy /y build\version.dll "%G%\version.dll" >nul
if errorlevel 1 (echo DEPLOY FAILED & pause & exit /b 1)
fc /b build\version.dll "%G%\version.dll" >nul
if errorlevel 1 (echo MISMATCH & pause & exit /b 1)
echo DEPLOYED + VERIFIED
if exist "%L%" move /y "%L%" "%L%.prev" >nul 2>&1
type nul > "%L%"
echo.
echo LAUNCHING - Ctrl+C the tail once onConnectFailed appears
echo.
start "" /d "%G%" UE4-Win64-Shipping.exe "C:\Program Files\UnrealTournament\UnrealTournament\UnrealTournament.uproject" 34.174.27.240:8000 -log -nosplash
timeout /t 4 >nul
powershell -NoProfile -Command "Get-Content -LiteralPath '%L%' -Tail 400 -Wait"

