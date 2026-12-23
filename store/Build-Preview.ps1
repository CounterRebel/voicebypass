$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\store-preview'
$stage = Join-Path $out 'package'
$assets = Join-Path $stage 'Assets'
$scratch = Join-Path $out 'scratch'
$null = New-Item -ItemType Directory -Force -Path $out, $stage, $assets, $scratch
$env:TEMP = $scratch
$env:TMP = $scratch
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw 'Visual Studio x64 C++ build tools not found; update vcvars path.' }
$makeappx = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\makeappx.exe' | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $makeappx) { throw 'Windows SDK MakeAppx not found.' }
# Fail rather than accidentally including leftovers in a package.
$allowed = @('AppxManifest.xml', 'UT4VoiceStorePreview.exe', 'Assets')
$unexpected = @(Get-ChildItem -Force -LiteralPath $stage | Where-Object { $_.Name -cnotin $allowed })
if ($unexpected.Count) { throw "Unexpected staging item: $($unexpected[0].FullName)" }
$allowedAssets = @('StoreLogo.png', 'Square150x150Logo.png', 'Square44x44Logo.png')
$unexpected = @(Get-ChildItem -Force -LiteralPath $assets | Where-Object { $_.Name -cnotin $allowedAssets })
if ($unexpected.Count) { throw "Unexpected staged asset: $($unexpected[0].FullName)" }
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 store_preview.cpp /Fo:"{2}\store_preview.obj" /Fe:"{3}\UT4VoiceStorePreview.exe" /link /SUBSYSTEM:WINDOWS shell32.lib user32.lib' -f $vcvars, $PSScriptRoot, $out, $stage
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Preview build failed.' }
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'AppxManifest.xml') -Destination $stage -Force
Add-Type -AssemblyName System.Drawing
foreach ($spec in @(@('StoreLogo.png', 50), @('Square150x150Logo.png', 150), @('Square44x44Logo.png', 44))) {
	$bitmap = [Drawing.Bitmap]::new($spec[1], $spec[1])
	$graphics = [Drawing.Graphics]::FromImage($bitmap)
	try {
		$graphics.Clear([Drawing.Color]::FromArgb(22, 36, 54))
		$brush = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(77, 208, 225))
		try { $graphics.FillEllipse($brush, [int]($spec[1] * .25), [int]($spec[1] * .25), [int]($spec[1] * .5), [int]($spec[1] * .5)) }
		finally { $brush.Dispose() }
		$bitmap.Save((Join-Path $assets $spec[0]), [Drawing.Imaging.ImageFormat]::Png)
	} finally { $graphics.Dispose(); $bitmap.Dispose() }
}
$msix = Join-Path $out 'UT4VoiceClient-DevelopmentPreview-unsigned.msix'
& $makeappx.FullName pack /d $stage /p $msix /o
if ($LASTEXITCODE -ne 0) { throw 'MakeAppx failed.' }
Write-Output "UNSIGNED development preview: $msix"
