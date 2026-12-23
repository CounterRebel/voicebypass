$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$out = Join-Path $root ('build\reverse-dpapi-probe-' + [guid]::NewGuid().ToString('N'))
$stage = Join-Path $out 'package'
$assets = Join-Path $stage 'Assets'
$null = New-Item -ItemType Directory -Path $assets -Force
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$kit = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
$certs = @(Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Thumbprint -ceq '74FF5FB7F4692D2B97372E009D16E282B371E7EA' -and $_.Subject -ceq 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -and $_.HasPrivateKey -and $_.NotBefore -lt (Get-Date) -and $_.NotAfter -gt (Get-Date) })
if (-not $kit -or -not (Test-Path -LiteralPath $vcvars) -or $certs.Count -ne 1) { throw 'Required compiler, Windows SDK or exact current VM test signing certificate missing.' }
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 probe.cpp /Fo:"{2}\probe.obj" /Fe:"{3}\ReverseDpapiProbe.exe" /link /SUBSYSTEM:WINDOWS shell32.lib ole32.lib crypt32.lib' -f $vcvars, $PSScriptRoot, $out, $stage
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Probe compilation failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'AppxManifest.xml') -Destination (Join-Path $stage 'AppxManifest.xml')
Add-Type -AssemblyName System.Drawing
foreach ($spec in @(@('StoreLogo.png', 50), @('Square150x150Logo.png', 150), @('Square44x44Logo.png', 44))) {
 $bitmap = [Drawing.Bitmap]::new($spec[1], $spec[1]); $graphics = [Drawing.Graphics]::FromImage($bitmap)
 try { $graphics.Clear([Drawing.Color]::FromArgb(22, 36, 54)); $bitmap.Save((Join-Path $assets $spec[0]), [Drawing.Imaging.ImageFormat]::Png) } finally { $graphics.Dispose(); $bitmap.Dispose() }
}
$msix = Join-Path $out 'UT4VoiceReverseDpapiProbe.msix'
& $kit.FullName pack /d $stage /p $msix
if ($LASTEXITCODE -ne 0) { throw 'Probe package creation failed.' }
& (Join-Path $kit.DirectoryName 'signtool.exe') sign /fd SHA256 /sha1 $certs[0].Thumbprint $msix
if ($LASTEXITCODE -ne 0) { throw 'Probe package signing failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Run-GuestProbe.ps1') -Destination $out
[ordered]@{ package = (Get-FileHash -LiteralPath $msix -Algorithm SHA256).Hash; executable = (Get-FileHash -LiteralPath (Join-Path $stage 'ReverseDpapiProbe.exe') -Algorithm SHA256).Hash; script = (Get-FileHash -LiteralPath (Join-Path $out 'Run-GuestProbe.ps1') -Algorithm SHA256).Hash } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'Hashes.json') -Encoding UTF8
Write-Output "Built isolated signed probe: $out"
