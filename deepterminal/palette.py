"""Command palette: a fuzzy-searchable list of window actions (Ctrl+Shift+P)."""

from __future__ import annotations

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import (
    QDialog,
    QLineEdit,
    QListWidget,
    QListWidgetItem,
    QVBoxLayout,
)


def score(query: str, haystack: str) -> int:
    """Tiny fuzzy score: substring wins, otherwise all characters in order."""
    q = query.lower().strip()
    h = haystack.lower()
    if not q:
        return 1
    index = h.find(q)
    if index >= 0:
        return 1000 - index
    position = -1
    gaps = 0
    for char in q:
        found = h.find(char, position + 1)
        if found < 0:
            return -1
        gaps += found - position
        position = found
    return max(1, 500 - gaps)


class CommandPalette(QDialog):
    """A small launcher: type, filter, Enter.

    ``actions`` is a list of ``(title, hint, callable)`` tuples.
    """

    def __init__(self, actions, parent=None):
        super().__init__(parent)
        self.setWindowTitle("Command palette")
        self.setModal(True)
        self.resize(480, 360)
        self._actions = list(actions)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 8, 8, 8)
        layout.setSpacing(6)

        self._edit = QLineEdit(self)
        self._edit.setPlaceholderText("Type a command…   Enter runs it, Esc closes")
        layout.addWidget(self._edit)

        self._list = QListWidget(self)
        layout.addWidget(self._list, 1)

        self._edit.textChanged.connect(self._refill)
        self._edit.returnPressed.connect(self._run_current)
        self._list.itemActivated.connect(lambda _item: self._run_current())

        self._refill("")
        self._edit.setFocus()

    # ------------------------------------------------------------------
    def keyPressEvent(self, event) -> None:  # noqa: N802 - Qt naming
        key = event.key()
        if key in (Qt.Key.Key_Down, Qt.Key.Key_Up):
            count = self._list.count()
            if count:
                step = 1 if key == Qt.Key.Key_Down else -1
                self._list.setCurrentRow((self._list.currentRow() + step) % count)
            return
        super().keyPressEvent(event)

    def _refill(self, text: str) -> None:
        self._list.clear()
        ranked = []
        for title, hint, action in self._actions:
            value = score(text, f"{title} {hint}")
            if value > 0:
                ranked.append((value, title, hint, action))
        ranked.sort(key=lambda item: item[0], reverse=True)
        for _value, title, hint, action in ranked[:12]:
            item = QListWidgetItem(f"{title}    {hint}" if hint else title)
            item.setData(Qt.ItemDataRole.UserRole, action)
            self._list.addItem(item)
        if self._list.count():
            self._list.setCurrentRow(0)

    def _run_current(self) -> None:
        item = self._list.currentItem()
        if item is None:
            return
        action = item.data(Qt.ItemDataRole.UserRole)
        self.accept()
        if callable(action):
            action()
