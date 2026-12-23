$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$base = Join-Path $root 'build\store-loader-probe'
$run = Join-Path $base ([guid]::NewGuid().ToString('N'))
$a = Join-Path $run 'preloaded'
$b = Join-Path $run 'requested'
$null = New-Item -ItemType Directory -Path $a, $b -Force
$vcvars = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat'
if (-not (Test-Path -LiteralPath $vcvars)) { throw 'Visual Studio C++ tools are required.' }
try {
 $command = 'call "{0}" >nul && cd /d "{1}" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 /LD /DFIXTURE_VALUE=1 fixture_dll.cpp /Fo:"{2}\first.obj" /Fe:"{3}\fixture_loader_test.dll" /link /IMPLIB:"{2}\first.lib" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 /LD /DFIXTURE_VALUE=2 fixture_dll.cpp /Fo:"{2}\second.obj" /Fe:"{4}\fixture_loader_test.dll" /link /IMPLIB:"{2}\second.lib" && cl /nologo /EHsc /std:c++17 /W4 /WX /O2 /MT /utf-8 loader_probe.cpp /Fo:"{2}\probe.obj" /Fe:"{2}\loader_probe.exe"' -f $vcvars, $PSScriptRoot, $run, $a, $b
 & $env:ComSpec /c $command
 if ($LASTEXITCODE -ne 0) { throw 'Fixture compilation failed.' }
 $first = Join-Path $a 'fixture_loader_test.dll'
 $second = Join-Path $b 'fixture_loader_test.dll'
 if ((Get-FileHash -LiteralPath $first).Hash -ceq (Get-FileHash -LiteralPath $second).Hash) { throw 'Fixture DLLs unexpectedly match.' }
 foreach ($mode in @('basename', 'absolute')) {
  $output = @(& (Join-Path $run 'loader_probe.exe') $first $second $mode)
  if ($LASTEXITCODE -ne 0) { throw "Probe failed in $mode mode: $output" }
  $values = @{}
  foreach ($line in $output) { $parts = $line -split '=', 2; if ($parts.Count -ne 2 -or $values.ContainsKey($parts[0])) { throw 'Invalid probe output.' }; $values[$parts[0]] = $parts[1] }
  if ($values.Count -ne 5 -or $values.mode -cne $mode -or $values.preloaded_value -cne '1' -or $values.requested_value -cnotin @('1','2') -or $values.same_module -cnotin @('yes','no')) { throw 'Unexpected probe output.' }
  $expectedPath = if ($values.requested_value -ceq '1') { $first } else { $second }
  if ($values.loaded_path -ine $expectedPath -or (($values.same_module -ceq 'yes') -ne ($values.requested_value -ceq '1'))) { throw 'Reported module does not match fixture result.' }
  Write-Output "mode=$mode requested_value=$($values.requested_value) same_module=$($values.same_module)"
 }
 Write-Output 'PASS: isolated loader observations validated using two distinct fixture DLLs. No game files were accessed.'
} finally {
 Remove-Item -LiteralPath $run -Recurse -Force
}
