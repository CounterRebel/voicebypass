param([Parameter(Mandatory=$true)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
$msix = Join-Path $build 'UT4VoiceVisibilityProbe.msix'
$cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new((Join-Path $build 'ProbeSigningCertificate.cer'))
foreach ($script in @('Build-Probe.ps1','Run-GuestProbe.ps1','Test-Probe.ps1')) {
	$tokens = $null; $errors = $null
	[Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot $script), [ref]$tokens, [ref]$errors) | Out-Null
	if ($errors.Count) { throw "PowerShell syntax error in $script" }
}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead($msix)
try {
	$expected = @('VisibilityProbe.exe','Assets/StoreLogo.png','Assets/Square150x150Logo.png','Assets/Square44x44Logo.png','AppxManifest.xml','AppxBlockMap.xml','[Content_Types].xml','AppxMetadata/CodeIntegrity.cat','AppxSignature.p7x')
	$actual = @($zip.Entries | ForEach-Object FullName)
	if ($actual.Count -ne $expected.Count -or @($actual | Where-Object { $_ -cnotin $expected }).Count) { throw 'Unexpected package contents.' }
	function Read-ZipEntry([string]$name) {
		$inputStream = $zip.GetEntry($name).Open(); $memory = [IO.MemoryStream]::new()
		try { $inputStream.CopyTo($memory); return ,$memory.ToArray() } finally { $inputStream.Dispose(); $memory.Dispose() }
	}
	[xml]$manifest = [Text.Encoding]::UTF8.GetString((Read-ZipEntry 'AppxManifest.xml'))
	if ($manifest.Package.Identity.Name -cne 'ClutchGames.UT4VoiceClientProbe' -or $manifest.Package.Identity.Publisher -cne $cert.Subject -or $manifest.Package.Applications.Application.EntryPoint -cne 'Windows.FullTrustApplication') { throw 'Invalid manifest identity or entry point.' }
	$caps = @($manifest.SelectNodes("//*[local-name()='Capability']"))
	if ($caps.Count -ne 1 -or $caps[0].Name -cne 'runFullTrust') { throw 'Unexpected capability.' }
	$sig = Read-ZipEntry 'AppxSignature.p7x'
	if ([Text.Encoding]::ASCII.GetString($sig,0,4) -cne 'PKCX') { throw 'Bad signature header.' }
	$cms = [Security.Cryptography.Pkcs.SignedCms]::new(); $cms.Decode($sig[4..($sig.Length-1)]); $cms.CheckSignature($true)
	if ($cms.SignerInfos.Count -ne 1 -or $cms.SignerInfos[0].Certificate.Thumbprint -cne $cert.Thumbprint) { throw 'Signer does not match exported certificate.' }
	[xml]$blockmap = [Text.Encoding]::UTF8.GetString((Read-ZipEntry 'AppxBlockMap.xml'))
	$sha = [Security.Cryptography.SHA256]::Create()
	try {
		foreach ($file in $blockmap.BlockMap.File) {
			$bytes = Read-ZipEntry ($file.Name.Replace('\','/'))
			if ($bytes.Length -ne [long]$file.Size) { throw "Block map size mismatch: $($file.Name)" }
			$blocks = @($file.Block); $count = [Math]::Ceiling($bytes.Length / 65536.0)
			if ($blocks.Count -ne $count) { throw "Block count mismatch: $($file.Name)" }
			for ($i=0; $i -lt $count; $i++) {
				$offset = $i * 65536; $size = [Math]::Min(65536, $bytes.Length - $offset)
				$hash = [Convert]::ToBase64String($sha.ComputeHash($bytes, $offset, $size))
				if ($hash -cne $blocks[$i].Hash) { throw "Block hash mismatch: $($file.Name)" }
			}
		}
	} finally { $sha.Dispose() }
} finally { $zip.Dispose() }
Write-Output 'PASS: syntax, payload whitelist, manifest, CMS signature and payload block hashes (no host trust changes)'
$test = Join-Path $build ('host-test-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $test
$env:TEMP = $env:TMP = $test
$env:UT4_PROBE_TEST_ROOT = $test
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 /DPROBE_HOST_TEST probe.cpp /Fo:"{2}\test.obj" /Fe:"{2}\test.exe" /link /SUBSYSTEM:WINDOWS shell32.lib ole32.lib' -f $vcvars, $PSScriptRoot, $test
& $env:ComSpec /c $cmd
if ($LASTEXITCODE -ne 0) { throw 'Host test build failed.' }
$exe = Join-Path $test 'test.exe'
function Run-Probe([string]$arg) { (Start-Process -FilePath $exe -ArgumentList $arg -Wait -PassThru).ExitCode }
if ((Run-Probe '--run invalid') -ne 2) { throw 'Invalid token accepted.' }
foreach ($case in @('present','missing')) {
	$id = [guid]::NewGuid().ToString('N')
	$data = Join-Path $test "local\UT4VoiceVisibilityProbe\$id"
	$report = Join-Path $test "profile\UT4VoiceVisibilityProbeResults\$id"
	$null = New-Item -ItemType Directory -Path $data,$report -Force
	if ($case -eq 'present') { [IO.File]::WriteAllText((Join-Path $data 'external-sentinel.txt'), 'external:' + $id) }
	if ((Run-Probe "--run $id") -ne 0) { throw 'Host probe execution failed.' }
	$text = [IO.File]::ReadAllText((Join-Path $report 'packaged-result.txt'))
	if ($text -notmatch 'packaged_write_error=0' -or [IO.File]::ReadAllText((Join-Path $data 'packaged-sentinel.txt')) -cne ('packaged:' + $id)) { throw 'Sentinel write failed.' }
	if ($case -eq 'present' -and ($text -notmatch 'external_read_error=0' -or $text -notmatch 'external_content_match=true')) { throw 'Sentinel read failed.' }
	if ($case -eq 'missing' -and ($text -notmatch 'external_read_error=2' -or $text -notmatch 'external_content_match=false')) { throw 'Missing sentinel was not reported.' }
	if ((Run-Probe "--run $id") -ne 5 -or [IO.File]::ReadAllText((Join-Path $report 'packaged-result.txt')) -cne $text -or [IO.File]::ReadAllText((Join-Path $data 'packaged-sentinel.txt')) -cne ('packaged:' + $id)) { throw 'Existing outputs were overwritten.' }
}
Remove-Item Env:\UT4_PROBE_TEST_ROOT
Write-Output 'PASS: isolated unpackaged host logic: valid/missing sentinel, token guard and no overwrite'
Write-Output 'Not tested here: package registration, package identity, virtualization or guest trust.'
