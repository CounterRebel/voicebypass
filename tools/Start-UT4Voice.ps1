param(
	[string]$GamePath,
	[int]$WaitForProcess = 0,
	[switch]$ShowFriends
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

function Invoke-FriendsRequest([string]$Method, [string]$Path, [string]$Authorization, [string]$Body) {
	Add-Type -AssemblyName System.Net.Http
	$handler = New-Object Net.Http.HttpClientHandler
	$handler.AllowAutoRedirect = $false
	$client = New-Object Net.Http.HttpClient($handler)
	$client.Timeout = [TimeSpan]::FromSeconds(15)
	$request = $null; $response = $null
	try {
		$uri = 'https://master-ut4.timiimit.com' + $Path
		$request = New-Object Net.Http.HttpRequestMessage([Net.Http.HttpMethod]::new($Method), $uri)
		if (-not $request.Headers.TryAddWithoutValidation('Authorization', $Authorization)) { throw 'Could not set authentication header.' }
		if ($Method -eq 'POST') { $request.Content = New-Object Net.Http.StringContent($Body, [Text.Encoding]::UTF8, 'application/x-www-form-urlencoded') }
		try { $response = $client.SendAsync($request, [Net.Http.HttpCompletionOption]::ResponseHeadersRead).GetAwaiter().GetResult() }
		catch { throw 'Could not connect to the master server.' }
		if (-not $response.IsSuccessStatusCode) { throw "Master server returned HTTP $([int]$response.StatusCode)." }
		if ($Method -eq 'DELETE') { return '' }
		if ($response.Content.Headers.ContentLength -gt 1MB) { throw 'Master server response is too large.' }
		$stream = $response.Content.ReadAsStreamAsync().GetAwaiter().GetResult()
		$memory = New-Object IO.MemoryStream
		$cancel = New-Object Threading.CancellationTokenSource
		$cancel.CancelAfter(15000)
		try {
			$buffer = New-Object byte[] 8192
			while (($count = $stream.ReadAsync($buffer, 0, $buffer.Length, $cancel.Token).GetAwaiter().GetResult()) -gt 0) {
				if ($memory.Length + $count -gt 1MB) { throw 'Master server response is too large.' }
				$memory.Write($buffer, 0, $count)
			}
			return [Text.UTF8Encoding]::new($false, $true).GetString($memory.ToArray())
		} finally { $cancel.Dispose(); $memory.Dispose(); $stream.Dispose() }
	} finally {
		if ($response) { $response.Dispose() }
		if ($request) { $request.Dispose() }
		$client.Dispose(); $handler.Dispose()
	}
}

function Read-FriendsCredential([string]$Path) {
	Add-Type -AssemblyName System.Security
	if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw 'No saved account found. Run UT4 Voice Account Setup first.' }
	$size = (Get-Item -LiteralPath $Path).Length
	if ($size -le 0 -or $size -gt 65536) { throw 'Saved account data is invalid. Run UT4 Voice Account Setup again.' }
	$encrypted = [IO.File]::ReadAllBytes($Path)
	if ($encrypted.Length -eq 0 -or $encrypted.Length -gt 65536) { throw 'Saved account data is invalid. Run UT4 Voice Account Setup again.' }
	$plain = [Security.Cryptography.ProtectedData]::Unprotect($encrypted, $null, [Security.Cryptography.DataProtectionScope]::CurrentUser)
	try { return [Text.UTF8Encoding]::new($false, $true).GetString($plain) }
	finally { [Array]::Clear($plain, 0, $plain.Length) }
}

function Get-SavedFriendsCredential([string]$Name) {
	$local = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
	if (-not $local) { throw 'Could not locate the saved voice account.' }
	return Read-FriendsCredential (Join-Path (Join-Path $local 'UT4VoiceClient') ($Name + '.bin'))
}

function Get-VoiceFriends([string]$Username, [string]$Password) {
	$basic = 'Basic MzRhMDJjZjhmNDQxNGUyOWIxNTkyMTg3NmRhMzZmOWE6ZGFhZmJjY2M3Mzc3NDUwMzlkZmZlNTNkOTRmYzc2Y2Y='
	$body = 'grant_type=password&username=' + [uri]::EscapeDataString($Username) + '&password=' + [uri]::EscapeDataString($Password)
	$token = $null
	try {
		$login = Invoke-FriendsRequest 'POST' '/account/api/oauth/token' $basic $body | ConvertFrom-Json
		$token = [string]$login.access_token
		$account = [string]$login.account_id
		if ($token -notmatch '^[A-Za-z0-9._~-]{1,2048}$' -or $account -notmatch '^[0-9a-fA-F]{32}$') { throw 'Master server returned an invalid login response.' }
		$auth = 'Bearer ' + $token
		$json = Invoke-FriendsRequest 'GET' ('/friends/api/public/friends/' + $account + '?includePending=true') $auth ''
		if (-not $json.TrimStart().StartsWith('[')) { throw 'Master server returned an invalid friends response.' }
		$parsedFriends = ConvertFrom-Json -InputObject $json
		$friends = @($parsedFriends)
		if ($friends.Count -gt 1000) { throw 'Master server returned too many friends.' }
		$ids = @{}; $records = @()
		foreach ($friend in $friends) {
			$id = [string]$friend.accountId
			$status = [string]$friend.status
			$direction = [string]$friend.direction
			if ($id -notmatch '^[0-9a-fA-F]{32}$' -or $status -cnotin @('ACCEPTED','PENDING') -or $direction -cnotin @('INBOUND','OUTBOUND') -or $ids.ContainsKey($id)) { throw 'Master server returned an invalid friend record.' }
			$ids[$id] = $true
			$records += [pscustomobject]@{ Id = $id; Status = $status; Direction = $direction }
		}
		$names = @{}
		for ($offset = 0; $offset -lt $records.Count; $offset += 50) {
			$end = [Math]::Min($offset + 49, $records.Count - 1)
			$query = ($records[$offset..$end] | ForEach-Object { 'accountId=' + $_.Id }) -join '&'
			$json = Invoke-FriendsRequest 'GET' ('/account/api/public/account?' + $query) $auth ''
			if (-not $json.TrimStart().StartsWith('[')) { throw 'Master server returned an invalid account response.' }
			$parsedAccounts = ConvertFrom-Json -InputObject $json
			foreach ($entry in @($parsedAccounts)) {
				$id = [string]$entry.id; $name = [string]$entry.displayName
				if (-not $ids.ContainsKey($id) -or $names.ContainsKey($id) -or [string]::IsNullOrWhiteSpace($name) -or $name.Length -gt 256) { throw 'Master server returned an invalid account record.' }
				$names[$id] = $name
			}
		}
		$result = foreach ($record in $records) {
			if (-not $names.ContainsKey($record.Id)) { throw 'Master server did not return every friend display name.' }
			$state = if ($record.Status -ceq 'ACCEPTED') { 'Friend' } elseif ($record.Direction -ceq 'INBOUND') { 'Incoming request' } else { 'Outgoing request' }
			[pscustomobject]@{ Name = $names[$record.Id]; Status = $state }
		}
		return [pscustomobject]@{ Friends = @($result | Sort-Object Name); Warning = '' }
	} finally {
		if ($token -and $token -match '^[A-Za-z0-9._~-]{1,2048}$') {
			try { $null = Invoke-FriendsRequest 'DELETE' ('/account/api/oauth/sessions/kill/' + [uri]::EscapeDataString($token)) ('Bearer ' + $token) '' }
			catch { throw 'Could not close the temporary master server session; it will expire on the server.' }
		}
	}
}

function Show-VoiceFriends {
	Add-Type -AssemblyName System.Windows.Forms
	Add-Type -AssemblyName System.Drawing
	$form = New-Object Windows.Forms.Form
	$form.Text = 'UT4 Friends'; $form.ClientSize = New-Object Drawing.Size(520, 400)
	$form.StartPosition = 'CenterScreen'; $form.MinimumSize = New-Object Drawing.Size(400, 300)
	$list = New-Object Windows.Forms.ListView
	$list.View = 'Details'; $list.FullRowSelect = $true; $list.Dock = 'Fill'
	$null = $list.Columns.Add('Name', 300); $null = $list.Columns.Add('Relationship', 170)
	$bottom = New-Object Windows.Forms.Panel; $bottom.Dock = 'Bottom'; $bottom.Height = 65
	$refresh = New-Object Windows.Forms.Button; $refresh.Text = 'Refresh'; $refresh.SetBounds(10, 7, 100, 28)
	$label = New-Object Windows.Forms.Label; $label.SetBounds(10, 41, 490, 20); $label.Text = 'Online status is not available.'
	$bottom.Controls.Add($refresh); $bottom.Controls.Add($label); $form.Controls.Add($list); $form.Controls.Add($bottom)
	$load = {
		$refresh.Enabled = $false; $list.Items.Clear(); $label.Text = 'Loading friends...'; $form.Refresh()
		$username = $null; $password = $null
		try {
			$username = Get-SavedFriendsCredential 'username'; $password = Get-SavedFriendsCredential 'password'
			$data = Get-VoiceFriends $username $password
			foreach ($friend in $data.Friends) {
				$item = New-Object Windows.Forms.ListViewItem($friend.Name)
				$null = $item.SubItems.Add($friend.Status); $null = $list.Items.Add($item)
			}
			$label.Text = "$($data.Friends.Count) entries. Online status is not available."
		} catch {
			$label.Text = 'Could not load friends.'
			$null = [Windows.Forms.MessageBox]::Show($form, $_.Exception.Message, 'UT4 Friends', 'OK', 'Error')
		} finally { $username = $null; $password = $null; $refresh.Enabled = $true }
	}
	$refresh.Add_Click($load); $form.Add_Shown($load)
	try { $null = $form.ShowDialog() } finally { $form.Dispose() }
}

if ($MyInvocation.InvocationName -ne '.') {
	if ($ShowFriends) { Show-VoiceFriends } else { Start-VoiceClient }
}
