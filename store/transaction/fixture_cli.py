"""Development-only activation/recovery entry point for one disposable fixture."""
import argparse
import os
from pathlib import Path
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import game_transaction as tx

try:
    import fixture_config
except ModuleNotFoundError as e:
    if e.name != 'fixture_config':
        raise
else:
    tx.FIXTURE_ROOT = Path(fixture_config.FIXTURE_ROOT)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('action', choices=('activate', 'restore'))
    parser.add_argument('--payload-dir', type=Path)
    args = parser.parse_args()
    base = tx.FIXTURE_ROOT / 'demo'
    game = base / 'game'
    vault = base / 'independent-vault'
    marker = base / 'FIXTURE-ONLY.txt'
    tx._check_path(marker, tx.FIXTURE_ROOT)
    if tx._read_regular(marker) != b'UT4-VOICE-DISPOSABLE-FIXTURE-ONLY\n':
        raise tx.TransactionError('fixture marker is missing or invalid')
    transaction = tx.GameTransaction(game, vault)
    if args.action == 'restore':
        print(transaction.recover())
    else:
        if args.payload_dir is None:
            parser.error('activate requires --payload-dir')
        replacements = tuple(tx._read_regular(args.payload_dir / name) for name in ('version.dll', 'vivoxsdk_x64.dll'))
        transaction.install(replacements)
        print('fixture activated; restore before removing independent recovery tools')
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main())
    except (OSError, tx.TransactionError) as error:
        print('fixture operation failed: ' + str(error), file=sys.stderr)
        sys.exit(1)
