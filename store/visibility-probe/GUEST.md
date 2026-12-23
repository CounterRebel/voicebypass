# Disposable Windows 10 guest: visibility probe

Use a disposable x64 Windows 10 desktop VM (1809/build 17763 or later), with no real UT4 or voice-client data. Copy this folder containing `UT4VoiceVisibilityProbe.msix`, `ProbeSigningCertificate.cer` and `Run-GuestProbe.ps1` into the guest. The certificate is PUBLIC only; never copy a private key. This probe has its own identity, `ClutchGames.UT4VoiceClientProbe`, not the Voice Client identity. Do not install it on the host.

1. In an **administrator** PowerShell on the guest, change to the copied folder, inspect the public certificate and confirm its thumbprint matches the one from the host build. Trusting a certificate permits packages signed by that certificate; only do this in the disposable guest. If already present, do not add or remove it as part of this test.

   ```powershell
   Set-Location 'C:\path\to\copied\folder'
   $cert = Get-PfxCertificate .\ProbeSigningCertificate.cer
   $cert | Format-List Subject,Thumbprint,NotAfter
   Get-ChildItem Cert:\LocalMachine\TrustedPeople | Where-Object Thumbprint -eq $cert.Thumbprint
   # Only if absent and verified:
   Import-Certificate -FilePath .\ProbeSigningCertificate.cer -CertStoreLocation Cert:\LocalMachine\TrustedPeople
   ```

2. In a **non-elevated**, interactive PowerShell as the guest user who will run the probe, change to that folder and run:

   ```powershell
   Add-AppxPackage -Path .\UT4VoiceVisibilityProbe.msix
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\Run-GuestProbe.ps1
   ```

   The script prints the full path of `guest-result.json` under `%USERPROFILE%\UT4VoiceVisibilityProbeResults\<random-id>`. Copy that JSON and the adjacent `packaged-result.txt` back for interpretation. A timeout or error is **indeterminate**, not a visibility failure. The first run may require enabling Windows developer mode for sideloading; report installation errors rather than bypassing other policies. No real application or data is needed.

3. Optional guest cleanup, only after retaining results: in the same non-elevated user session run `Get-AppxPackage -Name ClutchGames.UT4VoiceClientProbe | Remove-AppxPackage`. Manually inspect the exact random-ID folders printed in the JSON before deleting the probe-only files; redirected package data may be removed by Windows upon uninstall. If the administrator added this certificate specifically for the probe, they may remove **that exact verified thumbprint** from `Cert:\LocalMachine\TrustedPeople` after confirming no other package needs it. Never remove an existing certificate blindly. Discarding the guest is safest.

## Interpretation and boundaries

The unpackaged PowerShell creates a unique harmless external sentinel at `%LOCALAPPDATA%\UT4VoiceVisibilityProbe\<id>\external-sentinel.txt`. The activated `runFullTrust` packaged executable reads it and creates a different `packaged-sentinel.txt` at the same logical path. It writes its measured identity, Win32 errors and match result to a control folder under the user's profile outside AppData; the script then attempts to read the packaged sentinel and records both directions. All files and values are unique, synthetic and non-secret. No existing client, registry, credential, ticket, game, or user content is read or changed. Existing sentinels are never overwritten. The package does not request `unvirtualizedResources`.

`packaged_read_external=yes` means this packaged process read matching bytes from the pre-existing external file. `external_read_packaged=yes` means the same-user external process read matching bytes from the newly created packaged file. A `no` and the raw Win32 error describe only this run; `indeterminate` means a prerequisite failed, including when the packaged write failed. The control file is essential for distinguishing failure from success. Profile redirection, permissions, security software and virtualization can influence results. Files are deliberately left in place for inspection; no automatic deletion occurs.

This measures **one location and creation order**, the named test package, one user, one Windows build and its policies, and a directly activated full-trust process versus ordinary PowerShell. It does not test packaged children, existing file modification, alternate directories, different users/elevation, concurrency, ACLs, reparse points, DPAPI, actual UT4, real relay tickets/keys, tampering, encryption, or package update/removal. A pass establishes neither a secure key-sharing mechanism nor production behavior: the production package has a different identity, may have different capabilities or deployment, and needs its own security design and verification on supported Windows versions. A development signature/pass is not Store certification or proof of production compatibility.
