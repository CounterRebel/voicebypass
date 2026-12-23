param([Parameter(Mandatory=$true)][string]$BuildDirectory)
$ErrorActionPreference = 'Stop'
$build = (Resolve-Path -LiteralPath $BuildDirectory).Path
foreach ($name in @('Build-Probe.ps1','Run-GuestProbe.ps1','Test-Probe.ps1')) {
 $tokens = $null; $errors = $null
 [Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot $name), [ref]$tokens, [ref]$errors) | Out-Null
 if ($errors.Count) { throw "PowerShell syntax error in $name : $errors" }
}
$hashes = Get-Content -LiteralPath (Join-Path $build 'Hashes.json') -Raw | ConvertFrom-Json
$exe = Join-Path $build 'package\ReverseDpapiProbe.exe'
if ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -cne $hashes.executable -or (Get-FileHash -LiteralPath (Join-Path $build 'UT4VoiceReverseDpapiProbe.msix') -Algorithm SHA256).Hash -cne $hashes.package -or (Get-FileHash -LiteralPath (Join-Path $build 'Run-GuestProbe.ps1') -Algorithm SHA256).Hash -cne $hashes.script) { throw 'Build hashes mismatch.' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $build 'UT4VoiceReverseDpapiProbe.msix'))
try {
 $expected = @('ReverseDpapiProbe.exe','Assets/StoreLogo.png','Assets/Square150x150Logo.png','Assets/Square44x44Logo.png','AppxManifest.xml','AppxBlockMap.xml','[Content_Types].xml','AppxMetadata/CodeIntegrity.cat','AppxSignature.p7x')
 $actual = @($zip.Entries | ForEach-Object FullName)
 if ($actual.Count -ne $expected.Count -or @($actual | Where-Object { $_ -cnotin $expected }).Count) { throw 'Unexpected probe package contents.' }
 $exeStream = $zip.GetEntry('ReverseDpapiProbe.exe').Open(); $sha = [Security.Cryptography.SHA256]::Create()
 try { $packageExeHash = [BitConverter]::ToString($sha.ComputeHash($exeStream)).Replace('-', '') } finally { $sha.Dispose(); $exeStream.Dispose() }
 if ($packageExeHash -cne $hashes.executable) { throw 'Packaged executable does not match the tested executable.' }
 $reader = [IO.StreamReader]::new($zip.GetEntry('AppxManifest.xml').Open())
 try { [xml]$manifest = $reader.ReadToEnd() } finally { $reader.Dispose() }
 if ($manifest.Package.Identity.Name -cne 'ClutchGames.UT4VoiceReverseDpapiProbe' -or $manifest.Package.Identity.Version -cne '1.0.0.0' -or $manifest.Package.Identity.Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8') { throw 'Probe identity mismatch.' }
 $memory = [IO.MemoryStream]::new(); $signature = $zip.GetEntry('AppxSignature.p7x').Open()
 try { $signature.CopyTo($memory); $bytes = $memory.ToArray() } finally { $signature.Dispose(); $memory.Dispose() }
 if ([Text.Encoding]::ASCII.GetString($bytes, 0, 4) -cne 'PKCX') { throw 'Invalid signature header.' }
 $cms = [Security.Cryptography.Pkcs.SignedCms]::new(); $cms.Decode($bytes[4..($bytes.Length-1)]); $cms.CheckSignature($true)
 if ($cms.SignerInfos.Count -ne 1 -or $cms.SignerInfos[0].Certificate.Thumbprint -cne '74FF5FB7F4692D2B97372E009D16E282B371E7EA') { throw 'Unexpected package signer.' }
} finally { $zip.Dispose() }
Add-Type -AssemblyName System.Security
$base = Join-Path ([Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)) 'UT4VoiceReverseDpapiProbe'
foreach ($case in @('valid','bad-key','missing-ticket')) {
 $id = [guid]::NewGuid().ToString('N'); $folder = Join-Path $base $id
 $null = New-Item -ItemType Directory -Path $folder -Force
 try {
  foreach ($spec in @(@('ticket.bin',57,0x11), @('key.bin',32,0x22))) {
   if ($case -eq 'missing-ticket' -and $spec[0] -eq 'ticket.bin') { continue }
   $data = [byte[]]::new($spec[1]); for ($i=0; $i -lt $data.Length; $i++) { $data[$i] = $spec[2] }
   if ($case -eq 'bad-key' -and $spec[0] -eq 'key.bin') { $data[0] = 0 }
   [IO.File]::WriteAllBytes((Join-Path $folder $spec[0]), [Security.Cryptography.ProtectedData]::Protect($data, $null, [Security.Cryptography.DataProtectionScope]::CurrentUser))
  }
  $before = @(Get-ChildItem -LiteralPath $folder -File | Sort-Object Name | ForEach-Object { $_.Name + ':' + (Get-FileHash -LiteralPath $_.FullName).Hash })
  $proc = Start-Process -FilePath $exe -ArgumentList "--run $id" -Wait -PassThru
  if ($proc.ExitCode -ne 0) { throw "Probe failed: $($proc.ExitCode)" }
  $result = [IO.File]::ReadAllText((Join-Path $folder 'result.txt'))
  if ($result -notmatch "run=$id\r\n" -or $result -notmatch 'identity_error=15700' -or $result -notmatch ('ticket=' + $(if ($case -eq 'missing-ticket') {'no'} else {'yes'})) -or $result -notmatch ('key=' + $(if ($case -eq 'bad-key') {'no'} else {'yes'}))) { throw "Unexpected $case result: $result" }
  $after = @(Get-ChildItem -LiteralPath $folder -File | Where-Object Name -ne 'result.txt' | Sort-Object Name | ForEach-Object { $_.Name + ':' + (Get-FileHash -LiteralPath $_.FullName).Hash })
  if (Compare-Object $before $after -SyncWindow 0) { throw 'Input files changed.' }
  $again = Start-Process -FilePath $exe -ArgumentList "--run $id" -Wait -PassThru
  if ($again.ExitCode -ne 6 -or [IO.File]::ReadAllText((Join-Path $folder 'result.txt')) -cne $result) { throw 'Probe overwrote existing report.' }
 } finally { Remove-Item -LiteralPath $folder -Recurse -Force }
}
$invalid = Start-Process -FilePath $exe -ArgumentList '--run invalid' -Wait -PassThru
if ($invalid.ExitCode -ne 2) { throw 'Invalid run token accepted.' }
Write-Output 'PASS: signed package identity and hash checks; unpackaged synthetic DPAPI positive, bad key, missing ticket, input preservation and report overwrite tests.'
Write-Output 'Packaged activation and virtualization remain untested on this host.'
