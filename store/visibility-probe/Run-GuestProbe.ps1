$ErrorActionPreference = 'Stop'
$principal = [Security.Principal.WindowsPrincipal]::new([Security.Principal.WindowsIdentity]::GetCurrent())
if ($principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw 'Run this script in a non-elevated PowerShell window as the installing user.' }
$packages = @(Get-AppxPackage -Name 'ClutchGames.UT4VoiceClientProbe')
if ($packages.Count -ne 1 -or $packages[0].Publisher -cne 'CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8') { throw 'Install exactly one matching probe package for this user first.' }
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
namespace VisibilityProbe {
	[ComImport, Guid("2E941141-7F97-4756-BA1D-9DECDE894A3D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
	public interface IApplicationActivationManager {
		[PreserveSig] int ActivateApplication([MarshalAs(UnmanagedType.LPWStr)] string appUserModelId, [MarshalAs(UnmanagedType.LPWStr)] string arguments, uint options, out uint processId);
	}
	public static class Activation {
		[DllImport("ole32.dll", PreserveSig = true)]
		private static extern int CoCreateInstance(ref Guid clsid, IntPtr outer, uint context, ref Guid iid,
			[MarshalAs(UnmanagedType.Interface)] out IApplicationActivationManager manager);
		public static uint Launch(string appId, string arguments) {
			Guid clsid = new Guid("45BA127D-10A8-46EA-8AB7-56EA9078943C");
			Guid iid = typeof(IApplicationActivationManager).GUID;
			IApplicationActivationManager manager;
			Marshal.ThrowExceptionForHR(CoCreateInstance(ref clsid, IntPtr.Zero, 4, ref iid, out manager));
			try {
				uint processId;
				Marshal.ThrowExceptionForHR(manager.ActivateApplication(appId, arguments, 0, out processId));
				return processId;
			} finally { Marshal.ReleaseComObject(manager); }
		}
	}
}
'@
$id = [guid]::NewGuid().ToString('N')
$local = [Environment]::GetFolderPath([Environment+SpecialFolder]::LocalApplicationData)
$profile = [Environment]::GetFolderPath([Environment+SpecialFolder]::UserProfile)
if (-not $local -or -not $profile) { throw 'Could not resolve user folders.' }
$data = Join-Path (Join-Path $local 'UT4VoiceVisibilityProbe') $id
$report = Join-Path (Join-Path $profile 'UT4VoiceVisibilityProbeResults') $id
if ((Test-Path -LiteralPath $data) -or (Test-Path -LiteralPath $report)) { throw 'Run folder already exists; refusing to reuse it.' }
$null = New-Item -ItemType Directory -Path $data, $report -Force
$result = [ordered]@{
	run = $id; time_utc = [DateTime]::UtcNow.ToString('o'); windows = [Environment]::OSVersion.VersionString
	package = $packages[0].PackageFullName; package_status = [string]$packages[0].Status
	data_folder = $data; report_folder = $report; activation_pid = $null
	packaged_report = $null; packaged_read_external = 'indeterminate'; external_read_packaged = 'indeterminate'; error = $null
}
try {
	$encoding = [Text.UTF8Encoding]::new($false)
	$file = [IO.File]::Open((Join-Path $data 'external-sentinel.txt'), [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
	try { $bytes = $encoding.GetBytes('external:' + $id); $file.Write($bytes, 0, $bytes.Length) } finally { $file.Dispose() }
	$result.activation_pid = [VisibilityProbe.Activation]::Launch(($packages[0].PackageFamilyName + '!Probe'), ('--run ' + $id))
	$path = Join-Path $report 'packaged-result.txt'
	$deadline = [DateTime]::UtcNow.AddSeconds(30)
	while (-not (Test-Path -LiteralPath $path) -and [DateTime]::UtcNow -lt $deadline) { Start-Sleep -Milliseconds 100 }
	if (-not (Test-Path -LiteralPath $path)) { throw 'Timed out waiting for packaged result; activation or report visibility failed.' }
	$lines = @{}
	foreach ($line in [IO.File]::ReadAllLines($path)) { $p = $line -split '=', 2; if ($p.Count -eq 2) { $lines[$p[0]] = $p[1] } }
	$result.packaged_report = $lines
	if ($lines['run'] -cne $id -or $lines['package'] -cne $packages[0].PackageFullName -or $lines['identity_error'] -cne '0') { throw 'Packaged report identity or run token mismatch.' }
	$result.packaged_read_external = if ($lines['external_read_error'] -ceq '0' -and $lines['external_content_match'] -ceq 'true') { 'yes' } else { 'no' }
	if ($lines['packaged_write_error'] -ceq '0') {
		$sentinel = Join-Path $data 'packaged-sentinel.txt'
		if (Test-Path -LiteralPath $sentinel -PathType Leaf) {
			$reader = [IO.StreamReader]::new($sentinel, $encoding)
			try { $buffer = New-Object char[] 256; $count = $reader.ReadBlock($buffer, 0, $buffer.Length); $content = [string]::new($buffer, 0, $count) } finally { $reader.Dispose() }
			$result.external_read_packaged = if ($content -ceq ('packaged:' + $id)) { 'yes' } else { 'no: content mismatch' }
		} else { $result.external_read_packaged = 'no: not visible' }
	} else { $result.external_read_packaged = 'indeterminate: packaged write failed' }
} catch { $result.error = $_.Exception.Message }
$summary = Join-Path $report 'guest-result.json'
$stream = [IO.File]::Open($summary, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::Read)
try { $writer = [IO.StreamWriter]::new($stream, [Text.UTF8Encoding]::new($false)); try { $writer.Write(($result | ConvertTo-Json -Depth 5)) } finally { $writer.Dispose() } } finally { $stream.Dispose() }
$result | Format-List
Write-Output "Saved results: $summary"
if ($result.error) { exit 1 }
