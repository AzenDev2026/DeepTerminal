"""Main window: tabbed terminals, settings, shortcuts, split view."""

from __future__ import annotations

import platform
from importlib.metadata import version as package_version

from PyQt6.QtCore import QEvent, QPoint, Qt, QTimer
from PyQt6.QtGui import QCursor, QKeySequence, QShortcut
from PyQt6.QtWidgets import (
    QInputDialog,
    QLabel,
    QMainWindow,
    QMenu,
    QMessageBox,
    QSplitter,
    QTabBar,
    QTabWidget,
    QToolButton,
)

from .config import APP_NAME, APP_VERSION, Config
from .find_dialog import FindDialog
from .settings_dialog import SettingsDialog
from .shells import ShellError, resolve_profile
from .view import TerminalView

#: Screen-edge strip (px) that reveals the tab bar in immersive mode.
IMMERSIVE_EDGE = 6


class MainWindow(QMainWindow):
    """DeepTerminal main window.

    The central widget is a splitter tree of tab panes, Konsole style:
    every pane is a QTabWidget holding terminal views. Split the focused
    pane left/right (Ctrl+Shift+E) or top/bottom (Ctrl+Shift+O); closing
    every tab of a pane removes the pane again.
    """

    def __init__(self, config: Config | None = None, shell_key: str | None = None, working_dir: str | None = None) -> None:
        super().__init__()
        self.config = config if config is not None else Config()
        if working_dir:
            self.config.set("working_dir", working_dir)
        self.default_shell = shell_key or self.config.get_str("shell")
        self._find_dialog: FindDialog | None = None
        self._renamed_tabs: set[TerminalView] = set()
        self._hover_tab: int = -1
        self._hover_bar: QTabBar | None = None
        self._immersive = False
        self._hot_views: set[TerminalView] = set()
        self._focused_view: TerminalView | None = None

        # Split view state: panes are QTabWidgets inside a QSplitter tree.
        self._panes: list[QTabWidget] = []
        self._view_pane: dict[TerminalView, QTabWidget] = {}
        self._tab_bars: set[QTabBar] = set()
        self._root_tabs = self._make_tab_widget(primary=True)
        self._panes.append(self._root_tabs)
        self.splitter = QSplitter(Qt.Orientation.Horizontal)
        self.splitter.setObjectName("splitView")
        self.splitter.setChildrenCollapsible(False)
        self.splitter.setHandleWidth(2)
        self.splitter.addWidget(self._root_tabs)

        self.setWindowTitle(APP_NAME)
        self.resize(1080, 700)
        geometry = self.config.geometry()
        if geometry:
            self.restoreGeometry(geometry)

        self._build_ui()
        self._install_shortcuts()
        self._apply_chrome()
        self._build_immersive_hint()
        if self.new_tab() is None and self.default_shell != "bash":
            # Do not leave an empty window when the saved shell disappears.
            self.default_shell = "bash"
            self.new_tab("bash")

    @property
    def tabs(self) -> QTabWidget:
        """Tab widget of the focused pane (compatibility accessor)."""
        return self._active_tabs()

    # -- panes -----------------------------------------------------------
    def _active_tabs(self) -> QTabWidget:
        """The pane that currently owns focus (or the first with a tab)."""
        view = self._focused_view
        if view is not None:
            pane = self._view_pane.get(view)
            if pane is not None and pane in self._panes:
                return pane
        for pane in self._panes:
            if pane.count() > 0:
                return pane
        return self._panes[0] if self._panes else self._root_tabs

    def _make_tab_widget(self, primary: bool = False) -> QTabWidget:
        tabs = QTabWidget()
        tabs.setTabsClosable(False)
        tabs.setMovable(True)
        tabs.setDocumentMode(True)
        tabs.setUsesScrollButtons(True)
        tabs.tabBar().setElideMode(Qt.TextElideMode.ElideMiddle)
        tabs.tabCloseRequested.connect(lambda index, w=tabs: self.close_tab(index, w))
        tabs.currentChanged.connect(lambda index, w=tabs: self._on_tab_changed(index, w))
        tabs.tabBar().installEventFilter(self)
        tabs.tabBar().setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        tabs.tabBar().customContextMenuRequested.connect(self._tab_menu)
        self._tab_bars.add(tabs.tabBar())
        if primary:
            settings_button = QToolButton()
            settings_button.setObjectName("tabTool")
            settings_button.setText("⚙")
            settings_button.setCursor(Qt.CursorShape.PointingHandCursor)
            settings_button.setToolTip("Settings (Ctrl+,)")
            settings_button.clicked.connect(self.open_settings)
            tabs.setCornerWidget(settings_button, Qt.Corner.TopLeftCorner)

            self.new_button = QToolButton()
            self.new_button.setObjectName("tabPlus")
            self.new_button.setText("＋")
            self.new_button.setCursor(Qt.CursorShape.PointingHandCursor)
            self.new_button.setPopupMode(QToolButton.ToolButtonPopupMode.InstantPopup)
            self.new_button.setToolTip("New tab (Ctrl+Shift+T)")
            self.new_button.setMenu(self._build_new_menu())
            tabs.setCornerWidget(self.new_button, Qt.Corner.TopRightCorner)
        return tabs

    def _remove_pane(self, tabs: QTabWidget) -> None:
        """Remove an emptied pane, flattening now-single-child splitters."""
        self._panes.remove(tabs)
        self._tab_bars.discard(tabs.tabBar())
        container = tabs.parentWidget()
        if isinstance(container, QSplitter):
            tabs.setParent(None)  # detaches it from the splitter
            tabs.deleteLater()
            if container.count() == 1 and container is not self.splitter:
                lone = container.widget(0)
                parent = container.parentWidget()
                index = parent.indexOf(container)
                lone.setParent(None)
                parent.insertWidget(index, lone)
                container.deleteLater()
        else:
            tabs.deleteLater()
        # Move focus to a surviving terminal view.
        for pane in self._panes:
            view = pane.currentWidget()
            if isinstance(view, TerminalView):
                view.setFocus()
                self._focused_view = view
                break

    def split_view(self, orientation: Qt.Orientation) -> None:
        """Split the focused pane: a second terminal beside/below it."""
        tabs = self._active_tabs()
        new_tabs = self._make_tab_widget()
        self._panes.append(new_tabs)
        container = tabs.parentWidget() if isinstance(tabs.parentWidget(), QSplitter) else self.splitter
        if container.count() == 1:
            # A lone child can simply re-orient the existing splitter.
            container.setOrientation(orientation)
            container.addWidget(new_tabs)
        elif container.orientation() == orientation:
            container.addWidget(new_tabs)
        else:
            # The focused pane lives in a splitter of the other direction:
            # nest a new splitter around it (Konsole behaviour).
            index = container.indexOf(tabs)
            nested = QSplitter(orientation)
            nested.setObjectName("splitView")
            nested.setChildrenCollapsible(False)
            nested.setHandleWidth(2)
            nested.addWidget(tabs)  # reparenting detaches it from container
            nested.addWidget(new_tabs)
            container.insertWidget(index, nested)
            container.setStretchFactor(index, 1)
        container.setSizes([1] * container.count())
        self.new_tab(self.default_shell, new_tabs)
        self._update_status()

    # -- ui --------------------------------------------------------------
    def _build_ui(self) -> None:
        self.setCentralWidget(self.splitter)
        self.status_label = QLabel("")
        self.status_label.setObjectName("statusLabel")
        self.statusBar().addWidget(self.status_label)
        self.statusBar().setSizeGripEnabled(False)
        self._status_timer = QTimer(self)
        self._status_timer.setSingleShot(True)
        self._status_timer.setInterval(2400)
        self._status_timer.timeout.connect(self._update_status)

    def _show_status(self, message: str) -> None:
        """Show a short-lived hint such as “Copied 120 lines”."""
        self.status_label.setText(message)
        self._status_timer.start()

    def _build_new_menu(self) -> QMenu:
        menu = QMenu(self)
        menu.addAction("PowerShell 7", lambda: self.new_tab("pwsh"))
        menu.addAction("Bash", lambda: self.new_tab("bash"))
        menu.addAction("Custom command…", lambda: self.new_tab("custom"))
        menu.addSeparator()
        menu.addAction("Split view: left/right (Ctrl+Shift+E)", lambda: self.split_view(Qt.Orientation.Horizontal))
        menu.addAction("Split view: top/bottom (Ctrl+Shift+O)", lambda: self.split_view(Qt.Orientation.Vertical))
        menu.addSeparator()
        menu.addAction("Settings…", self.open_settings)
        menu.addAction("About DeepTerminal", self.show_about)
        return menu

    def _apply_chrome(self) -> None:
        theme = self.config.theme()
        self.setStyleSheet(
            f"""
            QMainWindow {{ background: {theme['window_bg']}; }}
            QTabWidget::pane {{
                border: none;
                background: {theme['window_bg']};
                border-radius: 12px;
                margin: 0 8px 8px 8px;
            }}
            QTabBar {{ background: {theme['window_bg']}; }}
            QTabBar::tab {{
                background: transparent;
                color: {theme['tab_fg']};
                padding: 7px 8px 7px 14px;
                border: none;
                border-top-left-radius: 8px;
                border-top-right-radius: 8px;
                border-bottom: 2px solid transparent;
                min-width: 90px;
            }}
            QTabBar::tab:selected {{
                color: {theme['tab_active_fg']};
                background: {theme['bg']};
                border-top-left-radius: 8px;
                border-top-right-radius: 8px;
                border-bottom: 2px solid {theme['accent']};
            }}
            QTabBar::tab:hover:!selected {{ background: {theme['border']}; }}
            QToolButton#tabClose {{
                background: transparent;
                color: {theme['tab_fg']};
                border: none;
                border-radius: 4px;
                padding: 0;
                font-weight: 600;
            }}
            QToolButton#tabClose:hover {{
                background: {theme['border']};
                color: {theme['tab_active_fg']};
            }}
            QToolButton#tabTool, QToolButton#tabPlus {{
                background: transparent;
                color: {theme['tab_fg']};
                border: none;
                border-radius: 6px;
                padding: 0 10px;
                font-weight: 600;
            }}
            QToolButton#tabTool:hover, QToolButton#tabPlus:hover {{
                background: {theme['border']};
                color: {theme['tab_active_fg']};
            }}
            QSplitter#splitView::handle {{
                background: {theme['border']};
            }}
            QSplitter#splitView::handle:hover, QSplitter#splitView::handle:pressed {{
                background: {theme['accent']};
            }}
            QStatusBar {{
                background: {theme['window_bg']};
                color: {theme['tab_fg']};
                border-top: 1px solid {theme['border']};
            }}
            QStatusBar::item {{ border: none; }}
            QMenu {{
                background: {theme['window_bg']};
                color: {theme['fg']};
                border: 1px solid {theme['border']};
                border-radius: 8px;
                padding: 4px;
            }}
            QMenu::item {{ padding: 6px 24px 6px 12px; border-radius: 6px; }}
            QMenu::item:selected {{ background: {theme['accent']}; color: #ffffff; }}
            QMenu::separator {{ height: 1px; background: {theme['border']}; margin: 4px 8px; }}
            """
        )

    def _build_immersive_hint(self) -> None:
        """Small toast shown once when immersive mode starts."""
        self._immersive_hint = QLabel(self)
        self._immersive_hint.setObjectName("immersiveHint")
        self._immersive_hint.setText("Immersive mode · F11 to exit · move the mouse to the top edge for tabs")
        self._immersive_hint.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._immersive_hint.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents, True)
        self._immersive_hint.setStyleSheet(
            "QLabel#immersiveHint {"
            " background: rgba(0, 0, 0, 185);"
            " color: #e8e8e8;"
            " border: 1px solid #3a3a3a;"
            " border-radius: 16px;"
            " padding: 8px 20px;"
            " font-size: 13px;"
            "}"
        )
        self._immersive_hint.hide()
        self._hint_timer = QTimer(self)
        self._hint_timer.setSingleShot(True)
        self._hint_timer.setInterval(3000)
        self._hint_timer.timeout.connect(self._immersive_hint.hide)

    def _install_shortcuts(self) -> None:
        QShortcut(QKeySequence("Ctrl+Shift+T"), self, activated=self.new_tab)
        QShortcut(QKeySequence("Ctrl+W"), self, activated=self.close_current_tab)
        QShortcut(QKeySequence("Ctrl+Tab"), self, activated=lambda: self.cycle_tab(1))
        QShortcut(QKeySequence("Ctrl+Shift+Tab"), self, activated=lambda: self.cycle_tab(-1))
        QShortcut(QKeySequence("Ctrl+,"), self, activated=self.open_settings)
        QShortcut(QKeySequence("Ctrl+Shift+F"), self, activated=self.open_find)
        QShortcut(QKeySequence("Ctrl+Shift+E"), self, activated=lambda: self.split_view(Qt.Orientation.Horizontal))
        QShortcut(QKeySequence("Ctrl+Shift+O"), self, activated=lambda: self.split_view(Qt.Orientation.Vertical))
        QShortcut(QKeySequence("F11"), self, activated=self.toggle_immersive)
        QShortcut(QKeySequence("Shift+F11"), self, activated=self.toggle_fullscreen)

    # -- tabs ------------------------------------------------------------
    def new_tab(self, shell_key: str | None = None, tabs: QTabWidget | None = None) -> TerminalView | None:
        try:
            profile = resolve_profile(self.config, shell_key or self.default_shell)
        except ShellError as error:
            QMessageBox.warning(self, "Shell unavailable", str(error))
            return None
        target = tabs if tabs is not None else self._active_tabs()
        view = TerminalView(self.config, profile)
        view.title_changed.connect(lambda title, widget=view: self._on_title_changed(widget, title))
        view.restart_requested.connect(lambda widget=view: widget.restart())
        view.find_requested.connect(self.open_find)
        view.size_changed.connect(self._update_status)
        view.copied.connect(
            lambda lines: self._show_status(
                f"Copied {lines} line{'s' if lines != 1 else ''} to clipboard"
            )
        )
        view.installEventFilter(self)
        self._hot_views.add(view)
        self._view_pane[view] = target
        index = target.addTab(view, profile.label)
        target.setTabToolTip(index, f"{profile.label} — {' '.join(profile.argv)}")
        self._install_close_button(view)
        target.setCurrentIndex(index)
        view.setFocus()
        self._focused_view = view
        self._update_status()
        return view

    def _install_close_button(self, view: TerminalView) -> None:
        button = QToolButton()
        button.setObjectName("tabClose")
        button.setText("✕")
        button.setFixedSize(16, 16)
        button.setFocusPolicy(Qt.FocusPolicy.NoFocus)
        button.setCursor(Qt.CursorShape.ArrowCursor)
        button.setToolTip("Close tab (middle-click also works)")
        tabs = self._view_pane.get(view)
        if tabs is None:
            return
        button.clicked.connect(lambda _checked=False, widget=view: self.close_tab(tabs.indexOf(widget), tabs))
        index = tabs.indexOf(view)
        tabs.tabBar().setTabButton(index, QTabBar.ButtonPosition.RightSide, button)
        self._refresh_close_buttons()

    def _refresh_close_buttons(self) -> None:
        """Show the close button on the active tab and the hovered tab."""
        for tabs in self._panes:
            bar = tabs.tabBar()
            current = tabs.currentIndex()
            hover = self._hover_tab if bar is self._hover_bar else -1
            for index in range(tabs.count()):
                button = bar.tabButton(index, QTabBar.ButtonPosition.RightSide)
                if button is None:
                    continue
                button.setVisible(index == current or index == hover)

    def close_tab(self, index: int, tabs: QTabWidget | None = None) -> None:
        if tabs is None:
            tabs = self._active_tabs()
        if index < 0 or index >= tabs.count():
            return
        view = tabs.widget(index)
        if isinstance(view, TerminalView):
            view.shutdown()
            view.removeEventFilter(self)
            self._hot_views.discard(view)
            self._renamed_tabs.discard(view)
            self._view_pane.pop(view, None)
            if self._focused_view is view:
                self._focused_view = None
        tabs.removeTab(index)
        if isinstance(view, TerminalView):
            view.deleteLater()
        if tabs.count() == 0:
            if len(self._panes) == 1:
                self.close()
                return
            self._remove_pane(tabs)
        self._update_status()

    def close_current_tab(self) -> None:
        tabs = self._active_tabs()
        if tabs.count() > 0:
            self.close_tab(tabs.currentIndex(), tabs)

    def cycle_tab(self, delta: int) -> None:
        tabs = self._active_tabs()
        count = tabs.count()
        if count > 1:
            tabs.setCurrentIndex((tabs.currentIndex() + delta) % count)

    def _rename_tab(self, index: int, tabs: QTabWidget | None = None) -> None:
        tabs = tabs if tabs is not None else self._active_tabs()
        current = tabs.tabText(index)
        name, accepted = QInputDialog.getText(self, "Rename Tab", "Tab name:", text=current)
        if accepted and name.strip() != "":
            tabs.setTabText(index, name.strip())
            view = tabs.widget(index)
            if isinstance(view, TerminalView):
                self._renamed_tabs.add(view)

    def _tab_menu(self, point) -> None:
        bar = self.sender()
        tabs = bar.parentWidget() if isinstance(bar, QTabBar) else self._active_tabs()
        index = bar.tabAt(point)
        if index < 0:
            return
        menu = QMenu(self)
        menu.addAction("Rename…", lambda: self._rename_tab(index, tabs))
        view = tabs.widget(index)
        if isinstance(view, TerminalView):
            if view in self._renamed_tabs:
                menu.addAction("Use shell title", lambda: self._restore_shell_title(view))
            menu.addAction("Restart shell", view.restart)
            menu.addAction("Duplicate tab", lambda: self.new_tab(view.profile.key, tabs))
        menu.addSeparator()
        menu.addAction("Split view: left/right (Ctrl+Shift+E)", lambda: self.split_view(Qt.Orientation.Horizontal))
        menu.addAction("Split view: top/bottom (Ctrl+Shift+O)", lambda: self.split_view(Qt.Orientation.Vertical))
        menu.addSeparator()
        menu.addAction("Close", lambda: self.close_tab(index, tabs))
        menu.exec(bar.mapToGlobal(point))

    def _restore_shell_title(self, view: TerminalView) -> None:
        self._renamed_tabs.discard(view)
        title = getattr(view.emulator, "title", "") or view.profile.label
        tabs = self._view_pane.get(view)
        if tabs is None:
            return
        index = tabs.indexOf(view)
        if index >= 0:
            tabs.setTabText(index, title)
            if tabs.currentIndex() == index:
                self._update_window_title()

    def _on_title_changed(self, view: TerminalView, title: str) -> None:
        tabs = self._view_pane.get(view)
        if tabs is None:
            return
        index = tabs.indexOf(view)
        if index < 0 or view in self._renamed_tabs:
            return
        text = title.strip() or view.profile.label
        tabs.setTabText(index, text)
        if tabs.currentIndex() == index:
            self._update_window_title()

    def _on_tab_changed(self, index: int, tabs: QTabWidget) -> None:
        if self._find_dialog is not None:
            self._find_dialog.close()
            self._find_dialog = None
        view = tabs.widget(index)
        if isinstance(view, TerminalView):
            view.setFocus()
            self._focused_view = view
        self._refresh_close_buttons()
        self._update_window_title()
        self._update_status()

    def _update_window_title(self) -> None:
        tabs = self._active_tabs()
        view = tabs.currentWidget()
        if isinstance(view, TerminalView):
            title = tabs.tabText(tabs.currentIndex()) or view.profile.label
            self.setWindowTitle(f"{title} — {APP_NAME}")
        else:
            self.setWindowTitle(APP_NAME)

    def _update_status(self) -> None:
        count = sum(t.count() for t in self._panes)
        tabs = self._active_tabs()
        view = tabs.currentWidget()
        if isinstance(view, TerminalView):
            text = f"{count} session{'s' if count != 1 else ''} · {view.profile.label} · {view.size_text()}"
        else:
            text = f"{count} sessions"
        if len(self._panes) > 1:
            text += f" · split ×{len(self._panes)}"
        self.status_label.setText(text)

    # -- events ----------------------------------------------------------
    def eventFilter(self, obj, event) -> bool:  # noqa: N802 - Qt naming
        if obj in self._tab_bars:
            event_type = event.type()
            if event_type == QEvent.Type.MouseMove:
                index = obj.tabAt(event.position().toPoint())
                if index != self._hover_tab or obj is not self._hover_bar:
                    self._hover_bar = obj
                    self._hover_tab = index
                    self._refresh_close_buttons()
                if self._immersive:
                    self._hide_tab_bar_when_left(event)
            elif event_type == QEvent.Type.Leave:
                if self._hover_bar is obj:
                    self._hover_bar = None
                    self._hover_tab = -1
                    self._refresh_close_buttons()
                if self._immersive:
                    self._hide_tab_bar_when_left()
            elif event_type == QEvent.Type.MouseButtonPress and event.button() == Qt.MouseButton.MiddleButton:
                index = obj.tabAt(event.position().toPoint())
                if index >= 0:
                    self.close_tab(index, obj.parentWidget())
                    return True
            elif event_type == QEvent.Type.MouseButtonDblClick:
                index = obj.tabAt(event.position().toPoint())
                if index != -1:
                    self._rename_tab(index, obj.parentWidget())
                    return True
        elif obj in self._hot_views:
            if event.type() == QEvent.Type.FocusIn:
                self._focused_view = obj
            elif event.type() == QEvent.Type.MouseMove and self._immersive:
                self._reveal_tab_bar_at_top_edge(event)
        return super().eventFilter(obj, event)

    def closeEvent(self, event) -> None:  # noqa: N802 - Qt naming
        if self._immersive:
            # Restore normal geometry first so closing never saves the
            # fullscreen size as the next launch's window size.
            self._leave_immersive()
        if self._find_dialog is not None:
            self._find_dialog.close()
            self._find_dialog = None
        self.config.save_geometry(bytes(self.saveGeometry()))
        for tabs in self._panes:
            for index in range(tabs.count()):
                view = tabs.widget(index)
                if isinstance(view, TerminalView):
                    view.shutdown()
        self.config.sync()
        super().closeEvent(event)

    # -- actions ---------------------------------------------------------
    def open_find(self) -> None:
        view = self.tabs.currentWidget()
        if not isinstance(view, TerminalView):
            return
        if self._find_dialog is not None:
            if self._find_dialog.view is view and self._find_dialog.isVisible():
                self._find_dialog.raise_()
                self._find_dialog.edit.setFocus()
                return
            self._find_dialog.close()
            self._find_dialog = None
        dialog = FindDialog(view, self)
        dialog.adjustSize()
        position = self.pos() + QPoint(self.width() - dialog.width() - 48, 72)
        dialog.move(position)
        dialog.show()
        self._find_dialog = dialog

    def open_settings(self) -> None:
        dialog = SettingsDialog(self.config, self)
        if dialog.exec() == SettingsDialog.DialogCode.Accepted:
            self.default_shell = self.config.get_str("shell")
            self._apply_chrome()
            for tabs in self._panes:
                for index in range(tabs.count()):
                    view = tabs.widget(index)
                    if isinstance(view, TerminalView):
                        view.apply_settings()
            self._update_status()

    def toggle_fullscreen(self) -> None:
        """Shift+F11: plain fullscreen, keeping the tab bar and frame."""
        if self._immersive:
            return  # F11 handles immersive mode; Shift+F11 only toggles plain fullscreen.
        if self.isFullScreen():
            self.showNormal()
        else:
            self.showFullScreen()

    # -- immersive mode --------------------------------------------------
    def toggle_immersive(self) -> None:
        """F11: frameless fullscreen with no tab bar and no status bar."""
        if self._immersive:
            self._leave_immersive()
        else:
            self._enter_immersive()

    def _enter_immersive(self) -> None:
        self._immersive = True
        self.statusBar().setVisible(False)
        self._set_tab_bar_visible(False)
        self.setWindowFlags(self.windowFlags() | Qt.WindowType.FramelessWindowHint)
        self.showFullScreen()
        self._show_immersive_hint()

    def _leave_immersive(self) -> None:
        self._immersive = False
        self._immersive_hint.hide()
        self.setWindowFlags(self.windowFlags() & ~Qt.WindowType.FramelessWindowHint)
        self.showNormal()
        self._set_tab_bar_visible(True)
        self.statusBar().setVisible(True)

    def _set_tab_bar_visible(self, visible: bool) -> None:
        for tabs in self._panes:
            bar = tabs.tabBar()
            if bar.isVisible() != visible:
                bar.setVisible(visible)

    def _show_immersive_hint(self) -> None:
        self._immersive_hint.adjustSize()
        x = max(0, (self.width() - self._immersive_hint.width()) // 2)
        self._immersive_hint.move(x, 14)
        self._immersive_hint.show()
        self._immersive_hint.raise_()
        self._hint_timer.start()

    def _reveal_tab_bar_at_top_edge(self, event) -> None:
        """While immersive, touching the very top edge reveals the tab bars."""
        if all(tabs.tabBar().isVisible() for tabs in self._panes):
            return
        top = self.frameGeometry().top()
        y = int(event.globalPosition().y())
        if top <= y <= top + IMMERSIVE_EDGE:
            self._set_tab_bar_visible(True)

    def _hide_tab_bar_when_left(self, event=None) -> None:
        """Hide the tab bars again once the pointer moves below them."""
        visible = [tabs for tabs in self._panes if tabs.tabBar().isVisible()]
        if not visible:
            return
        top = self.frameGeometry().top()
        if event is not None:
            # Prefer the event's own global position (reliable on Wayland);
            # QCursor.pos() is the fallback for plain Leave events.
            y = int(event.globalPosition().y())
        else:
            y = QCursor.pos().y()
        if y > top + max(tabs.tabBar().height() for tabs in visible) + 10:
            self._set_tab_bar_visible(False)

    def _shell_versions(self) -> list[tuple[str, str]]:
        """Detect installed shell versions: [(label, version)]."""
        import re
        import shutil
        import subprocess

        result: list[tuple[str, str]] = []

        pwsh = shutil.which("pwsh")
        if pwsh:
            try:
                out = subprocess.run(
                    [pwsh, "--version"], capture_output=True, text=True, timeout=10
                ).stdout.strip()
                version = out.splitlines()[0].strip() if out else "unknown"
            except Exception:
                version = "not found"
        else:
            version = "not found"
        result.append(("PowerShell Core", version))

        bash = shutil.which("bash")
        if bash:
            try:
                out = subprocess.run(
                    [bash, "--version"], capture_output=True, text=True, timeout=10
                ).stdout
                match = re.search(r"version\s+([\d.]+)", out)
                version = match.group(1) if match else "unknown"
            except Exception:
                version = "not found"
        else:
            version = "not found"
        result.append(("Bash", version))
        return result

    def show_about(self) -> None:
        from pathlib import Path

        from PyQt6.QtWidgets import QDialog, QDialogButtonBox, QHBoxLayout, QLabel, QVBoxLayout

        try:
            pyte_version = package_version("pyte")
        except Exception:
            pyte_version = "unknown"
        from PyQt6.QtCore import PYQT_VERSION_STR, QT_VERSION_STR

        theme = self.config.theme()
        icon_path = Path(__file__).resolve().parent.parent / "deepterm.png"

        dlg = QDialog(self)
        dlg.setWindowTitle(f"About {APP_NAME}")
        dlg.setModal(True)
        dlg.setStyleSheet(
            f"QDialog {{ background: {theme['window_bg']}; }}"
            f"QLabel {{ color: {theme['fg']}; }}"
        )
        layout = QVBoxLayout(dlg)
        layout.setContentsMargins(26, 24, 26, 20)
        layout.setSpacing(14)

        # ---- 图标 + 名称/版本 + shell 版本 ----
        top = QHBoxLayout()
        top.setSpacing(18)
        icon_label = QLabel()
        if icon_path.exists():
            from PyQt6.QtGui import QPixmap

            pixmap = QPixmap(str(icon_path)).scaled(
                76, 76,
                Qt.AspectRatioMode.KeepAspectRatio,
                Qt.TransformationMode.SmoothTransformation,
            )
            icon_label.setPixmap(pixmap)
        icon_label.setFixedSize(76, 76)
        top.addWidget(icon_label)

        info_col = QVBoxLayout()
        info_col.setSpacing(3)
        title = QLabel(f"<b style='font-size:17px'>{APP_NAME} {APP_VERSION}</b>")
        info_col.addWidget(title)
        for label, version in self._shell_versions():
            row = QLabel(
                f"<span style='color:{theme['tab_fg']};padding-left:6px'>{label} {version}</span>"
            )
            info_col.addWidget(row)
        info_col.addStretch(1)
        top.addLayout(info_col, 1)
        layout.addLayout(top)

        # ---- 说明 ----
        sessions = sum(t.count() for t in self._panes)
        desc = QLabel(
            f"<span style='color:{theme['tab_fg']}'>"
            "A native Qt terminal for PowerShell, Bash and any shell.<br><br>"
            f"Python {platform.python_version()} · Qt {QT_VERSION_STR} · PyQt {PYQT_VERSION_STR} · pyte {pyte_version}<br>"
            f"Kernel {platform.release()} · {sessions} session(s)<br><br>"
            "Shortcuts: Ctrl+Shift+T new tab, Ctrl+W close, Ctrl+Tab switch, "
            "Ctrl+Shift+C/V copy/paste, Ctrl+Shift+A copy all output, "
            "Ctrl+= / Ctrl+- / Ctrl+0 zoom, "
            "Ctrl+Shift+E / Ctrl+Shift+O split view left-right / top-bottom, "
            "F11 immersive fullscreen, Shift+F11 plain fullscreen.<br>"
            "Tips: middle-click a tab to close it, double-click to rename it, "
            "and style the prompt in Settings → Prompt.<br>"
            "Type <b>DTinfo</b> in any tab to see this info right in the terminal — "
            "with the DeepTerminal icon itself instead of a character logo."
            "</span>"
        )
        desc.setWordWrap(True)
        desc.setTextFormat(Qt.TextFormat.RichText)
        layout.addWidget(desc)

        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Close)
        buttons.rejected.connect(dlg.reject)
        layout.addWidget(buttons)

        dlg.resize(470, dlg.sizeHint().height())
        dlg.exec()
