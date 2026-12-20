param(
	[Parameter(Mandatory = $true)][version]$Version,
	[string]$SignerThumbprint = '75124CE39DA8C5ADCA4D2A9A2BB969F418B1B661'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$package = Join-Path $root 'dist\UT4VoiceClient-GUI'
$build = Join-Path $root 'build'
$null = New-Item -ItemType Directory -Force -Path $build
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$signer = Get-Item -LiteralPath "Cert:\CurrentUser\My\$SignerThumbprint"
if (-not $signer.HasPrivateKey) { throw 'The publisher signing key is not available.' }
if ($SignerThumbprint -ne '75124CE39DA8C5ADCA4D2A9A2BB969F418B1B661') {
	throw 'Publisher rotation requires updating both updater trust pins first.'
}
$command = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /O2 /MT voice_login.cpp ws2_32.lib /Fo:"{2}\voice_login.obj" /Fe:"{2}\voice_login.exe" && rc /nologo /fo "{2}\client_manifest.res" voice_client_gui_installer_manifest.rc && cl /nologo /EHsc /std:c++17 /O2 /MT /DUNICODE /D_UNICODE voice_client_gui_installer.cpp "{2}\client_manifest.res" /Fo:"{2}\client_installer.obj" /Fe:"{2}\UT4VoiceClient-GUI-Installer.exe" /link /SUBSYSTEM:WINDOWS /MANIFEST:NO' -f $vcvars, $PSScriptRoot, $build
& $env:ComSpec /c $command
if ($LASTEXITCODE -ne 0) { throw 'Client build failed.' }
$signTool = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\signtool.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $signTool) { throw 'Windows SDK signtool.exe was not found.' }
foreach ($name in @('voice_login.exe', 'UT4VoiceClient-GUI-Installer.exe')) {
	& $signTool.FullName sign /sha1 $SignerThumbprint /s My /fd SHA256 (Join-Path $build $name)
	if ($LASTEXITCODE -ne 0) { throw "Could not sign $name" }
	Copy-Item -LiteralPath (Join-Path $build $name) -Destination (Join-Path $package $name) -Force
}
Copy-Item -LiteralPath (Join-Path $package 'UT4VoiceClient-GUI-Installer.exe') -Destination (Join-Path $package 'UT4VoiceClient-Uninstaller.exe') -Force
Copy-Item -LiteralPath (Join-Path $package 'UT4VoiceClient-GUI-Installer.exe') -Destination (Join-Path $package 'UT4 Community Convergence Installer.exe') -Force
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1') -Destination $package -Force
$files = @('voice_login.exe', 'version.dll', 'vivoxsdk_x64.dll', 'UT4VoiceClient-GUI-Installer.exe', 'Start-UT4Voice.ps1')
$manifest = [ordered]@{ version = $Version.ToString() }
foreach ($name in $files) { $manifest[$name] = (Get-FileHash -LiteralPath (Join-Path $package $name) -Algorithm SHA256).Hash }
$content = [Text.UTF8Encoding]::new($false).GetBytes(($manifest | ConvertTo-Json))
[IO.File]::WriteAllBytes((Join-Path $package 'client-release.json'), $content)
Add-Type -AssemblyName System.Security
$cms = New-Object Security.Cryptography.Pkcs.SignedCms -ArgumentList @(
	(New-Object Security.Cryptography.Pkcs.ContentInfo -ArgumentList (,$content)), $true)
$cmsSigner = New-Object Security.Cryptography.Pkcs.CmsSigner -ArgumentList $signer
$cmsSigner.DigestAlgorithm = New-Object Security.Cryptography.Oid('2.16.840.1.101.3.4.2.1')
$cms.ComputeSignature($cmsSigner)
[IO.File]::WriteAllBytes((Join-Path $package 'client-release.p7s'), $cms.Encode())
. (Join-Path $PSScriptRoot 'Start-UT4Voice.ps1')
$verified = Test-UpdatePackage $package
if ($verified.version -ne $Version.ToString()) { throw 'Signed package verification failed.' }
$updateFiles = @($files + @('client-release.json', 'client-release.p7s') | ForEach-Object { Join-Path $package $_ })
Compress-Archive -LiteralPath $updateFiles -DestinationPath (Join-Path $root 'dist\UT4VoiceClient-update.zip') -Force
Compress-Archive -Path (Join-Path $package '*') -DestinationPath (Join-Path $root 'dist\UT4VoiceClient-GUI.zip') -Force
Write-Output "Built and verified client $Version. Publish both ZIPs together in the installer repository release."
