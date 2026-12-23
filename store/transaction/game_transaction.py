"""Fixture-restricted DLL transaction prototype, not wired to the MSIX.

Recovery rolls an interrupted install or restore back to the original bytes.
This prototype is limited to disposable directories under FIXTURE_ROOT.
"""
import contextlib
import ctypes
from ctypes import wintypes
import hashlib
import json
import msvcrt
import os
from pathlib import Path
import stat
import uuid

FIXTURE_ROOT = Path(__file__).resolve().parents[2] / 'build' / 'store-transaction-fixtures'
TARGETS = (
    'Engine/Binaries/Win64/version.dll',
    'UnrealTournament/Plugins/NotForLicensees/Vivox/Binaries/Win64/vivoxsdk_x64.dll',
)
MAX_BYTES = 128 * 1024 * 1024


class TransactionError(Exception):
    pass


class Conflict(TransactionError):
    pass


def _hash(data):
    return hashlib.sha256(data).hexdigest()


class _StreamData(ctypes.Structure):
    _fields_ = [('size', ctypes.c_longlong), ('name', wintypes.WCHAR * 296)]


_kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
_kernel32.FindFirstStreamW.argtypes = [wintypes.LPCWSTR, ctypes.c_int, ctypes.POINTER(_StreamData), wintypes.DWORD]
_kernel32.FindFirstStreamW.restype = wintypes.HANDLE
_kernel32.FindNextStreamW.argtypes = [wintypes.HANDLE, ctypes.POINTER(_StreamData)]
_kernel32.FindNextStreamW.restype = wintypes.BOOL
_kernel32.FindClose.argtypes = [wintypes.HANDLE]
_kernel32.FindClose.restype = wintypes.BOOL


def _check_streams(path):
    data = _StreamData()
    handle = _kernel32.FindFirstStreamW(str(path), 0, ctypes.byref(data), 0)
    if handle == wintypes.HANDLE(-1).value:
        raise TransactionError('cannot enumerate file streams: ' + str(path)) from ctypes.WinError(ctypes.get_last_error())
    try:
        while True:
            if data.name != '::$DATA':
                raise Conflict('alternate data stream rejected: ' + str(path))
            if not _kernel32.FindNextStreamW(handle, ctypes.byref(data)):
                error = ctypes.get_last_error()
                if error != 38:
                    raise TransactionError('cannot enumerate file streams: ' + str(path)) from ctypes.WinError(error)
                break
    finally:
        if not _kernel32.FindClose(handle):
            raise TransactionError('cannot close stream enumeration: ' + str(path)) from ctypes.WinError(ctypes.get_last_error())


def _is_reparse(st):
    return bool(getattr(st, 'st_file_attributes', 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT)


def _check_path(path, root, leaf_missing=False):
    """Reject symlinks/junctions at every existing path component."""
    path, root = Path(os.path.abspath(path)), Path(os.path.abspath(root))
    try:
        rel = path.relative_to(root)
    except ValueError:
        raise TransactionError('path is outside the fixture boundary')
    # Check all ancestors as well, including the fixture root itself.
    parts = list(root.parents)[::-1] + [root] + [root / Path(*rel.parts[:i]) for i in range(1, len(rel.parts) + 1)]
    for i, part in enumerate(parts):
        try:
            info = os.lstat(part)
        except FileNotFoundError:
            if leaf_missing and i == len(parts) - 1:
                return
            raise TransactionError('missing path component: ' + str(part))
        if _is_reparse(info) or stat.S_ISLNK(info.st_mode):
            raise TransactionError('reparse point rejected: ' + str(part))
        if i < len(parts) - 1 and not stat.S_ISDIR(info.st_mode):
            raise TransactionError('path component is not a directory: ' + str(part))


def _read_regular(path, missing=False):
    try:
        info = os.lstat(path)
    except FileNotFoundError:
        if missing:
            return None
        raise Conflict('required file missing: ' + str(path))
    if _is_reparse(info) or not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
        raise Conflict('non-regular, linked, or reparse file: ' + str(path))
    if info.st_size > MAX_BYTES:
        raise TransactionError('file exceeds size limit: ' + str(path))
    _check_streams(path)
    with open(path, 'rb') as f:
        data = f.read(MAX_BYTES + 1)
    if len(data) > MAX_BYTES:
        raise TransactionError('file exceeds size limit: ' + str(path))
    return data


def _durable_write(path, data, checkpoint=lambda name: None, label='write'):
    """Create/replace via a flushed, same-directory file; does not flush directory metadata."""
    path = Path(path)
    temp = path.parent / ('.ut4voice-' + uuid.uuid4().hex + '.tmp')
    try:
        with open(temp, 'xb') as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        checkpoint(label + '-before-replace')
        os.replace(temp, path)
        checkpoint(label + '-after-replace')
    finally:
        try:
            temp.unlink()
        except FileNotFoundError:
            pass


def _json_bytes(obj):
    return json.dumps(obj, sort_keys=True, separators=(',', ':')).encode('utf-8')


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError('duplicate journal key')
        result[key] = value
    return result


class GameTransaction:
    """Single-game, single-owner prototype; paths must be disposable fixtures.

    Call install once, then recover to restore originals. A journal left by a
    killed process can be passed to recover in another process. No game code
    should run concurrently. Untrusted users must not be able to modify paths.
    """
    def __init__(self, game, vault, checkpoint=None):
        self.game = Path(os.path.abspath(game))
        self.vault = Path(os.path.abspath(vault))
        self.checkpoint = checkpoint or (lambda name: None)
        _check_path(FIXTURE_ROOT, FIXTURE_ROOT)
        _check_path(self.game, FIXTURE_ROOT)
        _check_path(self.vault, FIXTURE_ROOT)
        if self.game == self.vault or self.game in self.vault.parents or self.vault in self.game.parents:
            raise TransactionError('game and vault must be separate trees')
        if not self.game.is_dir() or not self.vault.is_dir():
            raise TransactionError('game and vault must be directories')
        self.journal = self.vault / 'active.json'

    @contextlib.contextmanager
    def _lock(self):
        _check_path(self.vault, FIXTURE_ROOT)
        lock = self.vault / 'transaction.lock'
        _check_path(lock, FIXTURE_ROOT, leaf_missing=True)
        if lock.exists():
            info = os.lstat(lock)
            if _is_reparse(info) or not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
                raise Conflict('invalid transaction lock')
        with open(lock, 'a+b') as f:
            f.seek(0, os.SEEK_END)
            if f.tell() == 0:
                f.write(b'0')
                f.flush()
                os.fsync(f.fileno())
            f.seek(0)
            try:
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as exc:
                raise TransactionError('transaction already locked') from exc
            try:
                yield
            finally:
                f.seek(0)
                msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)

    def _target(self, index):
        target = self.game.joinpath(*TARGETS[index].split('/'))
        _check_path(target, FIXTURE_ROOT, leaf_missing=True)
        return target

    def _write_journal(self, journal):
        _check_path(self.journal, FIXTURE_ROOT, leaf_missing=True)
        _durable_write(self.journal, _json_bytes(journal), self.checkpoint, 'journal-' + journal['state'])

    def _load(self):
        _check_path(self.journal, FIXTURE_ROOT, leaf_missing=True)
        raw = _read_regular(self.journal, missing=True)
        if raw is None:
            return None
        try:
            j = json.loads(raw.decode('utf-8'), object_pairs_hook=_unique_object)
            if (not isinstance(j, dict) or set(j) != {'schema', 'game', 'id', 'state', 'files'} or
                type(j['schema']) is not int or j['schema'] != 1 or
                j['game'] != str(self.game) or j['state'] not in ('installing', 'installed', 'restoring', 'restored') or
                len(j['id']) != 32 or uuid.UUID(hex=j['id']).hex != j['id'] or
                not isinstance(j['files'], list) or len(j['files']) != len(TARGETS)):
                raise ValueError()
            for i, entry in enumerate(j['files']):
                if (set(entry) != {'target', 'original', 'replacement'} or entry['target'] != TARGETS[i] or
                    (entry['original'] is not None and not _valid_hash(entry['original'])) or
                    not _valid_hash(entry['replacement'])):
                    raise ValueError()
        except (ValueError, KeyError, TypeError, UnicodeError) as exc:
            raise Conflict('invalid or mismatched journal') from exc
        return j

    def _blob(self, j, name, expected):
        path = self.vault / ('txn-' + j['id']) / name
        _check_path(path, FIXTURE_ROOT)
        data = _read_regular(path)
        if _hash(data) != expected:
            raise Conflict('durable backup or payload is corrupt: ' + str(path))
        return data

    def _preflight(self, j, mode):
        snapshots = []
        for i, entry in enumerate(j['files']):
            original = None if entry['original'] is None else self._blob(j, f'original-{i}', entry['original'])
            replacement = self._blob(j, f'replacement-{i}', entry['replacement'])
            current = _read_regular(self._target(i), missing=True)
            current_hash = None if current is None else _hash(current)
            allowed = (entry['replacement'],) if mode == 'installed' else (entry['original'], entry['replacement'])
            if current_hash not in allowed:
                raise Conflict('game file has unexpected contents: ' + TARGETS[i])
            snapshots.append((original, replacement, current_hash))
        return snapshots

    def install(self, replacements):
        if len(replacements) != len(TARGETS) or any(not isinstance(x, bytes) or len(x) > MAX_BYTES for x in replacements):
            raise TransactionError('expected two bounded byte payloads')
        with self._lock():
            old = self._load()
            if old and old['state'] != 'restored':
                raise TransactionError('existing transaction requires recovery first')
            originals = [_read_regular(self._target(i), missing=True) for i in range(len(TARGETS))]
            j = {'schema': 1, 'game': str(self.game), 'id': uuid.uuid4().hex, 'state': 'installing', 'files': []}
            folder = self.vault / ('txn-' + j['id'])
            folder.mkdir()
            for i, original in enumerate(originals):
                if original is not None:
                    _durable_write(folder / f'original-{i}', original, self.checkpoint, f'backup-{i}')
                _durable_write(folder / f'replacement-{i}', replacements[i], self.checkpoint, f'payload-{i}')
                j['files'].append({'target': TARGETS[i], 'original': None if original is None else _hash(original), 'replacement': _hash(replacements[i])})
            self.checkpoint('backups-flushed')
            # Detect changes between initial snapshot and journal publication.
            for i, original in enumerate(originals):
                if _read_regular(self._target(i), missing=True) != original:
                    raise Conflict('game changed while preparing backups')
            self._write_journal(j)
            self.checkpoint('install-journal')
            self._preflight(j, 'transition')
            for i, original in enumerate(originals):
                target = self._target(i)
                if _read_regular(target, missing=True) != original:
                    raise Conflict('game changed before install: ' + TARGETS[i])
                _durable_write(target, replacements[i], self.checkpoint, f'install-file-{i}')
                self.checkpoint(f'install-{i}')
            j['state'] = 'installed'
            self._write_journal(j)
            self.checkpoint('installed-journal')

    def recover(self):
        with self._lock():
            j = self._load()
            if j is None:
                return 'nothing-to-recover'
            if j['state'] == 'restored':
                self._verify_restored(j)
                return 'already-restored'
            snapshots = self._preflight(j, j['state'])
            if j['state'] != 'restoring':
                j['state'] = 'restoring'
                self._write_journal(j)
                self.checkpoint('restore-journal')
            for i, (original, replacement, previous_hash) in enumerate(snapshots):
                target = self._target(i)
                current = _read_regular(target, missing=True)
                current_hash = None if current is None else _hash(current)
                if current_hash != previous_hash:
                    raise Conflict('game changed before restore: ' + TARGETS[i])
                original_hash = j['files'][i]['original']
                if current_hash != original_hash:
                    if original is None:
                        self.checkpoint(f'restore-file-{i}-before-unlink')
                        target.unlink()
                        self.checkpoint(f'restore-file-{i}-after-unlink')
                    else:
                        _durable_write(target, original, self.checkpoint, f'restore-file-{i}')
                self.checkpoint(f'restore-{i}')
            self._verify_restored(j)
            j['state'] = 'restored'
            self._write_journal(j)
            self.checkpoint('restored-journal')
            return 'restored'

    def _verify_restored(self, j):
        for i, entry in enumerate(j['files']):
            if entry['original'] is not None:
                self._blob(j, f'original-{i}', entry['original'])
            current = _read_regular(self._target(i), missing=True)
            if (None if current is None else _hash(current)) != entry['original']:
                raise Conflict('restored game file has unexpected contents: ' + TARGETS[i])


def _valid_hash(value):
    return isinstance(value, str) and len(value) == 64 and all(c in '0123456789abcdef' for c in value)
