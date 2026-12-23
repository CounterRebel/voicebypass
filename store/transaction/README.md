# Fixture-only game DLL transaction prototype

The local-development MSIX includes this Python transaction and calls it **only for the fixed disposable fixture** described in `..\DEVELOPMENT.md`. `game_transaction.py` implements `GameTransaction.install((overlay_bytes, vivox_bytes))` and `recover()`. The checked-in source refuses paths outside this checkout's `build\store-transaction-fixtures`; the packaged copy receives that absolute local path through its generated development configuration. It must not be used on a real game. It requires Windows, the build machine's configured Python and an independently retained recovery checkout.

## Behavior

Each game and its vault must be existing, separate directories under the fixture boundary. The two fixed UT4 target paths must have existing parent directories. The caller must exclusively own both trees, provide one unique vault per game, and ensure the game and other writers are not running. A Windows byte-range lock serializes cooperating processes using the same vault only.

Install snapshots exact file bytes or absence, writes and flushes backup and replacement blobs in a new transaction directory in the independent vault, then atomically publishes a journal before changing either target. Same-directory staging files are flushed before atomic replacement. The journal binds the game path, target names, per-file original/absence and replacement SHA-256 digests, and transaction phase. It never uses the MSIX directory for recovery state. Another install is rejected while a transaction is active.

Recovery rejects duplicate JSON object keys and non-integer schema versions, then preflights **both** targets and verifies backup and replacement hashes before any restoration. Fixture file reads reject named alternate data streams rather than discarding them; inability to enumerate streams is an error. This check is path-based and not race-free. An installed transaction requires both targets to match the installed hashes; a mismatch fails closed without restoring either. For an interrupted installation or restoration, each target may match either the recorded original/absence or the replacement, allowing recovery to resume. Each target is checked again immediately before restoring; a detected mismatch stops the operation and leaves the journal and backups. Recovery is idempotent and restores file bytes or absence. An exception after a partial operation is not silently swallowed: call `recover()` after resolving the cause. Completed backups and journal are retained; there is no automatic garbage collection.

## Tests

From the private checkout:

```powershell
New-Item -ItemType Directory -Force build\store-transaction-fixtures | Out-Null
$env:TEMP = (Resolve-Path build\store-transaction-fixtures).Path
$env:TMP = $env:TEMP
$env:PYTHONDONTWRITEBYTECODE = '1'
python store\transaction\test_game_transaction.py
```

Tests create and delete only unique disposable fixture trees. They cover all four original-present/absent combinations; 31 abrupt subprocess exits at phase boundaries and before/after journal, backup, payload, file rename and absent-file deletion operations; repeated recovery; conflicts; damaged/missing recovery files and malformed journals; a real Windows locked target; cooperating cross-process lock exclusion; hardlinks, junctions and path containment; and a simulated write failure. Fault injection cannot prove all OS or hardware failure behavior.

## Important limitations — not production-ready

- This is process-crash recovery under the stated exclusive-owner assumptions, **not proven power-loss safety**. File data is flushed, but directory metadata is not durably flushed and filesystem/volume ordering guarantees have not been established. A hard termination can leave `.ut4voice-*.tmp` files or orphan vault directories; they are not automatically deleted. Low disk, volume loss, system reboot and power-failure scenarios need explicit testing.
- The snapshot and restore preserve **bytes/absence only**, not Windows ACLs, ownership, alternate data streams, timestamps or other metadata. Safe restoration of all relevant metadata is required before actual deployment.
- Hashes detect inconsistent bytes, not malicious tampering: the JSON journal and its vault are not authenticated or protected with a verified ACL. Reparse and hardlink checks are path-based, not race-free handle-based checks; there are check/use races between validation and replacement. The locking protocol does not exclude other vaults or non-cooperating writers and does not check for a running game. During a transition, an external change whose bytes happen to equal an allowed original or replacement cannot be distinguished from an interrupted operation.
- There is a fixture-only client UI and an independent checkout recovery command, but no production recovery service, elevation policy, safe vault selection/ACL provisioning, multi-user coordination, conflict-resolution workflow, update protocol, legacy migration, or package-uninstall integration. Windows uninstall does not automatically invoke this code. An actual Store release must guarantee recovery independently of the package before modifying a game.
- The test boundary is a development safety restriction, not a security sandbox against an adversary modifying repository paths while the tests run. Do not remove it or enable real-game integration until the above issues are designed, implemented and independently validated in disposable Windows environments.
