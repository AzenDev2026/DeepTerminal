"""PTY-backed child process, now owned by the C++ native core.

The Qt widget still sees the same ``PtyProcess`` object with ``output`` and
``exited`` signals.  A small timer drains the native reader queue; forking,
``execvpe``, the reader thread, SIGWINCH and process reaping all happen in
C++.
"""

from __future__ import annotations

import ctypes

from PyQt6.QtCore import QObject, QTimer, pyqtSignal

from . import native as _native

READ_CHUNK = 65536
POLL_MS = 4


class PtyProcess(QObject):
    """Run ``argv`` on a pseudo-terminal and stream its output."""

    output = pyqtSignal(bytes)
    exited = pyqtSignal(int)

    def __init__(
        self,
        argv: tuple[str, ...],
        cwd: str,
        env: dict[str, str],
        rows: int,
        columns: int,
        parent: QObject | None = None,
        echo_off: bool = False,
    ) -> None:
        super().__init__(parent)
        self.argv = tuple(argv)
        self.cwd = cwd
        self.env = dict(env)
        self.rows = max(1, rows)
        self.columns = max(1, columns)
        self.echo_off = echo_off
        self.pid: int | None = None
        self._lib = _native.lib()
        self._handle: int | None = None
        self._buffer = ctypes.create_string_buffer(READ_CHUNK)
        self._finished = False
        self._closing = False
        self._poll_timer = QTimer(self)
        self._poll_timer.setInterval(POLL_MS)
        self._poll_timer.timeout.connect(self._poll)

    # -- lifecycle -------------------------------------------------------
    def start(self) -> None:
        """Fork the child onto a fresh PTY and begin draining output."""
        if self._handle:
            return
        argv_values = [argument.encode("utf-8", "surrogateescape") for argument in self.argv]
        argv_array = (ctypes.c_char_p * len(argv_values))(*argv_values)
        env_values = [
            f"{key}={value}".encode("utf-8", "surrogateescape")
            for key, value in self.env.items()
        ]
        env_array = (ctypes.c_char_p * len(env_values))(*env_values) if env_values else None
        error = ctypes.create_string_buffer(512)
        handle = self._lib.dt_pty_spawn(
            argv_array,
            len(argv_values),
            self.cwd.encode("utf-8", "surrogateescape"),
            env_array,
            len(env_values),
            self.rows,
            self.columns,
            1 if self.echo_off else 0,
            error,
            len(error),
        )
        if not handle:
            message = error.value.decode("utf-8", "replace") or "cannot start the shell"
            raise RuntimeError(message)
        self._handle = handle
        self.pid = self._lib.dt_pty_pid(handle)
        self._lib.dt_pty_resize(handle, self.rows, self.columns)
        self._poll_timer.start()

    def _poll(self) -> None:
        handle = self._handle
        if not handle:
            return
        chunks: list[bytes] = []
        # Drain promptly; when the child has exited, collect up to the
        # native queue limit so the last screenful of output is not lost.
        budget = 128 if self._lib.dt_pty_exited(handle) else 4
        for _ in range(budget):
            count = self._lib.dt_pty_read(handle, self._buffer, READ_CHUNK)
            if count <= 0:
                break
            chunks.append(self._buffer.raw[:count])
        if chunks:
            self.output.emit(b"".join(chunks))
            if self._handle != handle:  # a slot may have shut the tab down
                return
        if self._lib.dt_pty_exited(handle):
            code = self._lib.dt_pty_exit_code(handle)
            self._poll_timer.stop()
            self._handle = None
            self.pid = None
            self._finished = True
            if not self._closing:
                self.exited.emit(code)
            self._lib.dt_pty_free(handle)

    def terminate(self) -> None:
        """Hang up the child, then make sure it cannot linger."""
        if self._finished:
            return
        self._closing = True
        self._poll_timer.stop()
        handle = self._handle
        self._handle = None
        self.pid = None
        self._finished = True
        if handle:
            self._lib.dt_pty_terminate(handle)
            self._lib.dt_pty_free(handle)

    def alive(self) -> bool:
        handle = self._handle
        if not handle or self._finished:
            return False
        return bool(self._lib.dt_pty_alive(handle))

    def __del__(self) -> None:  # pragma: no cover - defensive
        try:
            self.terminate()
        except Exception:
            pass

    # -- io --------------------------------------------------------------
    def write(self, data: bytes) -> None:
        if not data or not self._handle:
            return
        self._lib.dt_pty_write(self._handle, bytes(data), len(data))

    def resize(self, rows: int, columns: int) -> None:
        """Tell the child the new character grid (SIGWINCH carries it)."""
        self.rows = max(1, int(rows))
        self.columns = max(1, int(columns))
        if self._handle:
            self._lib.dt_pty_resize(self._handle, self.rows, self.columns)
