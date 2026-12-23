$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root ('build\visibility-probe-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $out 'package'
$assets = Join-Path $stage 'Assets'
$scratch = Join-Path $out 'scratch'
$null = New-Item -ItemType Directory -Path $assets, $scratch -Force
$env:TEMP = $env:TMP = $scratch
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$kit = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $kit -or -not (Test-Path $vcvars)) { throw 'Visual Studio C++ tools or Windows SDK missing.' }
$signtool = Join-Path $kit.DirectoryName 'signtool.exe'
$certs = @(Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -ceq 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -and $_.HasPrivateKey -and $_.NotBefore -lt (Get-Date) -and $_.NotAfter -gt (Get-Date) })
if ($certs.Count -ne 1) { throw 'Expected exactly one current, matching signing certificate with private key in CurrentUser\My.' }
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 probe.cpp /Fo:"{2}\probe.obj" /Fe:"{3}\VisibilityProbe.exe" /link /SUBSYSTEM:WINDOWS shell32.lib ole32.lib' -f $vcvars, $PSScriptRoot, $out, $stage
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Probe compilation failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'AppxManifest.xml') -Destination (Join-Path $stage 'AppxManifest.xml')
Add-Type -AssemblyName System.Drawing
foreach ($spec in @(@('StoreLogo.png', 50), @('Square150x150Logo.png', 150), @('Square44x44Logo.png', 44))) {
	$bitmap = [Drawing.Bitmap]::new($spec[1], $spec[1]); $graphics = [Drawing.Graphics]::FromImage($bitmap)
	try { $graphics.Clear([Drawing.Color]::FromArgb(22, 36, 54)); $bitmap.Save((Join-Path $assets $spec[0]), [Drawing.Imaging.ImageFormat]::Png) }
	finally { $graphics.Dispose(); $bitmap.Dispose() }
}
$msix = Join-Path $out 'UT4VoiceVisibilityProbe.msix'
& $kit.FullName pack /d $stage /p $msix
if ($LASTEXITCODE -ne 0) { throw 'Package creation failed.' }
& $signtool sign /fd SHA256 /sha1 $certs[0].Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw 'Signing failed.' }
[IO.File]::WriteAllBytes((Join-Path $out 'ProbeSigningCertificate.cer'), $certs[0].Export([Security.Cryptography.X509Certificates.X509ContentType]::Cert))
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Run-GuestProbe.ps1') -Destination $out
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'GUEST.md') -Destination $out
Write-Output "Built signed probe and PUBLIC certificate: $out"
