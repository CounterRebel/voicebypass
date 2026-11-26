@echo off
rem Double-click launcher for normal UT4 play sessions. Wraps
rem launch-ut4-traced.ps1 so every session gets VIVOX_STUB_TRACE=1 and the
rem relay server started automatically, without the user needing to set an
rem env var by hand. Does NOT swap or restore any DLL -- the fixed
rem vivoxsdk_x64.dll stays permanently deployed.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launch-ut4-traced.ps1"
