$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1')
$script:calls = @()
$script:friends = '[{"accountId":"11111111111111111111111111111111","status":"ACCEPTED","direction":"INBOUND"},{"accountId":"22222222222222222222222222222222","status":"PENDING","direction":"OUTBOUND"}]'
$script:accounts = '[{"id":"11111111111111111111111111111111","displayName":"Alice"},{"id":"22222222222222222222222222222222","displayName":"Zo\u00eb"}]'
$script:failCleanup = $false
function Invoke-FriendsRequest([string]$Method, [string]$Path, [string]$Authorization, [string]$Body) {
 $script:calls += [pscustomobject]@{ Method = $Method; Path = $Path; Auth = $Authorization; Body = $Body }
 if ($Method -eq 'POST') { return '{"access_token":"fixture-token","account_id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}' }
 if ($Method -eq 'DELETE') { if ($script:failCleanup) { throw 'cleanup failed' }; return '' }
 if ($Path -like '/friends/*') { return $script:friends }
 if ($Path -like '/account/api/public/account?*') { return $script:accounts }
 throw 'Unexpected request.'
}
function Assert-True([bool]$Value, [string]$Message) { if (-not $Value) { throw $Message }; Write-Output "PASS: $Message" }
function Assert-Rejected([scriptblock]$Action, [string]$Message) { $failed = $false; try { $null = & $Action } catch { $failed = $true }; Assert-True $failed $Message }
Add-Type -AssemblyName System.Security
$credentialFile = Join-Path ([IO.Path]::GetTempPath()) ('voice-friends-test-' + [guid]::NewGuid().ToString('N'))
try {
 $fixture = [Text.Encoding]::UTF8.GetBytes("synthetic-$([char]0xeb)")
 $encrypted = [Security.Cryptography.ProtectedData]::Protect($fixture, $null, [Security.Cryptography.DataProtectionScope]::CurrentUser)
 [IO.File]::WriteAllBytes($credentialFile, $encrypted)
 Assert-True ((Read-FriendsCredential $credentialFile) -ceq "synthetic-$([char]0xeb)") 'synthetic DPAPI credential is decoded as UTF-8'
 [IO.File]::WriteAllText($credentialFile, 'not DPAPI')
 Assert-Rejected { Read-FriendsCredential $credentialFile } 'corrupt credential is rejected'
} finally { if (Test-Path -LiteralPath $credentialFile) { Remove-Item -LiteralPath $credentialFile -Force } }
$result = Get-VoiceFriends 'user+name' 'p&ss'
Assert-True ($result.Friends.Count -eq 2 -and $result.Friends[0].Name -ceq 'Alice' -and $result.Friends[0].Status -ceq 'Friend' -and $result.Friends[1].Name -ceq "Zo$([char]0xeb)" -and $result.Friends[1].Status -ceq 'Outgoing request') 'friends and pending relationships are decoded and displayed'
Assert-True ($calls.Count -eq 4 -and $calls[0].Body -ceq 'grant_type=password&username=user%2Bname&password=p%26ss' -and $calls[1].Path -ceq '/friends/api/public/friends/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa?includePending=true' -and $calls[2].Path -ceq '/account/api/public/account?accountId=11111111111111111111111111111111&accountId=22222222222222222222222222222222' -and $calls[3].Method -ceq 'DELETE') 'login, lookup, and temporary-session cleanup use expected requests'
$script:calls = @(); $script:friends = '[]'; $script:accounts = '[]'
$result = Get-VoiceFriends 'u' 'p'
Assert-True ($result.Friends.Count -eq 0 -and $calls.Count -eq 3 -and $calls[2].Method -ceq 'DELETE') 'empty friends list is valid and does not request names'
$script:calls = @(); $script:friends = '[{"accountId":"11111111111111111111111111111111","status":"PENDING","direction":"INBOUND"}]'; $script:accounts = '[{"id":"11111111111111111111111111111111","displayName":"Alice"}]'
$result = Get-VoiceFriends 'u' 'p'
Assert-True ($result.Friends.Count -eq 1 -and $result.Friends[0].Status -ceq 'Incoming request') 'single incoming request is displayed'
$script:friends = '[{"accountId":"not-an-id","status":"ACCEPTED","direction":"INBOUND"}]'
Assert-Rejected { Get-VoiceFriends 'u' 'p' } 'malformed friend records fail explicitly'
$script:friends = '[{"accountId":"11111111111111111111111111111111","status":"ACCEPTED","direction":"INBOUND"}]'; $script:accounts = '[]'
Assert-Rejected { Get-VoiceFriends 'u' 'p' } 'missing display name fails instead of inventing one'
$script:accounts = '[{"id":"11111111111111111111111111111111","displayName":"Alice"}]'; $script:failCleanup = $true
Assert-Rejected { Get-VoiceFriends 'u' 'p' } 'session cleanup failure is surfaced'
$script:failCleanup = $false
$script:fixtureRows = @(1..51 | ForEach-Object { [pscustomobject]@{ accountId = $_.ToString('x32'); status = 'ACCEPTED'; direction = 'INBOUND' } })
$script:friends = ConvertTo-Json -InputObject $script:fixtureRows -Compress
$script:nameCalls = 0
function Invoke-FriendsRequest([string]$Method, [string]$Path, [string]$Authorization, [string]$Body) {
 if ($Method -eq 'POST') { return '{"access_token":"fixture-token","account_id":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}' }
 if ($Method -eq 'DELETE') { return '' }
 if ($Path -like '/friends/*') { return $script:friends }
 if ($Path -like '/account/api/public/account?*') {
  $script:nameCalls++
  $query = $Path.Substring($Path.IndexOf('?') + 1)
  $entries = @($query.Split('&') | ForEach-Object { [pscustomobject]@{ id = $_.Substring(10); displayName = 'Player ' + $_.Substring(10) } })
  return ConvertTo-Json -InputObject $entries -Compress
 }
 throw 'Unexpected request.'
}
$result = Get-VoiceFriends 'u' 'p'
Assert-True ($result.Friends.Count -eq 51 -and $script:nameCalls -eq 2) 'name lookups are batched after 50 accounts'
Write-Output 'All friends tests passed; no network or credentials used.'
