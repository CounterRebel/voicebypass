param([string]$Package = (Join-Path $PSScriptRoot '..\dist\UT4VoiceClient-GUI'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1')
$failures = 0
function Assert-True([bool]$Value, [string]$Message) {
	if ($Value) { Write-Host "PASS: $Message" } else { Write-Host "FAIL: $Message"; $script:failures++ }
}
function Assert-Rejected([scriptblock]$Action, [string]$Message) {
	$rejected = $false
	try { $null = & $Action } catch { $rejected = $true }
	Assert-True $rejected $Message
}
$Package = (Resolve-Path -LiteralPath $Package).Path
$current = Test-UpdatePackage $Package
Assert-True ($null -ne $current.version) 'the signed production package passes CMS and SHA-256 verification'
$temp = Join-Path ([IO.Path]::GetTempPath()) ('voice-update-test-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $temp
try {
	$modified = Join-Path $temp 'modified'
	$null = New-Item -ItemType Directory -Path $modified
	foreach ($name in $PackageFiles) { Copy-Item -LiteralPath (Join-Path $Package $name) -Destination $modified }
	Add-Content -LiteralPath (Join-Path $modified 'voice_login.exe') -Value 'tampered'
	Assert-Rejected { Test-UpdatePackage $modified } 'tampered executable is rejected'
	$manifestPath = Join-Path $modified 'client-release.json'
	Add-Content -LiteralPath $manifestPath -Value ' '
	Assert-Rejected { Read-VerifiedManifest $modified } 'tampered signed manifest is rejected'
	$pin = $PublisherThumbprint
	$PublisherThumbprint = '0000000000000000000000000000000000000000'
	Assert-Rejected { Test-UpdatePackage $Package } 'a different publisher is rejected'
	$PublisherThumbprint = $pin

	$archive = Join-Path $temp 'update.zip'
	$items = @($PackageFiles | ForEach-Object { Join-Path $Package $_ })
	Compress-Archive -LiteralPath $items -DestinationPath $archive
	$expanded = Join-Path $temp 'expanded'
	Expand-UpdatePackage $archive $expanded
	Assert-True ((Test-UpdatePackage $expanded).version -eq $current.version) 'flat release archive extracts and verifies correctly'
	$unsafe = Join-Path $temp 'unsafe.zip'
	$zip = [IO.Compression.ZipFile]::Open($unsafe, 'Create')
	try {
		foreach ($name in $PackageFiles) {
			if ($name -eq 'version.dll') { $name = '../version.dll' }
			$entry = $zip.CreateEntry($name)
			$writer = New-Object IO.StreamWriter($entry.Open())
			try { $writer.Write('data') } finally { $writer.Dispose() }
		}
	} finally { $zip.Dispose() }
	Assert-Rejected { Expand-UpdatePackage $unsafe (Join-Path $temp 'unsafe-output') } 'path traversal in a ZIP is rejected before extraction'
	Assert-True (-not (Test-Path -LiteralPath (Join-Path $temp 'version.dll'))) 'no archive entry escapes the extraction directory'

	$script:installed = Join-Path $temp 'installed'
	$null = New-Item -ItemType Directory -Path $installed
	Copy-Item -LiteralPath (Join-Path $Package 'client-release.json'), (Join-Path $Package 'client-release.p7s') -Destination $installed
	$script:realReader = ${function:Read-VerifiedManifest}
	$script:readOld = $true
	$script:downloads = 0
	$script:installs = 0
	$script:installerExit = 0
	$script:expectedInstallerMode = '--update'
	$script:fixtureArchive = $archive
	$script:release = [pscustomobject]@{
		id = 100; draft = $false; prerelease = $false
		assets = @([pscustomobject]@{
			id = 200; name = 'UT4VoiceClient-update.zip'; updated_at = '2026-12-14T23:00:00Z'
			browser_download_url = 'https://github.com/CounterRebel/voicebypass-installer/releases/download/test/UT4VoiceClient-update.zip'
			size = (Get-Item -LiteralPath $archive).Length
		})
	}
	function Read-VerifiedManifest([string]$Directory) {
		$value = & $script:realReader $Directory
		if ($Directory -eq $script:installed -and $script:readOld) { $value.version = '0.0.0.1' }
		return $value
	}
	function Invoke-RestMethod { return $script:release }
	function Invoke-WebRequest {
		param($Uri, $OutFile, $TimeoutSec, $Headers, [switch]$UseBasicParsing)
		$script:downloads++
		Copy-Item -LiteralPath $script:fixtureArchive -Destination $OutFile
	}
	function Start-Process {
		param($FilePath, $ArgumentList, $Verb, [switch]$Wait, [switch]$PassThru)
		Assert-True ($Verb -eq 'RunAs' -and $Wait -and $ArgumentList[0] -eq $script:expectedInstallerMode) "installation uses $($script:expectedInstallerMode) mode with UAC and waits for completion"
		$script:installs++
		if ($script:installerExit -eq 0 -and $script:expectedInstallerMode -eq '--update') { $script:readOld = $false }
		return [pscustomobject]@{ ExitCode = $script:installerExit }
	}
	$game = Join-Path $temp 'Game\Engine\Binaries\Win64\UE4-Win64-Shipping.exe'
	Install-LatestRelease $installed $game
	Assert-True ($downloads -eq 1 -and $installs -eq 1) 'a newer signed release is automatically downloaded and applied'
	Install-LatestRelease $installed $game
	Assert-True ($downloads -eq 1 -and $installs -eq 1) 'unchanged release does not download or request elevation again'
	$release.assets[0].updated_at = '2026-12-14T23:01:00Z'
	Install-LatestRelease $installed $game
	Assert-True ($downloads -eq 2 -and $installs -eq 1) 'same or older signed version is never installed over the current version'
	Remove-Item -LiteralPath (Join-Path $installed 'update-state.json')
	$script:readOld = $true
	$script:installerExit = 1
	Assert-Rejected { Install-LatestRelease $installed $game } 'failed installer is reported rather than accepted'
	Assert-True (-not (Test-Path -LiteralPath (Join-Path $installed 'update-state.json'))) 'failed update is not recorded as installed'

	$script:statusCheck = 0
	$script:installerExit = 0
	$script:expectedInstallerMode = '--update'
	$script:inFlightState = $null
	$script:callCount = 0
	function Start-Process {
		param($FilePath, $ArgumentList, $Verb, [switch]$Wait, [switch]$PassThru)
		Assert-True ($Verb -eq 'RunAs' -and $Wait -and $ArgumentList[0] -eq $script:expectedInstallerMode) "installation uses $($script:expectedInstallerMode) mode with UAC and waits for completion"
		$script:callCount++
		$script:inFlightState = Get-Content -LiteralPath (Join-Path $installed 'update-state.json') -Raw -ErrorAction SilentlyContinue
		if ($script:callCount -eq 1) {
			$script:statusCheck = 0
			$stateBefore = $script:inFlightState
			if ($stateBefore -and ($stateBefore | ConvertFrom-Json).status -eq 'pending') {
				$script:statusCheck = 1
			}
		}
		$script:readOld = $false
		return [pscustomobject]@{ ExitCode = 0 }
	}
	Install-LatestRelease $installed $game
	Assert-True ($script:statusCheck -eq 1) 'an in-flight update is recorded before the installer runs to suppress duplicate prompts'

	Remove-Item -LiteralPath (Join-Path $installed 'update-state.json') -ErrorAction SilentlyContinue
	$script:readOld = $true
	$script:installerExit = 3
	$script:expectedInstallerMode = '--update'
	$script:installsBeforeDecline = $script:installs
	function Start-Process {
		param($FilePath, $ArgumentList, $Verb, [switch]$Wait, [switch]$PassThru)
		Assert-True ($Verb -eq 'RunAs' -and $Wait -and $ArgumentList[0] -eq $script:expectedInstallerMode) "installation uses $($script:expectedInstallerMode) mode with UAC and waits for completion"
		$script:installs++
		$script:readOld = $false
		Remove-Item -LiteralPath (Join-Path $installed 'update-state.json') -ErrorAction SilentlyContinue
		return [pscustomobject]@{ ExitCode = 3 }
	}
	$declinedAndReverted = $false
	try { Install-LatestRelease $installed $game } catch {
		$declinedAndReverted = $_.Exception.Message -eq 'USER_DECLINED_UPDATE_REVERTED'
	}
	Assert-True $declinedAndReverted 'installer-reported decline/revert is passed to the launcher'
	Assert-True ($script:installs -eq $script:installsBeforeDecline + 1) 'decline invokes the signed package installer in update mode'
	Assert-True (-not (Test-Path -LiteralPath (Join-Path $installed 'update-state.json'))) 'a declined update is not recorded as installed'

	$release.assets[0].browser_download_url = 'https://example.invalid/untrusted.zip'
	Assert-Rejected { Install-LatestRelease $installed $game } 'download URLs outside the fixed release repository are rejected'
} finally {
	Remove-Item -LiteralPath $temp -Recurse -Force
}
if ($failures -ne 0) { throw "$failures updater regression tests failed." }
Write-Host 'All updater regression tests passed (no network or real game files used).'
