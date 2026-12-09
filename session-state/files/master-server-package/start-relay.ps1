Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$relayExe = Join-Path $scriptDir 'relay_server.exe'
$keyDir = Join-Path $env:LOCALAPPDATA 'UT4VoiceRelay'
$keyFile = Join-Path $keyDir 'relay-key.txt'
$port = 52020
$bind = '0.0.0.0'

if (-not (Test-Path -LiteralPath $keyFile)) {
	New-Item -ItemType Directory -Path $keyDir -Force | Out-Null

	$bytes = New-Object byte[] 32
	$rng = [System.Security.Cryptography.RandomNumberGenerator]::Create()
	try {
		$rng.GetBytes($bytes)
	}
	finally {
		$rng.Dispose()
	}

	$key = ([System.BitConverter]::ToString($bytes)).Replace('-', '').ToLowerInvariant()
	Set-Content -LiteralPath $keyFile -Value $key -NoNewline
	Write-Host 'Created a new secret key and saved it here:'
	Write-Host $keyFile
}

$key = (Get-Content -LiteralPath $keyFile -Raw).Trim()
if ($key -notmatch '^[0-9a-fA-F]{64}$') {
	throw "The key file is bad. It must be exactly 64 hex characters. File: $keyFile"
}

$env:VIVOX_RELAY_KEY = $key

$running = Get-Process -Name 'relay_server' -ErrorAction SilentlyContinue
if ($running) {
	Write-Host 'Relay is already running. Nothing to start.'
	Write-Host "Use the key from: $keyFile"
	return
}

if (-not (Test-Path -LiteralPath $relayExe)) {
	throw "relay_server.exe was not found in this folder: $scriptDir"
}

Write-Host 'Starting relay server...'
Write-Host "Key file: $keyFile"
Write-Host "Port: $port"
Start-Process -FilePath $relayExe -ArgumentList @($port.ToString(), $bind) -WorkingDirectory $scriptDir -NoNewWindow | Out-Null

Start-Sleep -Seconds 2

$process = Get-Process -Name 'relay_server' -ErrorAction SilentlyContinue
if ($process) {
	Write-Host 'Relay started successfully.'
	Write-Host 'Leave this window open while you play.'
	Write-Host 'If you need to stop it, press Ctrl+C in this PowerShell window or close the window.'
} else {
	Write-Host 'Relay did not start. Check the key and try again.'
}
