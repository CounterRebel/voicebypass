$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1')
$script:GamePath = 'C:\Fixture\UE4-Win64-Shipping.exe'
$script:launches = @()
function Test-Path { return $true }
function Test-UT4GameRunning { return $false }
function Test-SavedVoiceAccount([string]$Directory) { return $true }
function Start-Process {
	param([string]$FilePath, [string[]]$ArgumentList, [string]$WindowStyle)
	$script:launches += [pscustomobject]@{ FilePath = $FilePath; Arguments = $ArgumentList }
}
Start-VoiceClient
if ($launches.Count -ne 2 -or
	[IO.Path]::GetFileName($launches[0].FilePath) -ne 'voice_login.exe' -or
	$launches[0].Arguments[0] -ne '--launch-game-ready' -or
	$launches[0].Arguments[1] -ne ('"' + $GamePath + '"') -or
	$launches[1].Arguments -notmatch '-Overlay') {
	throw 'The voice client did not start the game helper and overlay as expected.'
}
if (Get-Command Install-LatestRelease -ErrorAction SilentlyContinue) {
	throw 'The standalone launcher still exposes an automatic updater.'
}
Write-Output 'Voice launch starts the game helper and overlay without an update check.'
