$ErrorActionPreference = 'Stop'
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run as the non-elevated installing user.' }
$hashes = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'Hashes.json') -Raw | ConvertFrom-Json
$packages = @(Get-AppxPackage -Name 'ClutchGames.UT4VoiceReverseDpapiProbe')
if ($packages.Count -ne 1 -or $packages[0].Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8' -or $packages[0].Version.ToString() -cne '1.0.0.0' -or [string]$packages[0].Status -cne 'Ok') { throw 'Expected the healthy, separately installed 1.0.0.0 probe package.' }
if ((Get-FileHash -LiteralPath (Join-Path $packages[0].InstallLocation 'ReverseDpapiProbe.exe') -Algorithm SHA256).Hash -cne $hashes.executable) { throw 'Installed probe executable hash mismatch.' }
Add-Type -AssemblyName System.Security
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace ReverseDpapiProbe {
 [ComImport, Guid("2E941141-7F97-4756-BA1D-9DECDE894A3D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
 public interface IApplicationActivationManager {
  [PreserveSig] int ActivateApplication([MarshalAs(UnmanagedType.LPWStr)] string appUserModelId, [MarshalAs(UnmanagedType.LPWStr)] string arguments, uint options, out uint processId);
 }
 public static class Activation {
  [DllImport("ole32.dll", PreserveSig = true)]
  private static extern int CoCreateInstance(ref Guid clsid, IntPtr outer, uint context, ref Guid iid, [MarshalAs(UnmanagedType.Interface)] out IApplicationActivationManager manager);
  public static uint Launch(string appId, string arguments) {
   Guid clsid = new Guid("45BA127D-10A8-46EA-8AB7-56EA9078943C"); Guid iid = typeof(IApplicationActivationManager).GUID;
   IApplicationActivationManager manager;
   Marshal.ThrowExceptionForHR(CoCreateInstance(ref clsid, IntPtr.Zero, 4, ref iid, out manager));
   try { uint pid; Marshal.ThrowExceptionForHR(manager.ActivateApplication(appId, arguments, 0, out pid)); return pid; }
   finally { Marshal.ReleaseComObject(manager); }
  }
 }
}
'@
$id = [guid]::NewGuid().ToString('N')
$profile = [Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)
if (-not $profile) { throw 'Could not resolve current user profile.' }
$folder = Join-Path (Join-Path $profile 'UT4VoiceReverseDpapiProbe') $id
if (Test-Path -LiteralPath $folder) { throw 'Run directory already exists.' }
$null = New-Item -ItemType Directory -Path $folder -Force
foreach ($spec in @(@('ticket.bin', 57, 0x11), @('key.bin', 32, 0x22))) {
 $plaintext = [byte[]]::new($spec[1]); for ($i = 0; $i -lt $plaintext.Length; $i++) { $plaintext[$i] = $spec[2] }
 $encrypted = [Security.Cryptography.ProtectedData]::Protect($plaintext, $null, [Security.Cryptography.DataProtectionScope]::CurrentUser)
 $file = [IO.File]::Open((Join-Path $folder $spec[0]), [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
 try { $file.Write($encrypted, 0, $encrypted.Length) } finally { $file.Dispose() }
}
$before = @('ticket.bin','key.bin' | ForEach-Object { (Get-FileHash -LiteralPath (Join-Path $folder $_) -Algorithm SHA256).Hash })
$pidValue = [ReverseDpapiProbe.Activation]::Launch(($packages[0].PackageFamilyName + '!Probe'), ('--run ' + $id))
$result = Join-Path $folder 'result.txt'
$deadline = [DateTime]::UtcNow.AddSeconds(30)
while (-not (Test-Path -LiteralPath $result) -and [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 100 }
if (-not (Test-Path -LiteralPath $result)) { throw "Timed out waiting for packaged result; fixture retained at $folder; process $pidValue." }
$lines = $null
while ($null -eq $lines -and [DateTime]::UtcNow -lt $deadline) {
 try { $lines = [IO.File]::ReadAllLines($result) } catch [IO.IOException] { Start-Sleep -Milliseconds 100 }
}
if ($null -eq $lines) { throw "Packaged result is locked; fixture retained at $folder." }
$values = @{}
foreach ($line in $lines) { $parts = $line -split '=', 2; if ($parts.Count -ne 2 -or $values.ContainsKey($parts[0])) { throw 'Malformed probe report.' }; $values[$parts[0]] = $parts[1] }
if ($values.Count -ne 5 -or $values['run'] -cne $id -or $values['package'] -cne $packages[0].PackageFullName -or $values['identity_error'] -cne '0' -or $values['ticket'] -cne 'yes' -or $values['key'] -cne 'yes') { throw "Packaged synthetic DPAPI check failed: $($lines -join '; '); fixture retained at $folder." }
$after = @('ticket.bin','key.bin' | ForEach-Object { (Get-FileHash -LiteralPath (Join-Path $folder $_) -Algorithm SHA256).Hash })
if (Compare-Object $before $after -SyncWindow 0) { throw "Synthetic input changed; fixture retained at $folder." }
Write-Output 'PASS: packaged process read and DPAPI-decrypted external synthetic ticket and key under the same Windows user.'
Write-Output "Synthetic fixture retained: $folder"
