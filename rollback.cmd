@echo off
fltmc >nul 2>&1 || (powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs" & exit /b)
del /f "C:\Program Files\UnrealTournament\Engine\Binaries\Win64\version.dll" 2>nul
if exist "C:\Program Files\UnrealTournament\Engine\Binaries\Win64\version.dll" (echo STILL PRESENT & pause & exit /b 1) else (echo REMOVED)
pause
