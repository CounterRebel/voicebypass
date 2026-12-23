#Requires -RunAsAdministrator
[CmdletBinding()]
param(
	[Parameter(Mandatory=$true)][ValidateSet('Ban','Unban','List')][string]$Action,
	[string]$AccountId
)
$ErrorActionPreference = 'Stop'
$data = Join-Path $env:ProgramData 'UT4VoiceServer'
$path = Join-Path $data 'voice-bans.txt'
$relayPath = Join-Path $env:ProgramFiles 'UT4VoiceServer\relay_server.exe'
if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Ban list not found: $path. Install the updated voice server first." }
$ids = @([IO.File]::ReadAllLines($path) | Where-Object { $_ -ne '' })
foreach ($id in $ids) {
	if ($id -notmatch '^[0-9a-fA-F]{32}$') { throw 'The ban list contains an invalid account ID; no changes were made.' }
}
if ($Action -eq 'List') {
	if ($ids.Count -eq 0) { Write-Host 'No accounts are banned from Convergence.' } else { $ids | Sort-Object -Unique }
	return
}
if ($AccountId -notmatch '^[0-9a-fA-F]{32}$') { throw 'AccountId must be exactly 32 hexadecimal characters from the verified relay account log.' }
$AccountId = $AccountId.ToLowerInvariant()
$ids = @($ids | ForEach-Object { $_.ToLowerInvariant() } | Where-Object { $_ -ne $AccountId })
if ($Action -eq 'Ban') { $ids += $AccountId }
$ids = @($ids | Sort-Object -Unique)
$temp = Join-Path $data ('voice-bans-' + [guid]::NewGuid().ToString('N') + '.tmp')
$backup = $temp + '.bak'
try {
	[IO.File]::WriteAllLines($temp, [string[]]$ids, [Text.Encoding]::ASCII)
	[IO.File]::Replace($temp, $path, $backup)
} finally {
	if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp -Force -ErrorAction Continue }
	if (Test-Path -LiteralPath $backup) { Remove-Item -LiteralPath $backup -Force -ErrorAction Continue }
}
Write-Host 'Convergence ban list saved. Restarting the relay disconnects the account from voice; the launcher also blocks new Convergence sessions and removes active ones on their next status check.'
Stop-ScheduledTask -TaskName 'UT4 Voice Relay'
Start-Sleep -Seconds 2
$listeners = @(Get-NetTCPConnection -LocalPort 52020 -State Listen -ErrorAction SilentlyContinue)
foreach ($listener in $listeners) {
	$process = Get-CimInstance Win32_Process -Filter "ProcessId = $($listener.OwningProcess)"
	if (-not $process -or $process.ExecutablePath -ine $relayPath) {
		throw "Port 52020 is owned by an unexpected process (PID $($listener.OwningProcess)); relay was not restarted."
	}
	Stop-Process -Id $listener.OwningProcess -Force -ErrorAction Stop
}
Start-ScheduledTask -TaskName 'UT4 Voice Relay'
$ready = $false
for ($i = 0; $i -lt 20; $i++) {
	Start-Sleep -Seconds 1
	$listeners = @(Get-NetTCPConnection -LocalPort 52020 -State Listen -ErrorAction SilentlyContinue)
	foreach ($listener in $listeners) {
		$process = Get-CimInstance Win32_Process -Filter "ProcessId = $($listener.OwningProcess)"
		if ($process -and $process.ExecutablePath -ieq $relayPath) { $ready = $true }
	}
	if ($ready) { break }
}
if (-not $ready) { throw "Relay did not restart. Check $data\relay-error.log; the ban list remains saved." }
Write-Host "$Action completed for account $AccountId. The relay is running and voice-bans.txt is the active Convergence ban authority."
