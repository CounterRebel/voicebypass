# Synthetic MSIX guest test (0.3.0.0)

Disposable Windows VM only. This package has the real `ClutchGames.UT4VoiceClient` identity: installing it may replace/update an existing package. Do not use a VM with a real installation, account, game or credentials. The account flow has only fixed synthetic values and no network calls. **Do not use the game launch or DLL-transaction actions in the guest.** The guest test itself never installs, updates, uninstalls or deletes packages or fixtures.

1. On the build machine, retain the unsigned MSIX, `Guest-Hashes.json`, `Test-PackagedFixture.ps1`, and this file together. Independently record their SHA-256 hashes. Sign a **copy** of the MSIX using an authorized test certificate whose publisher matches `CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8`; record the resulting signed file's SHA-256 on the signing machine. SignTool changes the package hash. Arrange certificate trust only in the disposable VM. No certificate or signed package is supplied here.
2. Copy the four files and signed MSIX to an ordinary guest directory. Compare the four original hashes out-of-band with those recorded on the build machine, especially the script and JSON. Open PowerShell in that directory. Insert the independently recorded **signed** hash below; do not rely on a hash supplied by the same potentially altered copy:

   ```powershell
   $signed = '.\UT4VoiceClient-LocalDevelopment-signed.msix'
   $signedHash = '<64-hex-SHA256-from-signing-machine>'
   .\Test-PackagedFixture.ps1 -SignedMsix $signed -SignedSha256 $signedHash -VerifyOnly
   ```

   This checks the exact unsigned build hash, exact supplied signed-file hash, and hashes of every signed payload against the build JSON. It only checks that a signature entry exists; Windows validates the signature and certificate trust during installation. It does not install anything.
3. Inspect `Get-AppxPackage -AllUsers -Name ClutchGames.UT4VoiceClient` (run elevated if needed). Proceed only if absent, or for an explicitly intended update of **your own verified disposable 0.2.0.0 development installation**. Version alone does not establish provenance: compare its installed executables with trusted 0.2 build hashes. Never update any other existing package. For an update use compatible signing/trust; Windows may reject mismatched signatures. Explicitly install/update yourself only after those checks:

   ```powershell
   Add-AppxPackage -Path $signed
   ```

   This command is user-initiated and may update the matching identity. The test script will not perform it.
4. As the same interactive guest user, run:

   ```powershell
   .\Test-PackagedFixture.ps1 -SignedMsix $signed -SignedSha256 $signedHash
   ```

   The script checks exact installed identity/version and every payload hash, refuses an existing `%USERPROFILE%\UT4VoiceStore-Synthetic-0.3` fixture, creates its own marker, and invokes the package's two synthetic-only AppsFolder entries. It expects a packaged child to read synthetic DPAPI data and the parent to remove the synthetic one-time code. The new fixture is retained for inspection; after a successful run, manually remove **only** that synthetic directory if desired. A timeout/failure leaves it in place; inspect it first. If package virtualization hides files, the test fails rather than claiming success. No package is uninstalled.

A successful test proves only this packaged parent/child synthetic flow in that guest. It does not prove access by external UT4, DPAPI compatibility with external processes, update/uninstall recovery, real login or voice, or Store readiness. The transaction fixture and recovery tool still require the build checkout and Python and are not exercised here.
