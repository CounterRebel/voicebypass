# Exercises guest verification without signing or installing a package.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\store-development'
$work = Join-Path $out ('guest-harness-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $work
try {
	foreach ($name in @('UT4VoiceClient-LocalDevelopment-unsigned.msix','Guest-Hashes.json','Test-PackagedFixture.ps1')) {
		Copy-Item -LiteralPath (Join-Path $out $name) -Destination (Join-Path $work $name)
	}
	$unsigned = Join-Path $work 'UT4VoiceClient-LocalDevelopment-unsigned.msix'
	$fakeSigned = Join-Path $work 'fake-signed-fixture.msix'
	Copy-Item -LiteralPath $unsigned -Destination $fakeSigned
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	$zip = [IO.Compression.ZipFile]::Open($fakeSigned, [IO.Compression.ZipArchiveMode]::Update)
	try {
		$entry = $zip.CreateEntry('AppxSignature.p7x')
		$stream = $entry.Open()
		try { $stream.WriteByte(0) } finally { $stream.Dispose() }
	} finally { $zip.Dispose() }
	$hash = (Get-FileHash -LiteralPath $fakeSigned -Algorithm SHA256).Hash
	& (Join-Path $work 'Test-PackagedFixture.ps1') -SignedMsix $fakeSigned -SignedSha256 $hash -VerifyOnly
	# Substitute only the profile resolver in a disposable copy to test refusal inside the checkout.
	$testScript = Join-Path $work 'Test-PackagedFixture.ps1'
	$text = Get-Content -LiteralPath $testScript -Raw
	$original = "[Environment]::GetFolderPath('UserProfile')"
	if (-not $text.Contains($original)) { throw 'Profile resolver not found.' }
	$text = $text.Replace($original, ("'" + $work.Replace("'", "''") + "'"))
	[IO.File]::WriteAllText($testScript, $text, [Text.UTF8Encoding]::new($false))
	$base = Join-Path $work 'UT4VoiceStore-Synthetic-0.3'
	if (Test-Path -LiteralPath $base) { throw 'Existing account fixture; refusing verifier fixture test.' }
	$null = New-Item -ItemType Directory -Path $base
	try {
		$sentinel = Join-Path $base 'sentinel.txt'
		[IO.File]::WriteAllText($sentinel, 'preserve')
		$rejected = $false
		try { & (Join-Path $work 'Test-PackagedFixture.ps1') -SignedMsix $fakeSigned -SignedSha256 $hash } catch { $rejected = $_.Exception.Message -like '*Existing synthetic fixture*' }
		if (-not $rejected -or [IO.File]::ReadAllText($sentinel) -cne 'preserve') { throw 'Existing fixture not safely refused.' }
	} finally { Remove-Item -LiteralPath $base -Recurse -Force }
	$rejected = $false
	try { & (Join-Path $work 'Test-PackagedFixture.ps1') -SignedMsix $fakeSigned -SignedSha256 ('0' * 64) -VerifyOnly } catch { $rejected = $_.Exception.Message -like '*Signed package hash mismatch*' }
	if (-not $rejected) { throw 'Incorrect signed package hash was accepted.' }
	$zip = [IO.Compression.ZipFile]::Open($fakeSigned, [IO.Compression.ZipArchiveMode]::Update)
	try {
		$zip.GetEntry('fixture_account.exe').Delete()
		$entry = $zip.CreateEntry('fixture_account.exe'); $stream = $entry.Open()
		try { $stream.WriteByte(1) } finally { $stream.Dispose() }
	} finally { $zip.Dispose() }
	$rejected = $false
	try { & (Join-Path $work 'Test-PackagedFixture.ps1') -SignedMsix $fakeSigned -SignedSha256 (Get-FileHash -LiteralPath $fakeSigned -Algorithm SHA256).Hash -VerifyOnly } catch { $rejected = $_.Exception.Message -like '*Signed package payload mismatch*' }
	if (-not $rejected) { throw 'Changed executable payload was accepted.' }
	$stream = [IO.File]::Open($unsigned, [IO.FileMode]::Append, [IO.FileAccess]::Write, [IO.FileShare]::None)
	try { $stream.WriteByte(0) } finally { $stream.Dispose() }
	$rejected = $false
	try { & (Join-Path $work 'Test-PackagedFixture.ps1') -SignedMsix $fakeSigned -SignedSha256 (Get-FileHash -LiteralPath $fakeSigned -Algorithm SHA256).Hash -VerifyOnly } catch { $rejected = $_.Exception.Message -like '*Unsigned build package hash mismatch*' }
	if (-not $rejected) { throw 'Changed unsigned package was accepted.' }
	Write-Output 'PASS: guest verifier rejects existing fixtures and altered unsigned, signed or executable hashes (fake signature only).'
} finally { Remove-Item -LiteralPath $work -Recurse -Force }
