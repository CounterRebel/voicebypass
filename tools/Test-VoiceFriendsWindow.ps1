$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1')
Add-Type -AssemblyName System.Windows.Forms
function Get-SavedFriendsCredential([string]$Name) { return 'synthetic' }
function Get-VoiceFriends([string]$Username, [string]$Password) {
 return [pscustomobject]@{ Friends = @([pscustomobject]@{ Name = 'Alice'; Status = 'Friend' }, [pscustomobject]@{ Name = 'Bob'; Status = 'Incoming request' }) }
}
$script:observed = $false
$script:failure = $null
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 200
$timer.Add_Tick({
 $window = @([Windows.Forms.Application]::OpenForms | Where-Object { $_.Text -eq 'UT4 Friends' }) | Select-Object -First 1
 if (-not $window) { return }
 try {
  $list = @($window.Controls | Where-Object { $_ -is [Windows.Forms.ListView] }) | Select-Object -First 1
  $panel = @($window.Controls | Where-Object { $_ -is [Windows.Forms.Panel] }) | Select-Object -First 1
  $label = @($panel.Controls | Where-Object { $_ -is [Windows.Forms.Label] }) | Select-Object -First 1
  if (-not $list -or $list.Items.Count -ne 2 -or $list.Items[0].Text -cne 'Alice' -or $list.Items[1].SubItems[1].Text -cne 'Incoming request' -or $label.Text -notmatch 'Online status is not available') { throw 'Friends window contents are incorrect.' }
  $script:observed = $true
 } catch { $script:failure = $_.Exception.Message }
 finally { $timer.Stop(); $window.Close() }
})
$timer.Start()
try { Show-VoiceFriends } finally { $timer.Stop(); $timer.Dispose() }
if (-not $observed) { throw "Friends window test failed: $failure" }
Write-Output 'PASS: standalone friends window displays synthetic names, relationships and unavailable online status.'
