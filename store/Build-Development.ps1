$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\store-development'
$stage = Join-Path $out 'package'
$assets = Join-Path $stage 'Assets'
$transaction = Join-Path $stage 'transaction'
$scratch = Join-Path $out 'scratch'
$null = New-Item -ItemType Directory -Force -Path $out, $stage, $assets, $transaction, $scratch
$env:TEMP = $env:TMP = $scratch
$env:PYTHONDONTWRITEBYTECODE = '1'
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$cmake = 'C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$msbuild = 'C:\Program Files\Microsoft Visual Studio\18\Community\MSBuild\Current\Bin\MSBuild.exe'
$python = (Get-Command python -CommandType Application | Select-Object -First 1).Source
$makeappx = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $python -or -not $makeappx -or -not (Test-Path $vcvars) -or -not (Test-Path $cmake) -or -not (Test-Path $msbuild)) { throw 'Required development compiler, Python, CMake, or MakeAppx missing.' }
$allowed = @('AppxManifest.xml','Assets','transaction','UT4VoiceStore.exe','fixture_account.exe','voice_login.exe','version.dll','vivoxsdk_x64.dll','OPUS-LICENSE.txt')
$unexpected = @(Get-ChildItem -Force -LiteralPath $stage | Where-Object { $_.Name -cnotin $allowed })
if ($unexpected.Count) { throw "Unexpected staging item: $($unexpected[0].FullName)" }
foreach ($pair in @(@($assets, @('StoreLogo.png','Square150x150Logo.png','Square44x44Logo.png')), @($transaction, @('game_transaction.py','fixture_cli.py','fixture_config.py')))) {
	$unexpected = @(Get-ChildItem -Force -LiteralPath $pair[0] | Where-Object { $_.Name -cnotin $pair[1] })
	if ($unexpected.Count) { throw "Unexpected staging item: $($unexpected[0].FullName)" }
}
$sdk = Join-Path $root 'build\store-sdk'
& $cmake -S (Join-Path $root 'stub_sdk') -B $sdk -G 'Visual Studio 18 2026' -A x64 -DSTUB_REAL_AUDIO=ON -DSTUB_CONNECTOR_CREATE_SUCCESS=ON -DSTUB_LOGIN_SUCCESS=ON -DSTUB_GROUP_CREATE_SUCCESS=ON -DSTUB_SESSION_ADD_SUCCESS=ON -DSTUB_TRANSMIT_ALL_SUCCESS=ON -DSTUB_PARTICIPANT_ADDED_SUCCESS=ON -DOPUS_STATIC_RUNTIME=ON
if ($LASTEXITCODE -ne 0) { throw 'SDK configuration failed.' }
& $cmake --build $sdk --config Release --target vivoxsdk_x64 --parallel 4 -- /verbosity:quiet
if ($LASTEXITCODE -ne 0) { throw 'SDK build failed.' }
$proxyOut = Join-Path $out 'proxy'
$proxyObj = Join-Path $out 'proxyobj'
$null = New-Item -ItemType Directory -Force -Path $proxyOut, $proxyObj
& $msbuild (Join-Path $root 'voicebypass.sln') /nologo /v:quiet /p:Configuration=Release /p:Platform=x64 "/p:OutDir=$proxyOut\" "/p:IntDir=$proxyObj\"
if ($LASTEXITCODE -ne 0) { throw 'Overlay build failed.' }
$fixtureRoot = Join-Path $root 'build\store-transaction-fixtures'
$escapedExtractedFixture = (Join-Path $out 'synthetic-account-extracted').Replace('\','\\').Replace('"','\"')
$escapedPython = $python.Replace('\','\\').Replace('"','\"')
[IO.File]::WriteAllText((Join-Path $out 'store_build_config.h'), "#pragma once`n#define STORE_PYTHON L`"$escapedPython`"`n#define STORE_EXTRACTED_FIXTURE_ROOT L`"$escapedExtractedFixture`"`n", [Text.UTF8Encoding]::new($false))
$fixtureRoot = Join-Path $root 'build\store-transaction-fixtures'
$pythonPathLiteral = ($fixtureRoot | ConvertTo-Json -Compress)
[IO.File]::WriteAllText((Join-Path $transaction 'fixture_config.py'), "FIXTURE_ROOT = $pythonPathLiteral`n", [Text.UTF8Encoding]::new($false))
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 /I"{2}" store_client.cpp /Fo:"{2}\store_client.obj" /Fe:"{3}\UT4VoiceStore.exe" /link /SUBSYSTEM:WINDOWS shell32.lib user32.lib comdlg32.lib && cl /nologo /EHsc /std:c++17 /O2 /MT /utf-8 /I"{2}" fixture_account.cpp /Fo:"{2}\fixture_account.obj" /Fe:"{3}\fixture_account.exe" /link ws2_32.lib winhttp.lib crypt32.lib shell32.lib && cl /nologo /EHsc /std:c++17 /O2 /MT /utf-8 voice_login_disabled.cpp /Fo:"{2}\voice_login.obj" /Fe:"{3}\voice_login.exe"' -f $vcvars, $PSScriptRoot, $out, $stage
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Store runtime or login helper build failed.' }
Copy-Item (Join-Path $PSScriptRoot 'AppxManifest.Development.xml') (Join-Path $stage 'AppxManifest.xml') -Force
Copy-Item (Join-Path $proxyOut 'version.dll') $stage -Force
Copy-Item (Join-Path $sdk 'Release\vivoxsdk_x64.dll') $stage -Force
Copy-Item (Join-Path $sdk '_deps\opus-src\COPYING') (Join-Path $stage 'OPUS-LICENSE.txt') -Force
Copy-Item (Join-Path $PSScriptRoot 'transaction\game_transaction.py') $transaction -Force
Copy-Item (Join-Path $PSScriptRoot 'transaction\fixture_cli.py') $transaction -Force
Add-Type -AssemblyName System.Drawing
foreach ($spec in @(@('StoreLogo.png', 50), @('Square150x150Logo.png', 150), @('Square44x44Logo.png', 44))) {
	$bitmap = [Drawing.Bitmap]::new($spec[1], $spec[1]); $graphics = [Drawing.Graphics]::FromImage($bitmap)
	try {
		$graphics.Clear([Drawing.Color]::FromArgb(22, 36, 54)); $brush = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(77, 208, 225))
		try { $graphics.FillEllipse($brush, [int]($spec[1] * .25), [int]($spec[1] * .25), [int]($spec[1] * .5), [int]($spec[1] * .5)) } finally { $brush.Dispose() }
		$bitmap.Save((Join-Path $assets $spec[0]), [Drawing.Imaging.ImageFormat]::Png)
	} finally { $graphics.Dispose(); $bitmap.Dispose() }
}
$msix = Join-Path $out 'UT4VoiceClient-LocalDevelopment-unsigned.msix'
& $makeappx.FullName pack /d $stage /p $msix /o
if ($LASTEXITCODE -ne 0) { throw 'MakeAppx failed.' }
$payload = @(Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName | ForEach-Object {
    [ordered]@{ path = $_.FullName.Substring($stage.Length + 1).Replace('\','/'); sha256 = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
})
[xml]$manifest = Get-Content -LiteralPath (Join-Path $stage 'AppxManifest.xml') -Raw
$metadata = [ordered]@{ version = $manifest.Package.Identity.Version; unsignedSha256 = (Get-FileHash -LiteralPath $msix -Algorithm SHA256).Hash; payload = $payload }
[IO.File]::WriteAllText((Join-Path $out 'Guest-Hashes.json'), ($metadata | ConvertTo-Json -Depth 4), [Text.UTF8Encoding]::new($false))
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Test-PackagedFixture.ps1') -Destination (Join-Path $out 'Test-PackagedFixture.ps1') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'GUEST-SYNTHETIC.md') -Destination (Join-Path $out 'GUEST-SYNTHETIC.md') -Force
Write-Output "UNSIGNED LOCAL DEVELOPMENT ONLY: $msix"
Write-Output "Guest files: $out\Test-PackagedFixture.ps1 and Guest-Hashes.json"
