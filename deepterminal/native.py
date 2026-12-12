"""ctypes bindings for DeepTerminal's C++ native core.

The shared library (``libdeepterminal_core.so``) is built by ``./build.sh``
and copied next to this package.  Everything here is a thin, typed wrapper:
the screen engine and the PTY child process live in C++.
"""

from __future__ import annotations

import ctypes
import os
from pathlib import Path

CELL_DATA_SIZE = 8

DT_FLAG_BOLD = 1 << 0
DT_FLAG_ITALIC = 1 << 1
DT_FLAG_UNDERLINE = 1 << 2
DT_FLAG_STRIKE = 1 << 3
DT_FLAG_REVERSE = 1 << 4
DT_FLAG_BLINK = 1 << 5
DT_FLAG_DIM = 1 << 6
DT_FLAG_HIDDEN = 1 << 7

DT_COLOR_DEFAULT = 0
DT_COLOR_ANSI = 1
DT_COLOR_RGB = 2


class DtCell(ctypes.Structure):
    _fields_ = [
        ("data", ctypes.c_char * CELL_DATA_SIZE),
        ("length", ctypes.c_uint8),
        ("width", ctypes.c_uint8),
        ("flags", ctypes.c_uint8),
        ("fg_kind", ctypes.c_uint8),
        ("bg_kind", ctypes.c_uint8),
        ("reserved", ctypes.c_uint8 * 3),
        ("fg", ctypes.c_uint32),
        ("bg", ctypes.c_uint32),
    ]


_library: ctypes.CDLL | None = None


def _candidate_paths() -> list[Path]:
    here = Path(__file__).resolve().parent
    candidates = []
    override = os.environ.get("DEEPTERMINAL_CORE", "").strip()
    if override:
        candidates.append(Path(override).expanduser())
    candidates.extend(
        [
            here / "libdeepterminal_core.so",
            here.parent / "build" / "native" / "libdeepterminal_core.so",
            here.parent / "build" / "libdeepterminal_core.so",
            here.parent / "native" / "libdeepterminal_core.so",
            Path("/usr/local/lib/libdeepterminal_core.so"),
            Path("/usr/lib/libdeepterminal_core.so"),
        ]
    )
    return candidates


def _configure(lib: ctypes.CDLL) -> None:
    cell_ptr = ctypes.POINTER(DtCell)
    lib.dt_screen_new.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_int]
    lib.dt_screen_new.restype = ctypes.c_void_p
    lib.dt_screen_free.argtypes = [ctypes.c_void_p]
    lib.dt_screen_free.restype = None
    lib.dt_screen_feed.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.dt_screen_feed.restype = None
    lib.dt_screen_resize.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.dt_screen_resize.restype = None
    lib.dt_screen_reset.argtypes = [ctypes.c_void_p]
    lib.dt_screen_reset.restype = None
    lib.dt_screen_clear_history.argtypes = [ctypes.c_void_p]
    lib.dt_screen_clear_history.restype = None
    lib.dt_screen_delete_top_lines.argtypes = [ctypes.c_void_p, ctypes.c_int]
    lib.dt_screen_delete_top_lines.restype = ctypes.c_int

    lib.dt_screen_rows.argtypes = [ctypes.c_void_p]
    lib.dt_screen_rows.restype = ctypes.c_int
    lib.dt_screen_columns.argtypes = [ctypes.c_void_p]
    lib.dt_screen_columns.restype = ctypes.c_int
    lib.dt_screen_history_size.argtypes = [ctypes.c_void_p]
    lib.dt_screen_history_size.restype = ctypes.c_int
    lib.dt_screen_scroll_count.argtypes = [ctypes.c_void_p]
    lib.dt_screen_scroll_count.restype = ctypes.c_int
    lib.dt_screen_alt.argtypes = [ctypes.c_void_p]
    lib.dt_screen_alt.restype = ctypes.c_int
    lib.dt_screen_generation.argtypes = [ctypes.c_void_p]
    lib.dt_screen_generation.restype = ctypes.c_uint64

    lib.dt_screen_screen_row.argtypes = [ctypes.c_void_p, ctypes.c_int]
    lib.dt_screen_screen_row.restype = cell_ptr
    lib.dt_screen_history_row.argtypes = [ctypes.c_void_p, ctypes.c_int]
    lib.dt_screen_history_row.restype = cell_ptr
    lib.dt_screen_cell.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.dt_screen_cell.restype = cell_ptr

    lib.dt_screen_cursor.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int),
        ctypes.POINTER(ctypes.c_int),
        ctypes.POINTER(ctypes.c_int),
    ]
    lib.dt_screen_cursor.restype = None
    lib.dt_screen_title.argtypes = [ctypes.c_void_p]
    lib.dt_screen_title.restype = ctypes.c_char_p
    lib.dt_screen_app_cursor.argtypes = [ctypes.c_void_p]
    lib.dt_screen_app_cursor.restype = ctypes.c_int
    lib.dt_screen_mouse_mode.argtypes = [ctypes.c_void_p]
    lib.dt_screen_mouse_mode.restype = ctypes.c_int
    lib.dt_screen_mouse_sgr.argtypes = [ctypes.c_void_p]
    lib.dt_screen_mouse_sgr.restype = ctypes.c_int
    lib.dt_screen_bracketed_paste.argtypes = [ctypes.c_void_p]
    lib.dt_screen_bracketed_paste.restype = ctypes.c_int
    lib.dt_screen_focus_events.argtypes = [ctypes.c_void_p]
    lib.dt_screen_focus_events.restype = ctypes.c_int
    lib.dt_screen_set_mode.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.dt_screen_set_mode.restype = None
    lib.dt_screen_take_bell.argtypes = [ctypes.c_void_p]
    lib.dt_screen_take_bell.restype = ctypes.c_int
    lib.dt_screen_take_reply.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int]
    lib.dt_screen_take_reply.restype = ctypes.c_int

    lib.dt_pty_spawn.argtypes = [
        ctypes.POINTER(ctypes.c_char_p),
        ctypes.c_int,
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_char_p),
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_int,
        ctypes.c_void_p,
        ctypes.c_int,
    ]
    lib.dt_pty_spawn.restype = ctypes.c_void_p
    lib.dt_pty_free.argtypes = [ctypes.c_void_p]
    lib.dt_pty_free.restype = None
    lib.dt_pty_read.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int]
    lib.dt_pty_read.restype = ctypes.c_int
    lib.dt_pty_write.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int]
    lib.dt_pty_write.restype = ctypes.c_int
    lib.dt_pty_resize.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
    lib.dt_pty_resize.restype = ctypes.c_int
    lib.dt_pty_terminate.argtypes = [ctypes.c_void_p]
    lib.dt_pty_terminate.restype = None
    lib.dt_pty_pid.argtypes = [ctypes.c_void_p]
    lib.dt_pty_pid.restype = ctypes.c_int
    lib.dt_pty_alive.argtypes = [ctypes.c_void_p]
    lib.dt_pty_alive.restype = ctypes.c_int
    lib.dt_pty_exited.argtypes = [ctypes.c_void_p]
    lib.dt_pty_exited.restype = ctypes.c_int
    lib.dt_pty_exit_code.argtypes = [ctypes.c_void_p]
    lib.dt_pty_exit_code.restype = ctypes.c_int

    lib.dt_core_version.argtypes = []
    lib.dt_core_version.restype = ctypes.c_char_p
    lib.dt_core_build_info.argtypes = []
    lib.dt_core_build_info.restype = ctypes.c_char_p


def load_library() -> ctypes.CDLL:
    """Load and configure the native shared library (cached)."""
    global _library
    if _library is not None:
        return _library
    attempted = []
    for path in _candidate_paths():
        attempted.append(str(path))
        if not path.exists():
            continue
        try:
            library = ctypes.CDLL(str(path))
        except OSError:
            continue
        _configure(library)
        _library = library
        return library
    raise RuntimeError(
        "DeepTerminal's C++ core is not built.\n"
        "Run ./build.sh in the DeepTerminal checkout "
        "(or set DEEPTERMINAL_CORE=/path/to/libdeepterminal_core.so).\n"
        "Searched:\n  " + "\n  ".join(attempted)
    )


def lib() -> ctypes.CDLL:
    return load_library()


def version() -> str:
    return lib().dt_core_version().decode("ascii", "replace")


def build_info() -> str:
    return lib().dt_core_build_info().decode("utf-8", "replace")
