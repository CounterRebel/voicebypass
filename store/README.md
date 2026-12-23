# Microsoft Store development builds

The newer local-development client, real DLL build, fixture-only activation, and independent fixture recovery are described in [DEVELOPMENT.md](DEVELOPMENT.md). Real-game voice activation and account setup remain blocked; this is not a working Store voice client or production release.

The older `Build-Preview.ps1` produces a separate, deliberately non-functional preview. It displays a warning and exits. It cannot launch UT4, use accounts, connect to the voice service, install DLLs, update, uninstall the existing client, or restore game files. It does not import or alter any existing installation or account. It is not a Store submission or production release.

The manifest uses Partner Center identity `ClutchGames.UT4VoiceClient`, publisher `CN=D278B89F-C5C5-48FA-B6A5-6386A4D82AF8`, and publisher display name `ClutchGames`. The version `0.1.0.0` and placeholder assets are development-only. The unsigned MSIX requires appropriate signing and trust before it can be installed; Partner Center submission and certification have not been attempted. `runFullTrust` is a restricted capability whose Store acceptance must be confirmed. No certificates are generated or installed by these scripts.

## Build and verification

From this checkout in PowerShell, with Visual Studio C++ tools and the Windows SDK installed:

```powershell
.\store\Build-Preview.ps1
.\store\Test-Preview.ps1
```

The scripts currently locate VS 18 Community and an installed x64 Windows SDK at the paths specified in the build script. All output and isolated test files are under `build\store-preview`. The package is `build\store-preview\UT4VoiceClient-DevelopmentPreview-unsigned.msix`. MakeAppx packs the application and unpacks it during testing; the test also checks the exact package contents, identity, architecture and capabilities, invokes the extracted binary in self-test and invalid-argument modes, and checks a disposable fake game file remains unchanged. This is not a test of installation, graphical activation, Store certification, real UT4, or voice functionality. No package is registered with Windows.

## Why the existing client is not included

The existing GUI installer is explicitly elevated and persistently replaces both the UT4 Vivox SDK DLL and `version.dll`, with adjacent and ProgramData recovery copies. Its uninstaller is a separate executable. The existing launcher additionally checks GitHub and invokes that installer for updates; login and credential files depend on the legacy user's data paths. Packaging those executables unchanged would not make their modifications part of the MSIX transaction. Package removal or update cannot safely be assumed to run the legacy restoration executable, and removing package data could destroy recovery state. A package that silently overwrites game files could therefore leave UT4 modified or broken after uninstall. The preview intentionally has no legacy files or modification code.

The older preview does not call the fixture-only transaction in `transaction\`; the newer local-development build does, but only within its hard-coded disposable fixture. See `transaction\README.md` for tests, assumptions and substantial remaining safety limitations.

## Required before a functional Store edition

1. Design and validate an approved game-integration approach that does **not** leave persistent modifications outside the MSIX; alternatively provide an independently durable, recoverable lifecycle proven to work even if package removal does not invoke application code. Establish what Windows and Store policy actually permit. Never rely solely on an in-package uninstaller or delete the only recovery copy.
2. Harden and complete the fixture-only transaction before writing real game files: address power-loss durability, metadata preservation, race-free ownership/locking, secure vault ACLs, running-game checks, elevated access, multi-user behavior, and migration/rollback from legacy installations. Extend isolated testing to low-disk, access-denied, multiple-installation, reboot and power-failure scenarios.
3. Design updates, repair, reset, and uninstall so recovery is not dependent on the MSIX remaining installed; verify actual Windows behavior on supported versions, including interrupted update/removal and account switch. Specify and test how recovery state and existing credentials are retained or explicitly removed; do not silently migrate or erase them. Use Store-managed package updates rather than the GitHub updater.
4. Port account/login and launch flows to the packaged runtime with explicit consent and appropriate writable storage, validate credentials and network handling, and test the working voice path with the relay and independent game instances. Validate coexistence with legacy installs.
5. Obtain Store identity/signing and policy approval, proper branding/assets and licensing, then test clean install, upgrade, repair, reset, and uninstall in disposable Windows environments before submission. No signing key or Store access is included here.
