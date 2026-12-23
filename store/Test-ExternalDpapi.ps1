# Synthetic host-only fixture tests. No guest files or existing fixtures are modified.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$old = Join-Path $root 'build\store-development'
$out = Join-Path $root 'build\store-external-dpapi'
$base = Join-Path $old 'synthetic-account-extracted'
$test = Join-Path $out ('test-' + [guid]::NewGuid().ToString('N'))
if (Test-Path -LiteralPath $base) { throw 'Existing extracted account fixture: refusing to modify it.' }
if (-not (Test-Path -LiteralPath (Join-Path $out 'external_fixture_reader.exe'))) { throw 'Run Build-ExternalDpapi.ps1 first.' }
$env:TEMP = $env:TMP = $out
$null = New-Item -ItemType Directory -Path $test
$created = $false
try {
	$hashes = Get-Content -LiteralPath (Join-Path $out 'Guest-Hashes.json') -Raw | ConvertFrom-Json
	$launcher = Join-Path $old 'package\UT4VoiceStore.exe'
	foreach ($name in @('UT4VoiceStore.exe','fixture_account.exe')) {
		$reference = @($hashes.payload | Where-Object path -ceq $name)
		if ($reference.Count -ne 1 -or (Get-FileHash -LiteralPath (Join-Path $old "package\$name")).Hash -cne $reference[0].sha256) { throw 'Extracted fixture executable differs from pinned 0.3 build.' }
	}
	$escaped = $base.Replace('\','\\').Replace('"','\"')
	$header = Join-Path $test 'test_config.h'
	[IO.File]::WriteAllText($header, "#define STORE_EXTERNAL_TEST_ROOT L`"$escaped`"`n", [Text.UTF8Encoding]::new($false))
	$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
	$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 /FI"{2}" external_fixture_reader.cpp /Fo:"{3}\test_reader.obj" /Fe:"{3}\test_reader.exe" /link shell32.lib crypt32.lib' -f $vcvars, $PSScriptRoot, $header, $test
	& $env:ComSpec /c $cmd
	if ($LASTEXITCODE -ne 0) { throw 'Test reader compilation failed.' }
	$reader = Join-Path $test 'test_reader.exe'
	$production = Join-Path $out 'external_fixture_reader.exe'
	$badPath = Start-Process -FilePath $production -ArgumentList ('"' + $test + '"') -PassThru -Wait -NoNewWindow
	if ($badPath.ExitCode -eq 0) { throw 'Production helper accepted arbitrary fixture path.' }
	Copy-Item -LiteralPath (Join-Path $out 'Test-ExternalDpapiGuest.ps1'), (Join-Path $out 'Guest-Hashes.json'), $production -Destination $test
	$copy = Join-Path $test 'external_fixture_reader.exe'
	$stream = [IO.File]::Open($copy, [IO.FileMode]::Append, [IO.FileAccess]::Write, [IO.FileShare]::None)
	try { $stream.WriteByte(0) } finally { $stream.Dispose() }
	$psExe = (Get-Process -Id $PID).Path
	$guest = Start-Process -FilePath $psExe -ArgumentList @('-NoProfile','-File',('"' + (Join-Path $test 'Test-ExternalDpapiGuest.ps1') + '"')) -Wait -PassThru -NoNewWindow -RedirectStandardError (Join-Path $test 'guest-error.txt') -RedirectStandardOutput (Join-Path $test 'guest-output.txt')
	if ($guest.ExitCode -eq 0 -or [IO.File]::ReadAllText((Join-Path $test 'guest-error.txt')) -notmatch 'helper SHA-256 mismatch') { throw 'Guest verifier failed to reject modified helper.' }
	$null = New-Item -ItemType Directory -Path $base
	$created = $true
	$marker = Join-Path $base 'FIXTURE-ONLY.txt'
	[IO.File]::WriteAllText($marker, "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
	foreach ($arg in @('--fixture-account-setup', '--fixture-account-launch')) {
		$proc = Start-Process -FilePath $launcher -ArgumentList $arg -PassThru -Wait
		if ($proc.ExitCode -ne 0) { throw "Fixture launcher $arg failed: $($proc.ExitCode)" }
	}
	function Read-Fixture([string]$path, [bool]$expected) {
		$saved = $ErrorActionPreference
		try {
			$ErrorActionPreference = 'Continue'
			$output = & $reader $path 2>&1
			$success = $LASTEXITCODE -eq 0
		} finally { $ErrorActionPreference = $saved }
		if ($success -ne $expected) { throw "Unexpected reader result: $output" }
	}
	$before = @(Get-ChildItem -LiteralPath $base -File -Recurse | Sort-Object FullName | ForEach-Object { $_.FullName + ':' + (Get-FileHash -LiteralPath $_.FullName).Hash })
	Read-Fixture $base $true
	$after = @(Get-ChildItem -LiteralPath $base -File -Recurse | Sort-Object FullName | ForEach-Object { $_.FullName + ':' + (Get-FileHash -LiteralPath $_.FullName).Hash })
	if (Compare-Object $before $after) { throw 'Read-only helper modified fixture files.' }
	Read-Fixture (Join-Path $base 'store-account-fixture') $false
	[IO.File]::WriteAllText($marker, 'not a fixture')
	Read-Fixture $base $false
	[IO.File]::WriteAllText($marker, "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
	$ticket = Join-Path $base 'store-account-fixture\UT4VoiceRelay\relay-ticket.bin'
	$ticketBytes = [IO.File]::ReadAllBytes($ticket)
	[IO.File]::WriteAllText($ticket, 'not DPAPI')
	Read-Fixture $base $false
	[IO.File]::WriteAllBytes($ticket, $ticketBytes)
	$key = Join-Path $base 'store-account-fixture\UT4VoiceRelay\relay-ticket.bin.transport-key'
	$keyBytes = [IO.File]::ReadAllBytes($key)
	[IO.File]::WriteAllText($key, 'not DPAPI')
	Read-Fixture $base $false
	[IO.File]::WriteAllBytes($key, $keyBytes)
	Add-Type -AssemblyName System.Security
	$wrongKey = [Security.Cryptography.ProtectedData]::Protect([byte[]](0..31), $null, [Security.Cryptography.DataProtectionScope]::CurrentUser)
	[IO.File]::WriteAllBytes($key, $wrongKey)
	Read-Fixture $base $false
	[IO.File]::WriteAllBytes($key, $keyBytes)
	$receipt = Join-Path $base 'store-account-fixture\receipt.txt'
	[IO.File]::WriteAllText($receipt, 'invalid')
	Read-Fixture $base $false
	[IO.File]::WriteAllText($receipt, "synthetic child read DPAPI game code, ticket and key`npackage_identity=no`n", [Text.UTF8Encoding]::new($false))
	$relay = Join-Path $base 'store-account-fixture\UT4VoiceRelay'
	$moved = Join-Path $test 'relay-target'
	Move-Item -LiteralPath $relay -Destination $moved
	try {
		$null = New-Item -ItemType Junction -Path $relay -Target $moved
		Read-Fixture $base $false
	} finally {
		if (Test-Path -LiteralPath $relay) { Remove-Item -LiteralPath $relay -Force }
		Move-Item -LiteralPath $moved -Destination $relay
	}
	$sentinel = Join-Path $test 'sentinel'
	[IO.File]::WriteAllText($sentinel, 'untouched')
	Remove-Item -LiteralPath $ticket
	$null = New-Item -ItemType HardLink -Path $ticket -Target $sentinel
	Read-Fixture $base $false
	if ([IO.File]::ReadAllText($sentinel) -cne 'untouched') { throw 'Hard-linked sentinel was modified.' }
	Write-Output 'PASS: production TicketStore decrypts fixture read-only; wrong path, marker, receipt, corrupt ticket/key, wrong decrypted key, junction and hardlink rejected; guest hash gate passed.'
} finally {
	if ($created) { Remove-Item -LiteralPath $base -Recurse -Force }
	Remove-Item -LiteralPath $test -Recurse -Force
}
