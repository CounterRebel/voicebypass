# Read-only probe of the retained synthetic 0.3 fixture; no install, update or cleanup.
$ErrorActionPreference = 'Stop'
$expectedHelper = '@HELPER_SHA256@'
$expectedMetadata = '81B9540E6D61AE20049D7CCDC5E358ADE5B62C7597049F9261CB868D3082348E'
$helper = Join-Path $PSScriptRoot 'external_fixture_reader.exe'
$metadataFile = Join-Path $PSScriptRoot 'Guest-Hashes.json'
try {
	if ((Get-FileHash -LiteralPath $helper -Algorithm SHA256).Hash -cne $expectedHelper) { throw 'Standalone helper SHA-256 mismatch.' }
	if ((Get-FileHash -LiteralPath $metadataFile -Algorithm SHA256).Hash -cne $expectedMetadata) { throw '0.3 package hash manifest SHA-256 mismatch.' }
	$metadata = Get-Content -LiteralPath $metadataFile -Raw | ConvertFrom-Json
	if ($metadata.version -cne '0.3.0.0' -or $metadata.unsignedSha256 -cne '26F0A03119C1157AF16E89B16BF1EC05D1B7F4430EB80CE9E2F2D13BF4873703') { throw 'Unexpected build metadata.' }
	$packages = @(Get-AppxPackage -Name 'ClutchGames.UT4VoiceClient')
	if ($packages.Count -ne 1 -or $packages[0].Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -or $packages[0].Version.ToString() -cne '0.3.0.0' -or $packages[0].Architecture.ToString() -cne 'X64') { throw 'Exact 0.3.0.0 x64 package identity not uniquely installed for this user.' }
	foreach ($item in $metadata.payload) {
		$file = Join-Path $packages[0].InstallLocation ($item.path.Replace('/','\'))
		if ((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash -cne $item.sha256) { throw "Installed package payload mismatch: $($item.path)" }
	}
	Write-Output 'PASS: standalone helper hash and exact installed 0.3 package payload hashes.'
	$profile = [Environment]::GetFolderPath('UserProfile')
	if (-not [IO.Path]::IsPathRooted($profile) -or $profile.Length -lt 4) { throw 'Cannot resolve the current Windows user profile.' }
	$fixture = Join-Path $profile 'UT4VoiceStore-Synthetic-0.3'
	& $helper $fixture
	if ($LASTEXITCODE -ne 0) { throw "Read-only synthetic DPAPI helper failed (exit $LASTEXITCODE)." }
	Write-Output "Fixture retained unchanged: $fixture"
} catch {
	Write-Error ("External DPAPI probe failed: " + $_.Exception.Message) -ErrorAction Continue
	exit 1
}
