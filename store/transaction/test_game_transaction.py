import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import unittest
from unittest import mock
import uuid

import game_transaction
from game_transaction import Conflict, FIXTURE_ROOT, GameTransaction, TARGETS, TransactionError

PAYLOAD = (b'voice overlay', b'voice sdk')


def paths(game):
    return [game.joinpath(*p.split('/')) for p in TARGETS]


def worker(action, game, vault, stop):
    def checkpoint(name):
        if name == stop:
            os._exit(73)
    t = GameTransaction(game, vault, checkpoint)
    if action == 'install':
        t.install(PAYLOAD)
    else:
        t.recover()


class TransactionTests(unittest.TestCase):
    def setUp(self):
        FIXTURE_ROOT.mkdir(parents=True, exist_ok=True)
        self.base = FIXTURE_ROOT / ('test-' + uuid.uuid4().hex)
        self.game = self.base / 'game'
        self.vault = self.base / 'durable-vault'
        self.game.mkdir(parents=True)
        self.vault.mkdir()
        for p in paths(self.game):
            p.parent.mkdir(parents=True, exist_ok=True)
        self.originals = (b'original version', b'original vivox')
        self.set_originals(self.originals)

    def tearDown(self):
        shutil.rmtree(self.base)

    def set_originals(self, values):
        self.originals = values
        for path, value in zip(paths(self.game), values):
            if value is None:
                path.unlink(missing_ok=True)
            else:
                path.write_bytes(value)

    def contents(self):
        return tuple(p.read_bytes() if p.exists() else None for p in paths(self.game))

    def transaction(self, checkpoint=None):
        return GameTransaction(self.game, self.vault, checkpoint)

    def crash(self, action, point):
        cmd = [sys.executable, __file__, '--worker', action, str(self.game), str(self.vault), point]
        env = os.environ.copy()
        env['TEMP'] = env['TMP'] = str(self.base)
        result = subprocess.run(cmd, env=env, capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 73, result.stderr.decode(errors='replace'))

    def test_roundtrip_original_and_absent_combinations(self):
        for originals in ((b'original version', b'original vivox'), (None, b'original vivox'),
                          (b'original version', None), (None, None)):
            with self.subTest(originals=originals):
                self.set_originals(originals)
                t = self.transaction()
                t.install(PAYLOAD)
                self.assertEqual(self.contents(), PAYLOAD)
                self.assertEqual(t.recover(), 'restored')
                self.assertEqual(self.contents(), originals)
                self.assertEqual(t.recover(), 'already-restored')

    def test_process_crash_at_every_install_checkpoint(self):
        for index, point in enumerate(('backups-flushed', 'install-journal', 'install-0', 'install-1', 'installed-journal')):
            with self.subTest(point=point):
                if index:
                    shutil.rmtree(self.vault)
                    self.vault.mkdir()
                self.set_originals((None, b'original vivox'))
                self.crash('install', point)
                result = self.transaction().recover()
                self.assertEqual(result, 'nothing-to-recover' if point == 'backups-flushed' else 'restored')
                self.assertEqual(self.contents(), self.originals)
                self.assertEqual(self.transaction().recover(), 'nothing-to-recover' if point == 'backups-flushed' else 'already-restored')

    def test_process_crash_at_every_restore_checkpoint(self):
        for index, point in enumerate(('restore-journal', 'restore-0', 'restore-1', 'restored-journal')):
            with self.subTest(point=point):
                if index:
                    shutil.rmtree(self.vault)
                    self.vault.mkdir()
                self.set_originals((None, b'original vivox'))
                self.transaction().install(PAYLOAD)
                self.crash('recover', point)
                self.assertEqual(self.transaction().recover(), 'already-restored' if point == 'restored-journal' else 'restored')
                self.assertEqual(self.contents(), self.originals)

    def test_crashes_at_install_publication_boundaries(self):
        points = [f'{label}-{edge}' for label in ('backup-1', 'payload-0', 'payload-1', 'journal-installing',
                  'install-file-0', 'install-file-1', 'journal-installed') for edge in ('before-replace', 'after-replace')]
        for index, point in enumerate(points):
            with self.subTest(point=point):
                if index:
                    shutil.rmtree(self.vault)
                    self.vault.mkdir()
                self.set_originals((None, b'original vivox'))
                self.crash('install', point)
                result = self.transaction().recover()
                no_journal = point.startswith(('backup-', 'payload-')) or point == 'journal-installing-before-replace'
                self.assertEqual(result, 'nothing-to-recover' if no_journal else 'restored')
                self.assertEqual(self.contents(), self.originals)

    def test_crashes_at_restore_publication_boundaries(self):
        points = [f'{label}-{edge}' for label in ('journal-restoring', 'restore-file-1', 'journal-restored')
                  for edge in ('before-replace', 'after-replace')]
        points += ['restore-file-0-before-unlink', 'restore-file-0-after-unlink']
        for index, point in enumerate(points):
            with self.subTest(point=point):
                if index:
                    shutil.rmtree(self.vault)
                    self.vault.mkdir()
                self.set_originals((None, b'original vivox'))
                self.transaction().install(PAYLOAD)
                self.crash('recover', point)
                result = self.transaction().recover()
                self.assertEqual(result, 'already-restored' if point == 'journal-restored-after-replace' else 'restored')
                self.assertEqual(self.contents(), self.originals)

    def test_conflict_blocks_every_restore_write(self):
        self.transaction().install(PAYLOAD)
        paths(self.game)[1].write_bytes(b'external modification')
        with self.assertRaises(Conflict):
            self.transaction().recover()
        self.assertEqual(self.contents(), (PAYLOAD[0], b'external modification'))
        paths(self.game)[1].write_bytes(PAYLOAD[1])
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_external_removal_of_originally_absent_file_is_conflict(self):
        self.set_originals((None, b'original vivox'))
        self.transaction().install(PAYLOAD)
        paths(self.game)[0].unlink()
        with self.assertRaises(Conflict):
            self.transaction().recover()
        self.assertEqual(self.contents(), (None, PAYLOAD[1]))

    def test_corrupt_backup_and_payload_block_all_writes(self):
        self.transaction().install(PAYLOAD)
        j = json.loads((self.vault / 'active.json').read_text())
        folder = self.vault / ('txn-' + j['id'])
        for blob in ('original-1', 'replacement-1'):
            file = folder / blob
            original = file.read_bytes()
            file.write_bytes(b'corrupt')
            with self.assertRaises(Conflict):
                self.transaction().recover()
            self.assertEqual(self.contents(), PAYLOAD)
            file.write_bytes(original)
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_missing_backup_and_invalid_journal_fail_closed(self):
        self.transaction().install(PAYLOAD)
        journal = self.vault / 'active.json'
        raw = journal.read_bytes()
        j = json.loads(raw)
        backup = self.vault / ('txn-' + j['id']) / 'original-1'
        backup.unlink()
        with self.assertRaises((Conflict, TransactionError)):
            self.transaction().recover()
        self.assertEqual(self.contents(), PAYLOAD)
        journal.write_bytes(b'{broken')
        with self.assertRaises(Conflict):
            self.transaction().recover()
        self.assertEqual(self.contents(), PAYLOAD)

    def test_ambiguous_or_invalid_schema_journals_fail_closed(self):
        self.transaction().install(PAYLOAD)
        journal = self.vault / 'active.json'
        raw = journal.read_bytes()
        invalid = (
            raw.replace(b'"schema":1', b'"schema":true'),
            raw.replace(b'"schema":1', b'"schema":1.0'),
            raw.replace(b'"schema":1', b'"schema":2,"schema":1'),
            raw.replace(b'"target":', b'"target":"ambiguous","target":', 1),
        )
        for value in invalid:
            with self.subTest(journal=value):
                self.assertNotEqual(value, raw)
                journal.write_bytes(value)
                with self.assertRaises(Conflict):
                    self.transaction().recover()
                self.assertEqual(self.contents(), PAYLOAD)
                self.assertEqual(journal.read_bytes(), value)
        journal.write_bytes(raw)
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_refuses_second_install_and_preserves_backup(self):
        self.transaction().install(PAYLOAD)
        with self.assertRaises(TransactionError):
            self.transaction().install((b'new1', b'new2'))
        self.assertEqual(self.contents(), PAYLOAD)
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_concurrent_transaction_rejected(self):
        t = self.transaction()
        with t._lock():
            with self.assertRaises(TransactionError):
                self.transaction().recover()
            cmd = [sys.executable, __file__, '--worker', 'recover', str(self.game), str(self.vault), 'never']
            result = subprocess.run(cmd, capture_output=True, timeout=30)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b'transaction already locked', result.stderr)
        self.assertEqual(self.contents(), self.originals)

    def test_hardlinked_target_rejected(self):
        target = paths(self.game)[0]
        target.unlink()
        sibling = self.base / 'other'
        sibling.write_bytes(b'other')
        os.link(sibling, target)
        with self.assertRaises(Conflict):
            self.transaction().install(PAYLOAD)
        self.assertEqual(sibling.read_bytes(), b'other')
        self.assertFalse((self.vault / 'active.json').exists())

    def test_alternate_stream_blocks_install_and_restore(self):
        target = paths(self.game)[1]
        stream = str(target) + ':fixture-metadata'
        with open(stream, 'wb') as f:
            f.write(b'keep metadata')
        with self.assertRaises(Conflict):
            self.transaction().install(PAYLOAD)
        self.assertEqual(self.contents(), self.originals)
        with open(stream, 'rb') as f:
            self.assertEqual(f.read(), b'keep metadata')
        self.assertFalse((self.vault / 'active.json').exists())
        os.remove(stream)
        self.transaction().install(PAYLOAD)
        with open(stream, 'wb') as f:
            f.write(b'new metadata')
        with self.assertRaises(Conflict):
            self.transaction().recover()
        self.assertEqual(self.contents(), PAYLOAD)
        with open(stream, 'rb') as f:
            self.assertEqual(f.read(), b'new metadata')
        os.remove(stream)
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_empty_files_and_stream_enumeration_error(self):
        self.set_originals((b'', b'original vivox'))
        with mock.patch.object(game_transaction._kernel32, 'FindFirstStreamW', return_value=game_transaction.wintypes.HANDLE(-1).value):
            with self.assertRaises(TransactionError):
                self.transaction().install(PAYLOAD)
        self.assertEqual(self.contents(), self.originals)
        self.assertFalse((self.vault / 'active.json').exists())
        self.transaction().install(PAYLOAD)
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_junction_parent_rejected(self):
        target_dir = paths(self.game)[0].parent
        moved = self.base / 'moved'
        target_dir.rename(moved)
        result = subprocess.run(['cmd', '/c', 'mklink', '/J', str(target_dir), str(moved)],
                                capture_output=True, timeout=30)
        if result.returncode:
            self.skipTest('junction creation unavailable')
        try:
            with self.assertRaises(TransactionError):
                self.transaction().install(PAYLOAD)
            self.assertEqual((moved / 'version.dll').read_bytes(), self.originals[0])
            self.assertFalse((self.vault / 'active.json').exists())
        finally:
            target_dir.rmdir()

    def test_install_failure_can_be_recovered(self):
        def fail(point):
            if point == 'install-file-1-before-replace':
                raise PermissionError('simulated locked target')
        with self.assertRaises(PermissionError):
            self.transaction(fail).install(PAYLOAD)
        self.assertEqual(self.contents(), (PAYLOAD[0], self.originals[1]))
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_windows_locked_target_can_be_recovered(self):
        with open(paths(self.game)[1], 'rb'):
            with self.assertRaises(PermissionError):
                self.transaction().install(PAYLOAD)
        self.assertEqual(self.contents(), (PAYLOAD[0], self.originals[1]))
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)

    def test_outside_and_overlapping_fixture_paths_rejected(self):
        with self.assertRaises(TransactionError):
            GameTransaction(FIXTURE_ROOT.parent, self.vault)
        with self.assertRaises(TransactionError):
            GameTransaction(self.game, self.game)
        nested = self.game / 'vault'
        nested.mkdir()
        with self.assertRaises(TransactionError):
            GameTransaction(self.game, nested)

    def test_install_checks_for_change_after_backups(self):
        def mutate(point):
            if point == 'backups-flushed':
                paths(self.game)[1].write_bytes(b'changed')
        with self.assertRaises(Conflict):
            self.transaction(mutate).install(PAYLOAD)
        self.assertEqual(self.contents(), (self.originals[0], b'changed'))
        self.assertFalse((self.vault / 'active.json').exists())

    def test_restore_detects_change_during_operation(self):
        self.transaction().install(PAYLOAD)
        def mutate(point):
            if point == 'restore-0':
                paths(self.game)[1].write_bytes(b'changed')
        with self.assertRaises(Conflict):
            self.transaction(mutate).recover()
        self.assertEqual(self.contents(), (self.originals[0], b'changed'))
        with self.assertRaises(Conflict):
            self.transaction().recover()
        paths(self.game)[1].write_bytes(PAYLOAD[1])
        self.assertEqual(self.transaction().recover(), 'restored')
        self.assertEqual(self.contents(), self.originals)


if __name__ == '__main__':
    if len(sys.argv) > 1 and sys.argv[1] == '--worker':
        worker(*sys.argv[2:])
    else:
        unittest.main(verbosity=2)
