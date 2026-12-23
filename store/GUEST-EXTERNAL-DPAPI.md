# Read-only external DPAPI check for the existing 0.3 fixture

Use the same interactive Windows user who ran the 0.3 packaged synthetic fixture test in the disposable VM. The previous fixture must remain at `%USERPROFILE%\UT4VoiceStore-Synthetic-0.3` with its original marker, setup and `package_identity=yes` receipt. Do not copy real credentials, create a new fixture, install/update/uninstall a package, or run this against a real game.

Copy `external_fixture_reader.exe`, `Test-ExternalDpapiGuest.ps1` and `Guest-Hashes.json` together from `build\store-external-dpapi`. Compare each SHA-256 against values obtained separately and securely from the build machine; in particular, a modified script could otherwise replace its own embedded helper hash. Then run from that directory in PowerShell:

```powershell
.\Test-ExternalDpapiGuest.ps1
```

The script verifies the exact installed 0.3.0.0 identity and all installed payload hashes against the pinned original build metadata, and the standalone helper hash. The helper requires an unpackaged process, the exact current-profile synthetic fixture path, the marker, setup-complete file and packaged-child receipt. It refuses reparse points, hard-linked files and oversized files; then it opens only the synthetic ticket and transport-key files using production `TicketStore::load`, checking DPAPI plaintext against the fixed synthetic bytes. It does not read the username/password or write/delete fixture files. It reports errors rather than interpreting unavailable or redirected files as success. The fixture remains in place. If the host's ANSI code page cannot represent the profile path losslessly, the production store API cannot address it and the probe fails explicitly.

A PASS proves only that this unpackaged process under the same Windows user could read and decrypt those two particular package-produced synthetic files in that VM. It does not prove real-client access, reverse-direction DPAPI, Windows 11 behavior, cross-user access, credential migration, update/uninstall persistence, race safety against a malicious concurrent user, or voice operation. Reverse direction is not tested: the installed 0.3 package has no read-only external-blob verification entry, and adding one would require changing the package or rewriting the retained fixture.
