param(
	[string]$GamePath,
	[int]$WaitForProcess = 0
)

$ErrorActionPreference = 'Stop'
$PublisherThumbprint = '75124CE39DA8C5ADCA4D2A9A2BB969F418B1B661'
$PayloadFiles = @('voice_login.exe', 'version.dll', 'vivoxsdk_x64.dll', 'UT4VoiceClient-GUI-Installer.exe', 'Start-UT4Voice.ps1')
$PackageFiles = $PayloadFiles + @('client-release.json', 'client-release.p7s')

function Get-Sha256Hash([string]$Path) {
	$stream = [IO.File]::OpenRead($Path)
	try {
		$sha256 = [Security.Cryptography.SHA256]::Create()
		try { return ([BitConverter]::ToString($sha256.ComputeHash($stream))).Replace('-', '') }
		finally { $sha256.Dispose() }
	} finally { $stream.Dispose() }
}

function Read-VerifiedManifest([string]$Directory) {
	Add-Type -AssemblyName System.Security
	$content = [IO.File]::ReadAllBytes((Join-Path $Directory 'client-release.json'))
	$signature = [IO.File]::ReadAllBytes((Join-Path $Directory 'client-release.p7s'))
	$cms = New-Object Security.Cryptography.Pkcs.SignedCms -ArgumentList @(
		(New-Object Security.Cryptography.Pkcs.ContentInfo -ArgumentList (,$content)), $true)
	$cms.Decode($signature)
	$cms.CheckSignature($true)
	if ($cms.SignerInfos.Count -ne 1 -or $cms.SignerInfos[0].Certificate.Thumbprint -ne $PublisherThumbprint) {
		throw 'The update was not signed by the expected publisher.'
	}
	$manifest = [Text.Encoding]::UTF8.GetString($content) | ConvertFrom-Json
	$null = [version]$manifest.version
	foreach ($name in $PayloadFiles) {
		if ($manifest.$name -notmatch '^[A-F0-9]{64}$') { throw "Missing signed hash for $name" }
	}
	return $manifest
}

function Test-UpdatePackage([string]$Directory) {
	$manifest = Read-VerifiedManifest $Directory
	foreach ($name in $PayloadFiles) {
		if ((Get-Sha256Hash (Join-Path $Directory $name)) -ne $manifest.$name) {
			throw "Update hash mismatch: $name"
		}
	}
	return $manifest
}

function Show-UpdateRequiredPrompt([string]$Version) {
	Add-Type -AssemblyName System.Windows.Forms
	return [Windows.Forms.MessageBox]::Show(
		"A new version of the UT4 Voice Client is available (v$Version).`n`n" +
		"To keep voice chat working correctly for everyone and keep all players in sync, you need to update before using the Voice Client.`n`n" +
		"Click OK to install the update now and continue using the Voice Client.`n`n" +
		"Click Cancel to skip the update. UT4 will revert to its factory settings and a standard Unreal Tournament 4 desktop shortcut will be created. Factory UT4 also leaves behind dead Epic background processes that keep running in the background and can cause lag and poor performance. You can still play, but without the Voice Client's gameplay and voice chat improvements. If you want to use the Voice Client again later, you'll need to install it fresh.",
		'UT4 Voice Client - Update Required', 'OKCancel', 'Warning')
}

function Expand-UpdatePackage([string]$Archive, [string]$Destination) {
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	$zip = [IO.Compression.ZipFile]::OpenRead($Archive)
	try {
		if ($zip.Entries.Count -ne $PackageFiles.Count) { throw 'Unexpected update archive contents.' }
		$names = @{}
		foreach ($entry in $zip.Entries) {
			if ($entry.FullName -cnotin $PackageFiles -or $names.ContainsKey($entry.FullName) -or
				$entry.Length -le 0 -or $entry.Length -gt 64MB) {
				throw 'Unsafe or unexpected update archive entry.'
			}
			$names[$entry.FullName] = $true
		}
		$null = New-Item -ItemType Directory -Path $Destination
		foreach ($entry in $zip.Entries) {
			[IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $Destination $entry.FullName))
		}
	} finally { $zip.Dispose() }
}

function Install-LatestRelease([string]$InstalledDirectory, [string]$Executable) {
	$current = Read-VerifiedManifest $InstalledDirectory
	[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
	$headers = @{ 'User-Agent' = 'UT4VoiceClient-Updater'; 'Accept' = 'application/vnd.github+json' }
	$release = Invoke-RestMethod -Uri 'https://api.github.com/repos/CounterRebel/voicebypass-installer/releases/latest' -Headers $headers -TimeoutSec 15
	if ($release.draft -or $release.prerelease) { throw 'GitHub returned an unpublished or prerelease update.' }
	$assets = @($release.assets | Where-Object { $_.name -ceq 'UT4VoiceClient-update.zip' })
	if ($assets.Count -eq 0) { return }
	if ($assets.Count -ne 1) { throw 'The release has ambiguous update assets.' }
	$asset = $assets[0]
	$url = [uri]$asset.browser_download_url
	if ($url.Scheme -ne 'https' -or $url.Host -ne 'github.com' -or
		-not $url.AbsolutePath.StartsWith('/CounterRebel/voicebypass-installer/releases/download/', [StringComparison]::Ordinal) -or
		$asset.size -le 0 -or $asset.size -gt 100MB) {
		throw 'Unexpected update download URL or size.'
	}
	$identity = '{0}/{1}/{2}' -f $release.id, $asset.id, $asset.updated_at
	$statePath = Join-Path $InstalledDirectory 'update-state.json'
	if (Test-Path -LiteralPath $statePath) {
		$state = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
		if ($state.asset -eq $identity -and $state.version -eq $current.version) { return }
	}
	$staging = Join-Path $InstalledDirectory ('update-' + [guid]::NewGuid().ToString('N'))
	$null = New-Item -ItemType Directory -Path $staging
	try {
		$archive = Join-Path $staging 'update.zip'
		Invoke-WebRequest -UseBasicParsing -Uri $url.AbsoluteUri -OutFile $archive -TimeoutSec 120 -Headers $headers
		if ((Get-Item -LiteralPath $archive).Length -ne $asset.size) { throw 'The update download is incomplete.' }
		$package = Join-Path $staging 'package'
		Expand-UpdatePackage $archive $package
		$candidate = Test-UpdatePackage $package
		if ([version]$candidate.version -gt [version]$current.version) {
			$pending = @{ asset = $identity; version = $current.version; status = 'pending' }
			$pending | ConvertTo-Json | Set-Content -LiteralPath $statePath -Encoding UTF8
			try {
				$root = [IO.Path]::GetFullPath((Join-Path (Split-Path -Parent $Executable) '..\..\..'))
				$installer = Join-Path $package 'UT4VoiceClient-GUI-Installer.exe'
				$process = Start-Process -FilePath $installer -ArgumentList @('--update', ('"' + $root + '"')) -Verb RunAs -Wait -PassThru
				if ($process.ExitCode -eq 2) { throw 'The update installed, but voice account setup was not completed.' }
				if ($process.ExitCode -eq 3) { throw 'USER_DECLINED_UPDATE_REVERTED' }
				if ($process.ExitCode -ne 0) { throw "The update installer failed (exit $($process.ExitCode))." }
				$installed = Read-VerifiedManifest $InstalledDirectory
				if ($installed.version -ne $candidate.version) { throw 'The installed update version was not verified.' }
				$current = $installed
			} catch {
				Remove-Item -LiteralPath $statePath -ErrorAction SilentlyContinue
				throw
			}
		}
		@{ asset = $identity; version = $current.version } | ConvertTo-Json | Set-Content -LiteralPath $statePath -Encoding UTF8
	} finally {
		Remove-Item -LiteralPath $staging -Recurse -Force
	}
}

function Test-SavedVoiceAccount([string]$Directory) {
	$username = Join-Path $Directory 'username.bin'
	$password = Join-Path $Directory 'password.bin'
	return (Test-Path -LiteralPath $username -PathType Leaf) -and
		(Test-Path -LiteralPath $password -PathType Leaf) -and
		((Get-Item -LiteralPath $username).Length -gt 0) -and
		((Get-Item -LiteralPath $password).Length -gt 0)
}

function Test-UT4GameRunning {
	$names = @('UE4-Win64-Shipping', 'UnrealTournament-Win64-Shipping', 'UnrealTournament', 'UE4')
	foreach ($name in $names) {
		if (Get-Process -Name $name -ErrorAction SilentlyContinue) { return $true }
	}
	return $false
}

function Start-VoiceClient {
	Add-Type -AssemblyName System.Windows.Forms
	$directory = $PSScriptRoot
	$log = Join-Path $directory 'update.log'
	$mutex = New-Object Threading.Mutex($false, 'Local\UT4VoiceClient-Update')
	$owned = $false
	try {
		$owned = $mutex.WaitOne(0)
		if (-not $owned) { throw 'UT4 Voice Client is already starting or updating.' }
		if ($WaitForProcess -gt 0) {
			$parent = Get-Process -Id $WaitForProcess -ErrorAction SilentlyContinue
			if ($parent -and -not $parent.WaitForExit(30000)) { throw 'The previous launcher did not exit before the update.' }
		}
		if (-not (Test-Path -LiteralPath $GamePath -PathType Leaf) -or
			[IO.Path]::GetFileName($GamePath) -ne 'UE4-Win64-Shipping.exe' -or $GamePath.Contains('"')) {
			throw 'The UT4 executable path is invalid.'
		}
		if (Test-UT4GameRunning) { throw 'Close UT4 before starting or updating the voice client.' }
		try {
			Install-LatestRelease $directory $GamePath
			Add-Content -LiteralPath $log -Value ("{0:u} Update check completed." -f [datetime]::Now)
		} catch {
			if ($_.Exception.Message -eq 'USER_DECLINED_UPDATE_REVERTED') {
				$null = Start-Process -FilePath $GamePath
				return
			}
			Add-Content -LiteralPath $log -Value ("{0:u} Update failed: {1}" -f [datetime]::Now, $_.Exception.Message)
			$null = [Windows.Forms.MessageBox]::Show(
				"The Voice Client cannot start because it could not verify the latest update with the master server:`n`n$($_.Exception.Message)`n`nUT4 was not launched. Check your connection and try again.",
				'UT4 Voice Client update', 'OK', 'Error')
			return
		}
		$launcher = Join-Path $directory 'voice_login.exe'
		if (-not (Test-SavedVoiceAccount $directory)) {
			$null = [Windows.Forms.MessageBox]::Show(
				"You are not logged in to the UT4 Voice Client. Sign in with the UT4 Voice Account Setup window before using the Voice Client to play UT4. You can't use the Voice Client unless the master server can verify your account.",
				'UT4 Voice Client - Login Required', 'OK', 'Warning')
			$null = Start-Process -FilePath $launcher
			return
		}
		$null = Start-Process -FilePath $launcher -ArgumentList @('--launch-game-ready', ('"' + $GamePath + '"')) -WindowStyle Hidden
	} catch {
		Add-Content -LiteralPath $log -Value ("{0:u} Startup failed: {1}" -f [datetime]::Now, $_.Exception.Message)
		$null = [Windows.Forms.MessageBox]::Show($_.Exception.Message, 'UT4 Voice Client', 'OK', 'Error')
	} finally {
		if ($owned) { $mutex.ReleaseMutex() }
		$mutex.Dispose()
	}
}

if ($MyInvocation.InvocationName -ne '.') { Start-VoiceClient }
