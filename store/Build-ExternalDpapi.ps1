# Build independently of the already-installed 0.3 MSIX; never rebuild or replace it.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$old = Join-Path $root 'build\store-development'
$out = Join-Path $root 'build\store-external-dpapi'
$expectedMetadata = '81B9540E6D61AE20049D7CCDC5E358ADE5B62C7597049F9261CB868D3082348E'
$sourceMetadata = Join-Path $old 'Guest-Hashes.json'
if ((Get-FileHash -LiteralPath $sourceMetadata -Algorithm SHA256).Hash -cne $expectedMetadata) { throw 'Original verified 0.3 package metadata is unavailable or changed; refusing to build a misleading guest bundle.' }
$null = New-Item -ItemType Directory -Force -Path $out
$env:TEMP = $env:TMP = $out
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw 'VS 18 Community compiler environment missing.' }
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 external_fixture_reader.cpp /Fo:"{2}\external_fixture_reader.obj" /Fe:"{2}\external_fixture_reader.exe" /link shell32.lib crypt32.lib' -f $vcvars, $PSScriptRoot, $out
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Standalone reader compilation failed.' }
$hash = (Get-FileHash -LiteralPath (Join-Path $out 'external_fixture_reader.exe') -Algorithm SHA256).Hash
$guestScript = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Test-ExternalDpapiGuest.ps1') -Raw).Replace('@HELPER_SHA256@', $hash)
[IO.File]::WriteAllText((Join-Path $out 'Test-ExternalDpapiGuest.ps1'), $guestScript, [Text.UTF8Encoding]::new($false))
Copy-Item -LiteralPath $sourceMetadata -Destination (Join-Path $out 'Guest-Hashes.json') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'GUEST-EXTERNAL-DPAPI.md') -Destination (Join-Path $out 'GUEST-EXTERNAL-DPAPI.md') -Force
Write-Output "Built read-only helper: $out\external_fixture_reader.exe"
Write-Output "Helper SHA-256: $hash"
