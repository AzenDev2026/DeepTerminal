"""Terminal emulation backed by DeepTerminal's C++ native core.

This module keeps the small Python-facing surface the Qt view expects
(``TerminalScreen`` cells, scrollback, modes, cursor, ...) but all parsing
and screen state live in ``libdeepterminal_core``.  ``pyte`` is no longer
used.
"""

from __future__ import annotations

import ctypes
from collections import namedtuple
from typing import Callable, Iterator

from . import native as _native

#: pyte-compatible cell object (the view paints these).
Cell = namedtuple(
    "Cell",
    "data width fg bg bold italics underscore strikethrough reverse blink dim hidden",
)
Cursor = namedtuple("Cursor", "x y hidden")

_ANSI_NAMES = ("black", "red", "green", "brown", "blue", "magenta", "cyan", "white")
_CUBE_COMPONENTS = (0, 95, 135, 175, 215, 255)


def _ansi_rgb(index: int) -> tuple[int, int, int]:
    """xterm 256-colour palette entry 16..255 as RGB."""
    if 16 <= index <= 231:
        value = index - 16
        return (
            _CUBE_COMPONENTS[value // 36],
            _CUBE_COMPONENTS[(value % 36) // 6],
            _CUBE_COMPONENTS[value % 6],
        )
    if index >= 232:
        level = 8 + (index - 232) * 10
        return level, level, level
    return 0, 0, 0


def _color_name(kind: int, value: int) -> str:
    if kind == _native.DT_COLOR_DEFAULT:
        return "default"
    if kind == _native.DT_COLOR_ANSI:
        if 0 <= value < 8:
            return _ANSI_NAMES[value]
        if 8 <= value < 16:
            return "bright" + _ANSI_NAMES[value - 8]
        red, green, blue = _ansi_rgb(value)
        return f"{red:02x}{green:02x}{blue:02x}"
    return f"{value & 0xFFFFFF:06x}"


class Line(list):
    """One row of cells; pyte's sparse line exposed as a list + values()."""

    def values(self) -> Iterator[Cell]:
        return iter(self)

    def items(self):  # noqa: ANN201 - pyte compatibility helper
        return enumerate(self)


def _decode_cell(raw) -> Cell:
    length = min(raw.length, _native.CELL_DATA_SIZE)
    text = bytes(raw.data[:length]).decode("utf-8", "replace")
    flags = raw.flags
    return Cell(
        text,
        raw.width,
        _color_name(raw.fg_kind, raw.fg),
        _color_name(raw.bg_kind, raw.bg),
        bool(flags & _native.DT_FLAG_BOLD),
        bool(flags & _native.DT_FLAG_ITALIC),
        bool(flags & _native.DT_FLAG_UNDERLINE),
        bool(flags & _native.DT_FLAG_STRIKE),
        bool(flags & _native.DT_FLAG_REVERSE),
        bool(flags & _native.DT_FLAG_BLINK),
        bool(flags & _native.DT_FLAG_DIM),
        bool(flags & _native.DT_FLAG_HIDDEN),
    )


class _BufferProxy:
    """pyte-like ``screen.buffer``: row index -> Line."""

    def __init__(self, screen: "TerminalScreen") -> None:
        self._screen = screen

    def __getitem__(self, row):
        if isinstance(row, slice):
            indices = range(*row.indices(self._screen.lines))
            return [self._screen.row_cells(index) for index in indices]
        if row < 0:
            row += self._screen.lines
        return self._screen.row_cells(row)

    def __iter__(self) -> Iterator[Line]:
        return self.values()

    def values(self) -> Iterator[Line]:
        for row in range(self._screen.lines):
            yield self._screen.row_cells(row)

    def items(self):
        for row in range(self._screen.lines):
            yield row, self._screen.row_cells(row)

    def __len__(self) -> int:
        return self._screen.lines

    def get(self, row: int, default=None):
        if 0 <= row < self._screen.lines:
            return self._screen.row_cells(row)
        return default


class _HistoryTop:
    """Oldest-first scrollback list exposed by ``screen.history.top``."""

    def __init__(self, screen: "TerminalScreen") -> None:
        self._screen = screen

    def __len__(self) -> int:
        return self._screen.history_size

    def __getitem__(self, index):
        size = self._screen.history_size
        if isinstance(index, slice):
            return [self._screen.history_cells(i) for i in range(*index.indices(size))]
        if index < 0:
            index += size
        return self._screen.history_cells(index)

    def __iter__(self) -> Iterator[Line]:
        for index in range(self._screen.history_size):
            yield self._screen.history_cells(index)

    def clear(self) -> None:
        self._screen.clear_history()


class _HistoryBottom:
    """Kept for pyte API compatibility; DeepTerminal has no bottom history."""

    def __len__(self) -> int:
        return 0

    def __iter__(self) -> Iterator[Line]:
        return iter(())

    def clear(self) -> None:
        return None

    def __bool__(self) -> bool:
        return False


class _HistoryProxy:
    def __init__(self, screen: "TerminalScreen") -> None:
        self.top = _HistoryTop(screen)
        self.bottom = _HistoryBottom()

    @property
    def size(self) -> int:
        return len(self.top)

    @property
    def position(self) -> int:
        return self.size


class ByteStream:
    """Feeds raw PTY bytes into the native screen."""

    def __init__(self, screen: "TerminalScreen") -> None:
        self.screen = screen

    def feed(self, data: bytes | bytearray | memoryview | str) -> None:
        if isinstance(data, str):
            data = data.encode("utf-8", "replace")
        else:
            data = bytes(data)
        self.screen.feed(data)


class TerminalScreen:
    """Cell grid + scrollback in C++; this class is the Python adapter."""

    def __init__(self, columns: int, lines: int, history: int = 5000) -> None:
        self._lib = _native.lib()
        self._handle = self._lib.dt_screen_new(
            max(2, int(columns)), max(1, int(lines)), max(0, int(history))
        )
        if not self._handle:
            raise RuntimeError("could not allocate the native terminal screen")
        self._generation = -1
        self._screen_cache: dict[int, Line] = {}
        self._history_cache: dict[int, Line] = {}
        self._buffer = _BufferProxy(self)
        self._history = _HistoryProxy(self)
        #: Hooks installed by the terminal widget.
        self.on_bell: Callable[[], None] | None = None
        self.on_reply: Callable[[bytes], None] | None = None

    # -- lifecycle -------------------------------------------------------
    def close(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.dt_screen_free(self._handle)
            self._handle = None

    def __del__(self) -> None:  # pragma: no cover - defensive
        try:
            handle = getattr(self, "_handle", None)
            if handle:
                self._lib.dt_screen_free(handle)
                self._handle = None
        except Exception:
            pass

    # -- feeding ---------------------------------------------------------
    def feed(self, data: bytes) -> None:
        if not data or not self._handle:
            return
        self._lib.dt_screen_feed(self._handle, data, len(data))
        self._invalidate()
        self._drain_events()

    def _invalidate(self) -> None:
        self._generation = -1
        self._screen_cache.clear()
        self._history_cache.clear()

    def _refresh_generation(self) -> None:
        if not self._handle:
            return
        generation = self._lib.dt_screen_generation(self._handle)
        if generation != self._generation:
            self._generation = generation
            self._screen_cache.clear()
            self._history_cache.clear()

    def _drain_events(self) -> None:
        bells = self._lib.dt_screen_take_bell(self._handle)
        for _ in range(bells):
            if self.on_bell is not None:
                try:
                    self.on_bell()
                except Exception:
                    pass
        buffer = ctypes.create_string_buffer(4096)
        for _ in range(64):
            length = self._lib.dt_screen_take_reply(self._handle, buffer, len(buffer))
            if length <= 0:
                break
            if self.on_reply is not None:
                try:
                    self.on_reply(bytes(buffer.raw[:length]))
                except Exception:
                    pass
            if length < len(buffer) - 1:
                break

    # -- geometry --------------------------------------------------------
    @property
    def lines(self) -> int:
        return self._lib.dt_screen_rows(self._handle) if self._handle else 0

    @property
    def columns(self) -> int:
        return self._lib.dt_screen_columns(self._handle) if self._handle else 0

    @property
    def history_size(self) -> int:
        return self._lib.dt_screen_history_size(self._handle) if self._handle else 0

    @property
    def history(self) -> _HistoryProxy:
        return self._history

    @property
    def buffer(self) -> _BufferProxy:
        return self._buffer

    # -- cells -----------------------------------------------------------
    def row_cells(self, row: int) -> Line:
        self._refresh_generation()
        cached = self._screen_cache.get(row)
        if cached is not None:
            return cached
        line = Line()
        if self._handle and 0 <= row < self.lines:
            pointer = self._lib.dt_screen_screen_row(self._handle, row)
            if pointer:
                for column in range(self.columns):
                    line.append(_decode_cell(pointer[column]))
        self._screen_cache[row] = line
        return line

    def history_cells(self, index: int) -> Line:
        self._refresh_generation()
        cached = self._history_cache.get(index)
        if cached is not None:
            return cached
        line = Line()
        if self._handle and 0 <= index < self.history_size:
            pointer = self._lib.dt_screen_history_row(self._handle, index)
            if pointer:
                for column in range(self.columns):
                    line.append(_decode_cell(pointer[column]))
        self._history_cache[index] = line
        return line

    def cell(self, row: int, column: int) -> Cell:
        return self.row_cells(row)[column]

    def line_at_fb(self, fb: int) -> Line | None:
        """Line for a frame-buffer index (0 = bottom screen row)."""
        rows = self.lines
        if fb < 0:
            return None
        if fb < rows:
            return self.row_cells(rows - 1 - fb)
        index = fb - rows
        history_size = self.history_size
        if 0 <= index < history_size:
            return self.history_cells(history_size - 1 - index)
        return None

    def text_of_row(self, row: int) -> str:
        return "".join(cell.data for cell in self.row_cells(row))

    # -- state -----------------------------------------------------------
    @property
    def title(self) -> str:
        if not self._handle:
            return ""
        raw = self._lib.dt_screen_title(self._handle)
        return raw.decode("utf-8", "replace") if raw else ""

    @property
    def cursor(self) -> Cursor:
        x = ctypes.c_int(0)
        y = ctypes.c_int(0)
        hidden = ctypes.c_int(0)
        self._lib.dt_screen_cursor(self._handle, ctypes.byref(x), ctypes.byref(y), ctypes.byref(hidden))
        return Cursor(x.value, y.value, bool(hidden.value))

    @property
    def scroll_count(self) -> int:
        return self._lib.dt_screen_scroll_count(self._handle) if self._handle else 0

    @property
    def alt_screen(self) -> bool:
        return bool(self._lib.dt_screen_alt(self._handle)) if self._handle else False

    @property
    def app_cursor(self) -> bool:
        return bool(self._lib.dt_screen_app_cursor(self._handle)) if self._handle else False

    @property
    def mouse_mode(self) -> int:
        return self._lib.dt_screen_mouse_mode(self._handle) if self._handle else 0

    @property
    def mouse_sgr(self) -> bool:
        return bool(self._lib.dt_screen_mouse_sgr(self._handle)) if self._handle else False

    @property
    def bracketed_paste(self) -> bool:
        return bool(self._lib.dt_screen_bracketed_paste(self._handle)) if self._handle else False

    @property
    def focus_events(self) -> bool:
        return bool(self._lib.dt_screen_focus_events(self._handle)) if self._handle else False

    # -- operations ------------------------------------------------------
    def resize(self, lines: int | None = None, columns: int | None = None) -> None:
        new_lines = self.lines if lines is None else max(1, int(lines))
        new_columns = self.columns if columns is None else max(2, int(columns))
        if self._handle and (new_lines, new_columns) != (self.lines, self.columns):
            self._lib.dt_screen_resize(self._handle, new_lines, new_columns)
            self._invalidate()

    def reset(self) -> None:
        if self._handle:
            self._lib.dt_screen_reset(self._handle)
            self._invalidate()

    def clear_history(self) -> None:
        if self._handle:
            self._lib.dt_screen_clear_history(self._handle)
            self._invalidate()

    def delete_top_lines(self, count: int) -> int:
        if not self._handle:
            return 0
        removed = self._lib.dt_screen_delete_top_lines(self._handle, max(0, int(count)))
        self._invalidate()
        return removed

    def set_mode(self, *modes: int, private: bool = False) -> None:
        if not self._handle:
            return
        for mode in modes:
            self._lib.dt_screen_set_mode(self._handle, int(mode), 1)
        self._invalidate()

    def reset_mode(self, *modes: int, private: bool = False) -> None:
        if not self._handle:
            return
        for mode in modes:
            self._lib.dt_screen_set_mode(self._handle, int(mode), 0)
        self._invalidate()


def make_emulator(columns: int, lines: int, history: int) -> tuple[TerminalScreen, ByteStream]:
    """Create a native screen plus the byte stream that feeds it."""
    screen = TerminalScreen(columns, lines, history=history)
    return screen, ByteStream(screen)
