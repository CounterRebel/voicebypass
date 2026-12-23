$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\store-development'
$fixtureRoot = Join-Path $root 'build\store-transaction-fixtures'
$base = Join-Path $fixtureRoot 'demo'
$accountBase = Join-Path $out 'synthetic-account-extracted'
$msix = Join-Path $out 'UT4VoiceClient-LocalDevelopment-unsigned.msix'
$env:TEMP = $env:TMP = (Join-Path $out 'scratch')
$env:PYTHONDONTWRITEBYTECODE = '1'
if (-not (Test-Path $msix)) { throw 'Build the development package first.' }
if (Test-Path -LiteralPath $base) { throw 'Existing demo fixture found; refusing to alter it.' }
if (Test-Path -LiteralPath $accountBase) { throw 'Existing synthetic account fixture found; refusing to alter it.' }
$makeappx = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$python = (Get-Command python -CommandType Application | Select-Object -First 1).Source
$test = Join-Path $out ('verification-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force -Path $fixtureRoot
$null = New-Item -ItemType Directory -Path $base, $test
$null = New-Item -ItemType Directory -Path $accountBase
$recoveryVerified = $false
try {
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	$zip = [IO.Compression.ZipFile]::OpenRead($msix)
	try {
		$expected = @('AppxManifest.xml','AppxBlockMap.xml','[Content_Types].xml','UT4VoiceStore.exe','fixture_account.exe','voice_login.exe','version.dll','vivoxsdk_x64.dll','OPUS-LICENSE.txt','Assets/StoreLogo.png','Assets/Square150x150Logo.png','Assets/Square44x44Logo.png','transaction/game_transaction.py','transaction/fixture_cli.py','transaction/fixture_config.py')
		$actual = @($zip.Entries | ForEach-Object { $_.FullName })
		if ($actual.Count -ne $expected.Count -or @($actual | Where-Object { $_ -cnotin $expected }).Count -or @($expected | Where-Object { $_ -cnotin $actual }).Count) { throw 'Package contents differ from whitelist.' }
		$reader = [IO.StreamReader]::new($zip.GetEntry('AppxManifest.xml').Open())
		try { [xml]$manifest = $reader.ReadToEnd() } finally { $reader.Dispose() }
		if ($manifest.Package.Identity.Version -cne '0.3.0.0' -or $manifest.Package.Identity.Name -cne 'ClutchGames.UT4VoiceClient' -or $manifest.Package.Identity.Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -or $manifest.Package.Properties.PublisherDisplayName -cne 'ClutchGames') { throw 'Incorrect identity.' }
		$appIds = @($manifest.Package.Applications.Application | ForEach-Object { $_.Id })
		if ($appIds.Count -ne 3 -or @('App','FixtureSetup','FixtureLaunch').Where({ $_ -cnotin $appIds }).Count) { throw 'Unexpected application activation entries.' }
		$caps = @($manifest.SelectNodes("//*[local-name()='Capability']"))
		if ($caps.Count -ne 1 -or $caps[0].Name -cne 'runFullTrust') { throw 'Unexpected capabilities.' }
		Write-Output 'PASS: package identity, payload whitelist and restricted capabilities'
	} finally { $zip.Dispose() }
	$unpack = Join-Path $test 'unpack'
	& $makeappx.FullName unpack /p $msix /d $unpack | Out-Null
	if ($LASTEXITCODE -ne 0) { throw 'Package unpack failed.' }
	$app = Join-Path $unpack 'UT4VoiceStore.exe'
	$disabledLogin = Start-Process -FilePath (Join-Path $unpack 'voice_login.exe') -Wait -PassThru -NoNewWindow
	if ($disabledLogin.ExitCode -ne 5) { throw 'Packaged login safety gate failed.' }
	Write-Output 'PASS: package unpacks; packaged legacy login remains explicitly disabled'
	$game = Join-Path $base 'game'
	$vault = Join-Path $base 'independent-vault'
	$engine = Join-Path $game 'Engine\Binaries\Win64'
	$vivox = Join-Path $game 'UnrealTournament\Plugins\NotForLicensees\Vivox\Binaries\Win64'
	$null = New-Item -ItemType Directory -Force -Path $engine, $vivox, $vault
	[IO.File]::WriteAllText((Join-Path $base 'FIXTURE-ONLY.txt'), "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
	function Invoke-Account([string]$arg, [int]$expectedExit) {
        $oldPath = $env:PATH; $oldLocal = $env:LOCALAPPDATA
        try {
            $env:PATH = ''; $env:LOCALAPPDATA = Join-Path $test 'must-not-be-used'
            $proc = Start-Process -FilePath $app -ArgumentList $arg -Wait -PassThru
            if ($proc.ExitCode -ne $expectedExit) { throw "$arg returned $($proc.ExitCode), expected $expectedExit" }
            if ((Test-Path -LiteralPath (Join-Path $env:LOCALAPPDATA 'UT4VoiceClient')) -or (Test-Path -LiteralPath (Join-Path $env:LOCALAPPDATA 'UT4VoiceRelay'))) { throw 'Synthetic helper used inherited legacy credential paths.' }
        } finally { $env:PATH = $oldPath; $env:LOCALAPPDATA = $oldLocal }
    }
    $accountData = Join-Path $accountBase 'store-account-fixture'
    [IO.File]::WriteAllText((Join-Path $accountBase 'FIXTURE-ONLY.txt'), "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
    Invoke-Account '--fixture-account-launch' 1
    [IO.File]::WriteAllText((Join-Path $accountBase 'FIXTURE-ONLY.txt'), 'invalid')
    Invoke-Account '--fixture-account-setup' 1
    if (Test-Path $accountData) { throw 'Invalid marker allowed setup.' }
    [IO.File]::WriteAllText((Join-Path $accountBase 'FIXTURE-ONLY.txt'), "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
    Invoke-Account '--fixture-account-setup' 0
    Invoke-Account '--fixture-account-setup' 1
    $accountPassword = Join-Path $accountData 'UT4VoiceClient\password.bin'
    $savedPassword = [IO.File]::ReadAllBytes($accountPassword)
    if ([Text.Encoding]::ASCII.GetString($savedPassword).Contains('fixture-password')) { throw 'Fixture password was stored as plaintext.' }
    $staleCode = Join-Path $accountData 'UT4VoiceClient\game-exchange-code.bin'
    [IO.File]::WriteAllText($staleCode, 'stale synthetic code')
    Invoke-Account '--fixture-account-launch-fail' 1
    if ((Test-Path (Join-Path $accountData 'receipt.txt')) -or [IO.File]::ReadAllText($staleCode) -cne 'stale synthetic code') { throw 'Login failure launched the child or consumed stale code.' }
    Remove-Item $staleCode
    Invoke-Account '--fixture-account-launch' 0
    if ([IO.File]::ReadAllText((Join-Path $accountData 'receipt.txt')) -cne "synthetic child read DPAPI game code, ticket and key`npackage_identity=no`n") { throw 'Child did not verify synthetic data.' }
    if (Test-Path (Join-Path $accountData 'UT4VoiceClient\game-exchange-code.bin')) { throw 'Used synthetic game code was not removed.' }
    Remove-Item (Join-Path $accountData 'receipt.txt')
    [IO.File]::WriteAllText($accountPassword, 'corrupt')
    Invoke-Account '--fixture-account-launch' 1
    if (Test-Path (Join-Path $accountData 'receipt.txt')) { throw 'Corrupt credential launched the child.' }
    [IO.File]::WriteAllBytes($accountPassword, $savedPassword)
    $sentinel = Join-Path $test 'sentinel.txt'
    [IO.File]::WriteAllText($sentinel, 'untouched')
    Remove-Item $accountPassword
    $null = New-Item -ItemType HardLink -Path $accountPassword -Target $sentinel
    Invoke-Account '--fixture-account-launch' 1
    if ([IO.File]::ReadAllText($sentinel) -cne 'untouched') { throw 'Linked file changed.' }
    Remove-Item $accountPassword
    [IO.File]::WriteAllBytes($accountPassword, $savedPassword)
    Invoke-Account '--fixture-account-launch' 0
    Write-Output 'PASS: synthetic setup, production refresh and DPAPI child launch; failure, corruption and hardlink gates'
	$original = [Text.Encoding]::ASCII.GetBytes('original vivox fixture')
	[IO.File]::WriteAllBytes((Join-Path $vivox 'vivoxsdk_x64.dll'), $original)
	$fakeGame = Join-Path $engine 'UE4-Win64-Shipping.exe'
	$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT fake_game.cpp /Fo:"{2}\fake_game.obj" /Fe:"{3}" /link /SUBSYSTEM:WINDOWS user32.lib' -f $vcvars, (Join-Path $PSScriptRoot 'transaction'), $test, $fakeGame
	& $env:ComSpec /c $cmd
	if ($LASTEXITCODE -ne 0) { throw 'Fake game build failed.' }
	$p = Start-Process -FilePath $app -ArgumentList @('--launch-unmodified', ('"' + $fakeGame + '"')) -Wait -PassThru
	if ($p.ExitCode -ne 0) { throw 'Fixture launch failed.' }
	$launchFile = Join-Path $engine 'fixture-launch.txt'
	for ($i=0; $i -lt 100 -and -not (Test-Path $launchFile); $i++) { Start-Sleep -Milliseconds 50 }
	if (-not (Test-Path $launchFile) -or [IO.File]::ReadAllText($launchFile, [Text.Encoding]::Unicode) -notmatch 'UnrealTournament -epicapp=UnrealTournamentDev -epicenv=Prod -EpicPortal') { throw 'Fake game did not receive expected launch arguments.' }
	$p = Start-Process -FilePath $app -ArgumentList @('--launch-unmodified', ('"' + (Join-Path $engine 'not-game.exe') + '"')) -Wait -PassThru
	if ($p.ExitCode -eq 0) { throw 'Invalid game path accepted.' }
	Write-Output 'PASS: extracted client launches fake game with legacy non-auth arguments and rejects invalid name'
	function Invoke-Fixture([string]$arg, [int]$expectedExit) {
		$proc = Start-Process -FilePath $app -ArgumentList $arg -Wait -PassThru
		if ($proc.ExitCode -ne $expectedExit) { throw "$arg returned $($proc.ExitCode), expected $expectedExit" }
	}
	$overlayPath = Join-Path $engine 'version.dll'; $vivoxPath = Join-Path $vivox 'vivoxsdk_x64.dll'
	Invoke-Fixture '--fixture-activate' 0
	if ((Get-FileHash $overlayPath).Hash -ne (Get-FileHash (Join-Path $unpack 'version.dll')).Hash -or (Get-FileHash $vivoxPath).Hash -ne (Get-FileHash (Join-Path $unpack 'vivoxsdk_x64.dll')).Hash) { throw 'Fixture payload mismatch.' }
	if (-not (Test-Path (Join-Path $vault 'active.json'))) { throw 'Independent recovery journal missing.' }
	Invoke-Fixture '--fixture-activate' 1
	[IO.File]::WriteAllText($vivoxPath, 'external change')
	Invoke-Fixture '--fixture-restore' 1
	if ((Get-FileHash $overlayPath).Hash -ne (Get-FileHash (Join-Path $unpack 'version.dll')).Hash -or [IO.File]::ReadAllText($vivoxPath) -cne 'external change') { throw 'Conflict was not preserved.' }
	Copy-Item (Join-Path $unpack 'vivoxsdk_x64.dll') $vivoxPath -Force
	Invoke-Fixture '--fixture-restore' 0
	if ((Test-Path $overlayPath) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($vivoxPath)) -cne [Convert]::ToBase64String($original)) { throw 'Fixture original or absence not restored.' }
	Write-Output 'PASS: client activates real DLL payloads only in fixture, detects conflict and restores original/absence'
	Invoke-Fixture '--fixture-activate' 0
	Remove-Item -LiteralPath $unpack -Recurse -Force
	& $python -I -B (Join-Path $PSScriptRoot 'transaction\fixture_cli.py') restore
	if ($LASTEXITCODE -ne 0 -or (Test-Path $overlayPath) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($vivoxPath)) -cne [Convert]::ToBase64String($original)) { throw 'Independent recovery failed after client removal.' }
	$recoveryVerified = $true
	Write-Output 'PASS: external checkout recovery restores fixture after extracted client removal'
} finally {
	if (-not $recoveryVerified) {
		Write-Warning "Fixture and recovery state retained at $base; inspect and recover before deleting it. Account fixture retained at $accountBase."
	} else {
		Remove-Item -LiteralPath $base -Recurse -Force
        Remove-Item -LiteralPath $accountBase -Recurse -Force
	}
	Remove-Item -LiteralPath $test -Recurse -Force
}
