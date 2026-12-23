# Verify the signed package before manual installation with -VerifyOnly; never installs or removes anything.
param(
    [Parameter(Mandatory=$true)][string]$SignedMsix,
    [Parameter(Mandatory=$true)][ValidatePattern('^[0-9A-Fa-f]{64}$')][string]$SignedSha256,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
$metadata = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Guest-Hashes.json') -Raw | ConvertFrom-Json
$unsigned = Join-Path $PSScriptRoot 'UT4VoiceClient-LocalDevelopment-unsigned.msix'
if ((Get-FileHash -LiteralPath $unsigned -Algorithm SHA256).Hash -cne $metadata.unsignedSha256) { throw 'Unsigned build package hash mismatch.' }
if ((Get-FileHash -LiteralPath $SignedMsix -Algorithm SHA256).Hash -cne $SignedSha256.ToUpperInvariant()) { throw 'Signed package hash mismatch.' }
Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $SignedMsix).Path)
try {
    $entries = @($zip.Entries | ForEach-Object { $_.FullName })
    if (@($entries | Group-Object | Where-Object Count -ne 1).Count) { throw 'Duplicate package entries.' }
    $names = @($metadata.payload | ForEach-Object { $_.path })
    $extras = @('AppxBlockMap.xml', '[Content_Types].xml', 'AppxSignature.p7x', 'AppxMetadata/CodeIntegrity.cat')
    if (@($entries | Where-Object { $_ -cnotin $names -and $_ -cnotin $extras }).Count) { throw 'Unexpected signed package entry.' }
    foreach ($item in $metadata.payload) {
        $entry = $zip.GetEntry($item.path)
        if (-not $entry) { throw "Signed package missing $($item.path)" }
        $stream = $entry.Open(); $sha = [Security.Cryptography.SHA256]::Create()
        try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','') } finally { $stream.Dispose(); $sha.Dispose() }
        if ($hash -cne $item.sha256) { throw "Signed package payload mismatch: $($item.path)" }
    }
    if (-not $zip.GetEntry('AppxSignature.p7x')) { throw 'Package has no signature entry.' }
} finally { $zip.Dispose() }
Write-Output "PASS: exact unsigned package hash, supplied signed package hash and every signed payload hash ($($metadata.version)). Windows validates signing trust at installation."
if ($VerifyOnly) { return }
$profile = [Environment]::GetFolderPath('UserProfile')
if (-not [IO.Path]::IsPathRooted($profile) -or $profile.Length -lt 4) { throw 'Invalid user profile path.' }
$base = Join-Path $profile 'UT4VoiceStore-Synthetic-0.3'
for ($parent = Get-Item -LiteralPath $profile -Force; $parent; $parent = $parent.Parent) {
    if (($parent.Attributes -band [IO.FileAttributes]::ReparsePoint) -ne 0) { throw "Profile path has reparse point: $($parent.FullName)" }
}
try { [void][IO.File]::GetAttributes($base); throw 'Existing synthetic fixture: refusing to alter it.' }
catch [IO.FileNotFoundException] {} catch [IO.DirectoryNotFoundException] {}
$packages = @(Get-AppxPackage -Name 'ClutchGames.UT4VoiceClient')
if ($packages.Count -ne 1 -or $packages[0].Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -or $packages[0].Version.ToString() -cne $metadata.version -or $packages[0].Architecture.ToString() -cne 'X64') { throw 'Expected exact 0.3 development package is not uniquely installed for this user.' }
foreach ($item in $metadata.payload) {
    $path = Join-Path $packages[0].InstallLocation ($item.path.Replace('/','\'))
    if ((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -cne $item.sha256) { throw "Installed payload hash mismatch: $($item.path)" }
}
Write-Output 'PASS: installed package identity, version and all payload hashes match.'
$shell = New-Object -ComObject Shell.Application
$apps = $shell.Namespace('shell:AppsFolder')
if (-not $apps) { throw 'AppsFolder is unavailable.' }
$family = $packages[0].PackageFamilyName
$setupApp = $apps.ParseName($family + '!FixtureSetup')
$launchApp = $apps.ParseName($family + '!FixtureLaunch')
if (-not $setupApp -or -not $launchApp) { throw 'Synthetic package activation entries not found.' }
$null = New-Item -ItemType Directory -Path $base -ErrorAction Stop
$marker = Join-Path $base 'FIXTURE-ONLY.txt'
$stream = [IO.File]::Open($marker, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
try { $bytes = [Text.Encoding]::ASCII.GetBytes("UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n"); $stream.Write($bytes, 0, $bytes.Length) } finally { $stream.Dispose() }
$data = Join-Path $base 'store-account-fixture'
function Wait-ForContent([string]$path, [string]$content) {
    for ($i = 0; $i -lt 300; $i++) {
        try { if ([IO.File]::ReadAllText($path) -ceq $content) { return } } catch [IO.IOException] {} catch [UnauthorizedAccessException] {}
        Start-Sleep -Milliseconds 100
    }
    throw "Timed out waiting for fixture output: $path. It may be virtualized; do not infer success."
}
$setupApp.InvokeVerb('open')
Wait-ForContent (Join-Path $data 'setup.ok') "synthetic setup complete`n"
$launchApp.InvokeVerb('open')
Wait-ForContent (Join-Path $data 'receipt.txt') "synthetic child read DPAPI game code, ticket and key`npackage_identity=yes`n"
$code = Join-Path $data 'UT4VoiceClient\game-exchange-code.bin'
for ($i = 0; $i -lt 200 -and (Test-Path -LiteralPath $code); $i++) { Start-Sleep -Milliseconds 100 }
if (Test-Path -LiteralPath $code) { throw 'Synthetic one-time code was not removed.' }
Write-Output 'PASS: shell-activated packaged launcher and packaged child completed the synthetic DPAPI account flow.'
Write-Output "Synthetic fixture retained: $base. No transaction was activated; inspect before manually removing only this fixture."
