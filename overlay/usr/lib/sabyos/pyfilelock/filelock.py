"""Small filelock.FileLock replacement for Proton scripts (sabyOS Hotfix 63).

Proton and GE-Proton start with "from filelock import FileLock" and use
"with FileLock(path, timeout=-1):" around the prefix and dist locks.
Debian 12 does not always have python3-filelock, so direct Proton starts
stopped with ModuleNotFoundError before any game process started.
sabyos-steam-free adds this folder to PYTHONPATH. The API used by Proton
is the same: FileLock(path, timeout=-1), acquire(), release(), and the
context manager.
"""
import fcntl
import os
import time


class Timeout(Exception):
    """Raised when the lock is not free before the timeout."""


class FileLock:
    def __init__(self, lock_file, timeout=-1, **kwargs):
        self.lock_file = lock_file
        self.timeout = timeout
        self._fd = None

    def acquire(self, timeout=None, poll_interval=0.05):
        if timeout is not None:
            self.timeout = timeout
        folder = os.path.dirname(os.path.abspath(self.lock_file))
        if folder:
            os.makedirs(folder, exist_ok=True)
        fd = os.open(self.lock_file, os.O_RDWR | os.O_CREAT, 0o644)
        deadline = None
        if self.timeout is not None and self.timeout >= 0:
            deadline = time.monotonic() + self.timeout
        while True:
            try:
                fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
                self._fd = fd
                return self
            except OSError:
                if deadline is not None and time.monotonic() >= deadline:
                    os.close(fd)
                    raise Timeout(self.lock_file)
                time.sleep(poll_interval)

    def release(self):
        fd = self._fd
        if fd is not None:
            self._fd = None
            try:
                fcntl.flock(fd, fcntl.LOCK_UN)
            finally:
                os.close(fd)

    def __enter__(self):
        return self.acquire()

    def __exit__(self, exc_type, exc_value, traceback):
        self.release()
        return False

    def __del__(self):
        try:
            self.release()
        except Exception:
            pass
