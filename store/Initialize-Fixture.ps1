$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$fixtureRoot = Join-Path $root 'build\store-transaction-fixtures'
$base = Join-Path $fixtureRoot 'demo'
$cursor = [IO.DirectoryInfo]::new($fixtureRoot)
while ($cursor) {
	if ($cursor.Exists -and ($cursor.Attributes -band [IO.FileAttributes]::ReparsePoint)) { throw "Reparse point rejected: $cursor" }
	$cursor = $cursor.Parent
}
if (Test-Path -LiteralPath $base) { throw 'Fixture already exists; it was not changed.' }
$env:TEMP = $env:TMP = Join-Path $root 'build\store-development\scratch'
$null = New-Item -ItemType Directory -Force -Path $fixtureRoot, $env:TEMP
$null = New-Item -ItemType Directory -Path $base
try {
	$engine = Join-Path $base 'game\Engine\Binaries\Win64'
	$vivox = Join-Path $base 'game\UnrealTournament\Plugins\NotForLicensees\Vivox\Binaries\Win64'
	$null = New-Item -ItemType Directory -Force -Path $engine, $vivox, (Join-Path $base 'independent-vault')
	[IO.File]::WriteAllText((Join-Path $base 'FIXTURE-ONLY.txt'), "UT4-VOICE-DISPOSABLE-FIXTURE-ONLY`n", [Text.UTF8Encoding]::new($false))
	[IO.File]::WriteAllText((Join-Path $vivox 'vivoxsdk_x64.dll'), 'original vivox fixture', [Text.UTF8Encoding]::new($false))
	$fakeGame = Join-Path $engine 'UE4-Win64-Shipping.exe'
	$obj = Join-Path $base 'fake_game.obj'
	$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
	$cmd = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT fake_game.cpp /Fo:"{2}" /Fe:"{3}" /link /SUBSYSTEM:WINDOWS user32.lib' -f $vcvars, (Join-Path $PSScriptRoot 'transaction'), $obj, $fakeGame
	& $env:ComSpec /c $cmd
	if ($LASTEXITCODE -ne 0) { throw 'Fake game build failed.' }
	Remove-Item -LiteralPath $obj -Force
	Write-Output "Disposable fixture created at $base"
	Write-Output 'Use the development client fixture buttons. Restore before manually deleting the fixture.'
} catch {
	Write-Warning "Fixture setup was incomplete; inspect only this newly created directory: $base"
	throw
}
