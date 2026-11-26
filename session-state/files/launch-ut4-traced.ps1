# Always-on wrapper for normal UT4 play sessions.
#
# This does NOT swap/restore the Vivox DLL like the guarded test scripts in
# this folder do -- the fixed stub_sdk\build-audio\vivoxsdk_x64.dll is meant
# to stay permanently deployed for real play. This script only:
#   1. Makes sure relay_server.exe (the real-audio side channel) is running,
#      starting it if it is not already.
#   2. Rotates any previous vivox_stub_trace.log out of the way so this
#      session's trace starts clean and is never silently overwritten or
#      confused with an older run.
#   3. Sets VIVOX_STUB_TRACE=1 for the child process only (not persisted to
#      the user/machine environment) and launches UE4-Win64-Shipping.exe with
#      the same target/arguments/working directory the normal Desktop
#      shortcut already used (Epic Portal launch, not a raw .uproject launch,
#      so this matches how the game is actually started day to day).
#
# Safe to double-click repeatedly: starting the game while it is already
# running is simply refused by Windows/Epic as normal, and relay_server.exe
# is only started if not already running.

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$exe = 'C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Win64-Shipping.exe'
$workingDir = 'C:\Program Files\UnrealTournament\Engine\Binaries\Win64'
$gameArgs = @('UnrealTournament', '-epicapp=UnrealTournamentDev', '-epicenv=Prod', '-EpicPortal')
$relayExe = 'C:\Users\habib\voicebypass\relay\relay_server.exe'
$relayPort = 52020
$traceLog = Join-Path $env:TEMP 'vivox_stub_trace.log'
$traceArchiveDir = 'C:\Users\habib\voicebypass\session-state\files'
$keyDir = Join-Path $env:LOCALAPPDATA 'UT4VoiceRelay'
$keyFile = Join-Path $keyDir 'relay-key.txt'

# Create one local 256-bit key and reuse it for both the relay and game.
# Remote clients must be given this same key through a private channel.
if (-not (Test-Path -LiteralPath $keyFile)) {
	New-Item -ItemType Directory -Path $keyDir -Force | Out-Null
	$keyBytes = New-Object byte[] 32
	$generator = [System.Security.Cryptography.RandomNumberGenerator]::Create()
	try { $generator.GetBytes($keyBytes) } finally { $generator.Dispose() }
	$keyText = ([System.BitConverter]::ToString($keyBytes)).Replace('-', '').ToLowerInvariant()
	Set-Content -LiteralPath $keyFile -Value $keyText -NoNewline
}
$relayKey = (Get-Content -LiteralPath $keyFile -Raw).Trim()
if ($relayKey -notmatch '^[0-9a-fA-F]{64}$') {
	throw "Invalid relay key in $keyFile. Expected exactly 64 hexadecimal characters."
}
$env:VIVOX_RELAY_KEY = $relayKey

# 1. Always restart the relay server fresh. A long-running relay_server.exe
#    was found (2026-11-25) to silently stop acknowledging new channel joins
#    after accumulating state across multiple play sessions -- WASAPI
#    capture/render/encoder all initialized fine and the TCP connect even
#    succeeded, but the join handshake never got a reply, so the audio
#    bridge silently stayed inactive (no icon, no PTT/open-mic audio, no
#    trace of the failure since AudioBridge::fail() only logs, never
#    surfaces as an SDK error). A freshly started instance replied
#    correctly and instantly. Restarting it on every launch is cheap
#    (loopback-only, no persistent state worth keeping) and removes this
#    entire failure class.
$relayRunning = Get-Process -Name 'relay_server' -ErrorAction SilentlyContinue
if ($relayRunning) {
	Write-Host "Stopping existing relay_server.exe (PID $($relayRunning.Id)) to start fresh ..."
	Stop-Process -Id $relayRunning.Id -Force
	Start-Sleep -Milliseconds 500
}
if (-not (Test-Path -LiteralPath $relayExe)) {
	Write-Warning "relay_server.exe not found at $relayExe -- real-audio voice will stay silently inactive this session (see relay\README.txt)."
} else {
	Write-Host "Starting encrypted relay_server.exe on port $relayPort ..."
	Start-Process -FilePath $relayExe -ArgumentList "$relayPort" -WindowStyle Minimized | Out-Null
	Start-Sleep -Seconds 1
}

# 2. Rotate any previous trace log so it is never overwritten silently.
if (Test-Path -LiteralPath $traceLog) {
	$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
	$archived = Join-Path $traceArchiveDir "vivox_stub_trace-session-$stamp.log"
	Move-Item -LiteralPath $traceLog -Destination $archived -Force
	Write-Host "Archived previous trace log to $archived"
}

# 3. Launch the game with tracing enabled for this process only.
$env:VIVOX_STUB_TRACE = '1'
Write-Host "Launching UT4 with VIVOX_STUB_TRACE=1 ..."
Start-Process -FilePath $exe -WorkingDirectory $workingDir -ArgumentList $gameArgs | Out-Null
Write-Host "Launched. Trace log (once the game starts issuing Vivox requests): $traceLog"
