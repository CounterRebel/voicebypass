$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\store-preview'
$msix = Join-Path $out 'UT4VoiceClient-DevelopmentPreview-unsigned.msix'
$makeappx = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $makeappx -or -not (Test-Path -LiteralPath $msix)) { throw 'Build the preview before testing.' }
$env:TEMP = Join-Path $out 'scratch'
$env:TMP = $env:TEMP
$test = Join-Path $out ('verification-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $test
try {
	Add-Type -AssemblyName System.IO.Compression.FileSystem
	$zip = [IO.Compression.ZipFile]::OpenRead($msix)
	try {
		$expected = @('AppxManifest.xml', 'AppxBlockMap.xml', '[Content_Types].xml', 'UT4VoiceStorePreview.exe', 'Assets/StoreLogo.png', 'Assets/Square150x150Logo.png', 'Assets/Square44x44Logo.png')
		$actual = @($zip.Entries | ForEach-Object { $_.FullName })
		if ($actual.Count -ne $expected.Count -or @($actual | Where-Object { $_ -cnotin $expected }).Count -ne 0 -or @($expected | Where-Object { $_ -cnotin $actual }).Count -ne 0) { throw 'Unexpected, missing, or duplicate package contents.' }
		$reader = [IO.StreamReader]::new($zip.GetEntry('AppxManifest.xml').Open())
		try { [xml]$manifest = $reader.ReadToEnd() } finally { $reader.Dispose() }
		$id = $manifest.Package.Identity
		if ($id.Name -cne 'ClutchGames.UT4VoiceClient' -or $id.Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -or $id.ProcessorArchitecture -cne 'x64' -or $id.Version -cne '0.1.0.0' -or $manifest.Package.Properties.PublisherDisplayName -cne 'ClutchGames') { throw 'Package identity mismatch.' }
		$caps = @($manifest.SelectNodes("//*[local-name()='Capability']"))
		if ($caps.Count -ne 1 -or $caps[0].Name -cne 'runFullTrust') { throw 'Unexpected package capabilities.' }
		if ($manifest.Package.Applications.Application.Executable -cne 'UT4VoiceStorePreview.exe') { throw 'Unexpected entry point.' }
		Write-Output 'PASS: unsigned package whitelist, identity, publisher, and capabilities'
	} finally { $zip.Dispose() }
	$unpacked = Join-Path $test 'unpacked'
	& $makeappx.FullName unpack /p $msix /d $unpacked
	if ($LASTEXITCODE -ne 0) { throw 'MakeAppx package unpack failed.' }
	Write-Output 'PASS: MakeAppx unpacks package'
	$exe = Join-Path $unpacked 'UT4VoiceStorePreview.exe'
	$game = Join-Path $test 'fake-game'
	$null = New-Item -ItemType Directory -Path $game
	$sentinel = Join-Path $game 'vivoxsdk_x64.dll'
	[IO.File]::WriteAllText($sentinel, 'original-test-bytes')
	$hash = (Get-FileHash -LiteralPath $sentinel -Algorithm SHA256).Hash
	$process = Start-Process -FilePath $exe -ArgumentList '--self-test' -WorkingDirectory $game -Wait -PassThru
	if ($process.ExitCode -ne 0) { throw "Self-test failed: $($process.ExitCode)" }
	$process = Start-Process -FilePath $exe -ArgumentList '--unknown' -WorkingDirectory $game -Wait -PassThru
	if ($process.ExitCode -ne 2) { throw "Unexpected-argument test failed: $($process.ExitCode)" }
	if ((Get-FileHash -LiteralPath $sentinel -Algorithm SHA256).Hash -cne $hash -or @(Get-ChildItem -Force -LiteralPath $game).Count -ne 1) { throw 'Preview changed the fake game directory.' }
	Write-Output 'PASS: self-test and rejected argument leave disposable fake game unchanged'
} finally {
	Remove-Item -LiteralPath $test -Recurse -Force
}
