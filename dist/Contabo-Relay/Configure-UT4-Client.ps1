[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$port = '52020'

$relayHost = (Read-Host 'Contabo VPS public IPv4 address').Trim()
$parsedAddress = $null
if (-not [Net.IPAddress]::TryParse($relayHost, [ref]$parsedAddress) -or $parsedAddress.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork) {
	throw 'Enter a valid public IPv4 address.'
}

Write-Host 'Enter the same 64-character relay key installed on the VPS.' -ForegroundColor Cyan
$secureKey = Read-Host 'Relay key' -AsSecureString
$keyPointer = [Runtime.InteropServices.Marshal]::SecureStringToBSTR($secureKey)
try {
	$relayKey = [Runtime.InteropServices.Marshal]::PtrToStringBSTR($keyPointer).Trim()
}
finally {
	[Runtime.InteropServices.Marshal]::ZeroFreeBSTR($keyPointer)
}
if ($relayKey -notmatch '^[0-9A-Fa-f]{64}$') {
	throw 'The relay key must contain exactly 64 hexadecimal characters.'
}

$clientDirectory = Join-Path $env:LOCALAPPDATA 'UT4VoiceRelay'
$keyFile = Join-Path $clientDirectory 'relay-key.txt'
$launcherFile = Join-Path $clientDirectory 'Start-UT4-Voice-Client.cmd'
New-Item -ItemType Directory -Path $clientDirectory -Force | Out-Null
[IO.File]::WriteAllText($keyFile, $relayKey, [Text.Encoding]::ASCII)

[Environment]::SetEnvironmentVariable('VIVOX_RELAY_KEY', $relayKey, 'User')
[Environment]::SetEnvironmentVariable('VIVOX_RELAY_HOST', $relayHost, 'User')
[Environment]::SetEnvironmentVariable('VIVOX_RELAY_PORT', $port, 'User')
$relayKey = $null

$defaultGame = Join-Path $env:ProgramFiles 'UnrealTournament\Engine\Binaries\Win64\UE4-Win64-Shipping.exe'
$gameExecutable = $defaultGame
if (-not (Test-Path -LiteralPath $gameExecutable)) {
	$gameExecutable = (Read-Host 'Full path to UE4-Win64-Shipping.exe').Trim('"')
}
if (-not (Test-Path -LiteralPath $gameExecutable)) {
	throw "UT4 executable not found: $gameExecutable"
}
$gameDirectory = Split-Path -Parent $gameExecutable

$launcher = @"
@echo off
setlocal
set /p VIVOX_RELAY_KEY=<"$keyFile"
set "VIVOX_RELAY_HOST=$relayHost"
set "VIVOX_RELAY_PORT=$port"
start "" /d "$gameDirectory" "$gameExecutable" UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal
"@
[IO.File]::WriteAllText($launcherFile, $launcher, [Text.Encoding]::ASCII)

$desktop = [Environment]::GetFolderPath('Desktop')
$shortcutPath = Join-Path $desktop 'UT4 Voice Client.lnk'
$shell = New-Object -ComObject WScript.Shell
$shortcut = $shell.CreateShortcut($shortcutPath)
$shortcut.TargetPath = $env:ComSpec
$shortcut.Arguments = '/d /c ""{0}""' -f $launcherFile
$shortcut.WorkingDirectory = $gameDirectory
$shortcut.IconLocation = "$gameExecutable,0"
$shortcut.Save()

Write-Host ''
Write-Host "Configured UT4 to use $relayHost`:$port." -ForegroundColor Green
Write-Host 'Launch it from the new desktop shortcut: UT4 Voice Client'
Write-Host 'Do not use the old UT4 Voice Host shortcut with the VPS.' -ForegroundColor Yellow
