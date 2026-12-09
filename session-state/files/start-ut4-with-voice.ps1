param([switch]$RelayOnly)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$gameExe = 'C:\Program Files\UnrealTournament\Engine\Binaries\Win64\UE4-Win64-Shipping.exe'
$gameDir = Split-Path -Parent $gameExe
$relayExe = 'C:\Users\habib\voicebypass\relay\relay_server.exe'
$keyDir = Join-Path $env:LOCALAPPDATA 'UT4VoiceRelay'
$keyFile = Join-Path $keyDir 'relay-key.txt'
$port = 52020

if (-not (Test-Path -LiteralPath $relayExe -PathType Leaf)) {
	throw "Relay executable not found: $relayExe"
}
if (-not $RelayOnly -and -not (Test-Path -LiteralPath $gameExe -PathType Leaf)) {
	throw "Game executable not found: $gameExe"
}
if (-not $RelayOnly -and (Get-Process -Name 'UE4-Win64-Shipping' -ErrorAction SilentlyContinue)) {
	throw 'UT4 is already running. Close it before starting UT4 with voice.'
}

if (-not (Test-Path -LiteralPath $keyFile -PathType Leaf)) {
	New-Item -ItemType Directory -Path $keyDir -Force | Out-Null
	$bytes = New-Object byte[] 32
	$rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
	try { $rng.GetBytes($bytes) } finally { $rng.Dispose() }
	$key = ([System.BitConverter]::ToString($bytes)).Replace('-', '').ToLowerInvariant()
	Set-Content -LiteralPath $keyFile -Value $key -NoNewline
}
$key = (Get-Content -LiteralPath $keyFile -Raw).Trim()
if ($key -notmatch '^[0-9a-fA-F]{64}$') {
	throw "Invalid relay key in $keyFile. Expected 64 hexadecimal characters."
}

$existing = @(Get-NetTCPConnection -LocalPort $port -State Listen -ErrorAction SilentlyContinue)
if ($existing.Count -gt 0) {
	throw "Port $port is already in use. Close the existing relay or resolve the port conflict, then try again."
}

$env:VIVOX_RELAY_KEY = $key
$env:VIVOX_RELAY_HOST = '127.0.0.1'
$env:VIVOX_RELAY_PORT = $port.ToString()
Write-Host "Starting the local voice relay on port $port..."
$relay = Start-Process -FilePath $relayExe -ArgumentList @($port.ToString(), '127.0.0.1') -WorkingDirectory (Split-Path -Parent $relayExe) -WindowStyle Minimized -PassThru
$ready = $false
for ($i = 0; $i -lt 30; $i++) {
	Start-Sleep -Milliseconds 200
	$relay.Refresh()
	if ($relay.HasExited) {
		throw "The voice relay exited with code $($relay.ExitCode). Check port $port and the relay key, then try again."
	}
	if (Get-NetTCPConnection -LocalAddress '127.0.0.1' -LocalPort $port -State Listen -ErrorAction SilentlyContinue | Where-Object { $_.OwningProcess -eq $relay.Id }) {
		$ready = $true
		break
	}
}
if (-not $ready) {
	throw "The voice relay did not open port $port. Check its window for errors."
}
Write-Host 'The local voice relay is running.'

if (-not $RelayOnly) {
	try {
		Write-Host 'Starting Unreal Tournament. Keep this window open while you play.'
		$game = Start-Process -FilePath $gameExe -WorkingDirectory $gameDir -ArgumentList @('UnrealTournament', '-epicapp=UnrealTournamentDev', '-epicenv=Prod', '-EpicPortal') -PassThru
		$game.WaitForExit()
	} finally {
		$relay.Refresh()
		if (-not $relay.HasExited) {
			Stop-Process -Id $relay.Id
		}
	}
	Write-Host 'The game closed and the local voice relay stopped.'
}
