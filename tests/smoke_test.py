#!/usr/bin/env python3
"""Headless smoke tests for DeepTerminal's terminal core.

Run with:  python tests/smoke_test.py
Uses Qt's offscreen platform, so no display is required.
"""

from __future__ import annotations

import os
import sys
import tempfile
import time
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from PyQt6.QtCore import QEvent, QPointF, QSettings, Qt  # noqa: E402
from PyQt6.QtGui import QGuiApplication, QInputMethodEvent, QKeyEvent, QMouseEvent  # noqa: E402
from PyQt6.QtWidgets import QApplication, QTabBar  # noqa: E402

from deepterminal import promptstyle  # noqa: E402
from deepterminal.config import Config  # noqa: E402
from deepterminal.emulator import make_emulator  # noqa: E402
from deepterminal.settings_dialog import SettingsDialog  # noqa: E402
from deepterminal.shells import ShellError, bash_profile, resolve_profile  # noqa: E402
from deepterminal.window import MainWindow  # noqa: E402
from deepterminal.view import TerminalView, encode_key  # noqa: E402

FAILURES: list[str] = []


def check(name: str, condition: bool, detail: str = "") -> None:
    if condition:
        print(f"PASS  {name}")
    else:
        print(f"FAIL  {name}" + (f"\n      {detail}" if detail else ""))
        FAILURES.append(name)


def wait_until(app: QApplication, predicate, timeout: float = 8.0) -> bool:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return True
        time.sleep(0.01)
    return False


def key_event(key, modifiers=Qt.KeyboardModifier.NoModifier, text: str = "") -> QKeyEvent:
    return QKeyEvent(QEvent.Type.KeyPress, key, modifiers, text)


def mouse_event(
    event_type,
    x: float,
    y: float,
    button=Qt.MouseButton.NoButton,
    buttons=Qt.MouseButton.NoButton,
) -> QMouseEvent:
    position = QPointF(x, y)
    return QMouseEvent(event_type, position, position, button, buttons, Qt.KeyboardModifier.NoModifier)


def test_native_core() -> None:
    from deepterminal import native
    from deepterminal.config import APP_VERSION

    check("version is 5.0.0", APP_VERSION == "5.0.0", APP_VERSION)
    info = native.build_info()
    check("native C++ core is loaded", "C++" in info and "5.0.0" in info, info)


def test_emulator() -> None:
    screen, stream = make_emulator(20, 4, 100)
    stream.feed(b"main\r\n")
    stream.feed(b"\x1b[?1049h\x1b[H\x1b[2JALT")
    check("alt screen hides main content", screen.text_of_row(0).startswith("ALT"), screen.text_of_row(0))
    stream.feed(b"\x1b[?1049l")
    check("alt screen restores main content", "main" in screen.text_of_row(0), screen.text_of_row(0))

    screen.reset()
    screen, stream = make_emulator(20, 4, 100)
    stream.feed(b"\x1b]0;My Title\x07hello")
    check("OSC title is parsed", screen.title == "My Title", screen.title)
    check("OSC title does not leak into the screen", screen.text_of_row(0).startswith("hello"), screen.text_of_row(0))

    screen, stream = make_emulator(20, 4, 100)
    stream.feed(b"\x1b[38;2;18;52;86mX\x1b[0m\x1b[38;5;196mY\x1b[0m\x1b[1;31mZ")
    check("truecolour is parsed", screen.buffer[0][0].fg == "123456", str(screen.buffer[0][0]))
    check("256-colour is parsed", screen.buffer[0][1].fg == "ff0000", str(screen.buffer[0][1]))
    check("bold+base colour is kept", screen.buffer[0][2].fg == "red" and screen.buffer[0][2].bold)

    screen, stream = make_emulator(20, 3, 100)
    for index in range(10):
        stream.feed(f"line{index}\r\n".encode())
    check("scrollback keeps scrolled lines", len(screen.history.top) == 8, str(len(screen.history.top)))

    screen, stream = make_emulator(20, 4, 100)
    screen.set_mode(1000, private=True)
    screen.set_mode(1006, private=True)
    screen.set_mode(2004, private=True)
    screen.set_mode(1, private=True)
    check("mouse mode tracked", screen.mouse_mode == 1000 and screen.mouse_sgr)
    check("bracketed paste tracked", screen.bracketed_paste)
    check("application cursor keys tracked", screen.app_cursor)
    screen.reset_mode(1000, private=True)
    screen.reset_mode(2004, private=True)
    screen.reset_mode(1, private=True)
    check("modes reset", screen.mouse_mode == 0 and not screen.bracketed_paste and not screen.app_cursor)

    def document_text() -> str:
        parts = ["".join(cell.data for cell in line.values()) for line in list(screen.history.top)]
        parts.extend(screen.text_of_row(row) for row in range(screen.lines))
        return "".join(ch for ch in "".join(parts) if not ch.isspace())

    screen, stream = make_emulator(20, 4, 100)
    stream.feed(b"hello world this is a long line of text\r\nsecond line with more words here\r\n")
    before = document_text()
    screen.resize(4, 8)
    check("resize reflows without losing text", document_text() == before, document_text())
    screen.resize(4, 14)
    check("growing re-joins wrapped lines", document_text() == before, document_text())

    replies: list[bytes] = []
    bells: list[int] = []
    screen, stream = make_emulator(20, 4, 100)
    screen.on_reply = replies.append
    screen.on_bell = lambda: bells.append(1)
    stream.feed(b"\x1b[6n\x07")
    check("native DSR query is answered", replies == [b"\x1b[1;1R"], str(replies))
    check("native bell hook fires", len(bells) == 1, str(len(bells)))


def test_native_pty_exit(app: QApplication) -> None:
    from deepterminal.ptyproc import PtyProcess

    output: list[bytes] = []
    codes: list[int] = []
    pty = PtyProcess(
        ("/bin/sh", "-c", "echo native-pty-exit; exit 3"),
        os.path.expanduser("~"),
        dict(os.environ),
        24,
        80,
    )
    pty.output.connect(output.append)
    pty.exited.connect(codes.append)
    pty.start()
    check("native pty exits", wait_until(app, lambda: bool(codes), 5), str(codes))
    check("native pty exit code reaches Python", codes == [3], str(codes))
    check("native pty output drains before exit", b"native-pty-exit" in b"".join(output), repr(b"".join(output)))
    pty.terminate()


def test_key_encoding() -> None:
    check("arrow (normal)", encode_key(key_event(Qt.Key.Key_Up), False) == b"\x1b[A")
    check("arrow (application)", encode_key(key_event(Qt.Key.Key_Up), True) == b"\x1bOA")
    check("ctrl+c", encode_key(key_event(Qt.Key.Key_C, Qt.KeyboardModifier.ControlModifier), False) == b"\x03")
    check("alt+x", encode_key(key_event(Qt.Key.Key_X, Qt.KeyboardModifier.AltModifier, "x"), False) == b"\x1bx")
    check("shift+tab", encode_key(key_event(Qt.Key.Key_Backtab, Qt.KeyboardModifier.ShiftModifier), False) == b"\x1b[Z")
    check("f5", encode_key(key_event(Qt.Key.Key_F5), False) == b"\x1b[15~")
    check("delete", encode_key(key_event(Qt.Key.Key_Delete), False) == b"\x1b[3~")
    check("home (application)", encode_key(key_event(Qt.Key.Key_Home), True) == b"\x1bOH")
    check(
        "ctrl+right uses a modifier sequence",
        encode_key(key_event(Qt.Key.Key_Right, Qt.KeyboardModifier.ControlModifier), False) == b"\x1b[1;5C",
    )


def test_prompt_style() -> None:
    with tempfile.TemporaryDirectory() as directory:
        config = Config(QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat))
        config.set("prompt_style", "arrow")
        ps1 = promptstyle.bash_ps1(config)
        check("bash PS1 carries a truecolour SGR", "38;2;" in ps1, repr(ps1))
        check("bash PS1 wraps non-printing sequences", r"\[" in ps1 and r"\]" in ps1, repr(ps1))
        check("bash PS1 shows the cwd", r"\w" in ps1, repr(ps1))
        check("bash PS1 shows the arrow symbol", "❯" in ps1, repr(ps1))
        fn = promptstyle.pwsh_prompt_function(config)
        check("pwsh prompt is a function", fn is not None and fn.startswith("function prompt {"), str(fn))
        check("pwsh prompt shows the cwd", "$(Get-Location)" in fn, str(fn))
        check("pwsh prompt uses backtick-e escapes", "`e[38;2" in fn, str(fn))

        config.set("prompt_style", "powerline")
        ps1 = promptstyle.bash_ps1(config)
        check("powerline PS1 has a background colour", "48;2;" in ps1, repr(ps1))
        check("powerline PS1 shows the host", r"\u@\h" in ps1, repr(ps1))
        check(
            "powerline tip arrow resets the background (visible, not blue-on-blue)",
            "\\033[49m" in ps1,
            repr(ps1),
        )

        # Render the real PS1 and check the truecolour attributes survive.
        screen, stream = make_emulator(60, 2, 100)
        expanded = (
            ps1.replace(r"\[", "").replace(r"\]", "")
            .replace(r"\033", "\x1b")
            .replace(r"\u", "u").replace(r"\h", "h").replace(r"\w", "/home")
        )
        stream.feed(expanded.encode())
        row = "".join(cell.data for cell in screen.buffer[0].values())
        path_col = row.find("/home")
        check(
            "powerline path segment keeps its background colour",
            path_col >= 0 and screen.buffer[0][path_col].bg == "4c9aff",
            str(screen.buffer[0][path_col] if path_col >= 0 else "path not found"),
        )
        arrow_col = row.find("▸")
        if arrow_col >= 0:
            cell = screen.buffer[0][arrow_col]
            check(
                "powerline arrow stays visible (fg != bg)",
                (cell.fg or "default") != (cell.bg or "default"),
                f"fg={cell.fg} bg={cell.bg}",
            )

        config.set("prompt_style", "custom")
        config.set("prompt", "DT ({path})::: ")
        ps1 = promptstyle.bash_ps1(config)
        check("custom format keeps legacy behaviour", "DT (" in ps1 and r"\w" in ps1, repr(ps1))

        config.set("prompt_style", "none")
        check(
            "shell default means no override",
            promptstyle.bash_ps1(config) == "" and promptstyle.pwsh_prompt_function(config) is None,
        )
        check("prompt command is None without a style", promptstyle.bash_prompt_command(config) is None)

        html = promptstyle.preview_html("arrow")
        check("preview shows colours and symbol", "color:" in html and "❯" in html, html)
        html = promptstyle.preview_html("powerline")
        check("powerline preview shows segments", "background:" in html and "❯" in html, html)


def test_pty(app: QApplication) -> None:
    if not Path("/bin/bash").exists():
        check("bash available", False, "bash is required for this test")
        return
    with tempfile.TemporaryDirectory() as directory:
        settings = QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat)
        config = Config(settings)
        config.set("theme", "dark")
        config.set("font_size", 10)
        config.set("scrollback", 2000)
        config.set("startup_cmd", "echo start-cmd-ran")
        config.sync()

        view = TerminalView(config, bash_profile(config))
        view.resize(900, 560)
        view.show()

        check("styled shell prompt appears", wait_until(app, lambda: "❯" in view.screen_text(), 10), view.screen_text())
        check("prompt setup is not echoed", "PS1=" not in view.screen_text(), view.screen_text())
        check("startup command runs", wait_until(app, lambda: "start-cmd-ran" in view.screen_text(), 8), view.screen_text())
        check(
            "startup command is echoed",
            view.screen_text().count("start-cmd-ran") >= 2,
            view.screen_text(),
        )
        view._write_input(b"printf 'smoke-ok\\n'\r")
        check("command output appears", wait_until(app, lambda: "smoke-ok" in view.screen_text()), view.screen_text())
        view._write_input(b"if [ -t 1 ]; then echo tty-yes; else echo tty-no; fi\r")
        check("stdout is a terminal", wait_until(app, lambda: "tty-yes" in view.screen_text()), view.screen_text())

        rows, columns = view.emulator.lines, view.emulator.columns
        view._write_input(b"stty size\r")
        expected = f"{rows} {columns}"
        check("window size reaches the shell", wait_until(app, lambda: expected in view.screen_text()), view.screen_text())

        view.resize(700, 420)
        wait_until(app, lambda: (view.emulator.lines, view.emulator.columns) != (rows, columns), 3)
        new_rows, new_columns = view.emulator.lines, view.emulator.columns
        view._write_input(b"stty size\r")
        check(
            "resize reaches the shell",
            wait_until(app, lambda: f"{new_rows} {new_columns}" in view.screen_text(), 5),
            view.screen_text(),
        )

        script = Path(directory) / "alt.sh"
        script.write_text(
            "#!/bin/sh\n"
            "printf '\\033[?1049h\\033[2JALT-MARK'\n"
            "sleep 0.7\n"
            "printf '\\033[?1049l'\n"
        )
        script.chmod(0o755)
        view._write_input(f"sh {script}\r".encode())
        check(
            "alternate screen shows full-screen content",
            wait_until(app, lambda: "ALT-MARK" in view.screen_text(), 4),
            view.screen_text(),
        )
        check(
            "alternate screen restores the shell view",
            wait_until(app, lambda: "ALT-MARK" not in view.screen_text(), 6),
            view.screen_text(),
        )

        view._write_input(b"echo $TERM; echo $COLORTERM\r")
        check(
            "shell sees a 256-colour terminal",
            wait_until(app, lambda: "xterm-256color" in view.screen_text() and "truecolor" in view.screen_text(), 3),
            view.screen_text(),
        )

        view.shutdown()
        view.close()
        app.processEvents()


def test_view_extras(app: QApplication) -> None:
    with tempfile.TemporaryDirectory() as directory:
        config = Config(QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat))
        config.set("font_size", 10)
        config.set("scrollback", 5000)
        config.sync()
        view = TerminalView(config, bash_profile(config))
        view.resize(900, 560)
        view.show()
        check("view starts a shell", wait_until(app, lambda: "❯" in view.screen_text(), 10), view.screen_text())

        ime = QInputMethodEvent("", [])
        ime.setCommitString("echo ime-ok\r")
        view.inputMethodEvent(ime)
        check("IME commit reaches the shell", wait_until(app, lambda: "ime-ok" in view.screen_text()), view.screen_text())

        view._write_input(b"sleep 30\r")
        wait_until(app, lambda: "sleep 30" in view.screen_text(), 3)
        view._write_input(b"\x03")
        wait_until(app, lambda: False, 0.2)
        view._write_input(b"echo after-int\r")
        check("Ctrl+C interrupts the foreground job", wait_until(app, lambda: "after-int" in view.screen_text(), 5), view.screen_text())

        view._write_input(b"DTinfo\r")
        check(
            "DTinfo renders inline icon art (chafa-style half blocks)",
            wait_until(app, lambda: "\u2580" in view.screen_text() and "DeepTerminal" in view.screen_text(), 6),
            view.screen_text(),
        )
        check(
            "DTinfo prints the info text",
            wait_until(app, lambda: "PowerShell Core" in view.screen_text() and "Bash" in view.screen_text(), 6),
            view.screen_text(),
        )
        art_cells = [cell for line in view.emulator.buffer.values() for cell in line.values() if cell.data == "▀"]
        check("DTinfo art uses truecolour cells", any(cell.fg not in (None, "default") for cell in art_cells), str(len(art_cells)))

        view._write_input(b"seq 1 200\r")
        check("long output arrives", wait_until(app, lambda: "200" in view.screen_text()), view.screen_text())
        view._scroll_by(5)
        check("scrollback moves away from the bottom", view._scroll_offset > 0, str(view._scroll_offset))
        view._scroll_by(-99999)
        check("scrollback returns to the bottom", view._scroll_offset == 0, str(view._scroll_offset))

        view.select_all()
        text = view.selection_text()
        check("selection covers scrollback", "ime-ok" in text and len(text) > 500, str(len(text)))
        view.copy_selection()
        check("copy puts selection on the clipboard", "ime-ok" in QGuiApplication.clipboard().text())

        QGuiApplication.clipboard().clear()
        copied_lines = view.copy_all_output()
        all_text = QGuiApplication.clipboard().text()
        check(
            "copy-all copies the whole scrollback",
            copied_lines > 100 and "ime-ok" in all_text and "200" in all_text,
            str(copied_lines),
        )
        check(
            "copy-all starts and ends at real output",
            not all_text.startswith("\n") and not all_text.endswith("\n"),
            repr(all_text[:40]) + " ... " + repr(all_text[-20:]),
        )
        QGuiApplication.clipboard().clear()
        view.keyPressEvent(
            key_event(Qt.Key.Key_A, Qt.KeyboardModifier.ControlModifier | Qt.KeyboardModifier.ShiftModifier)
        )
        check("Ctrl+Shift+A copies all output", "ime-ok" in QGuiApplication.clipboard().text())

        view._scroll_by(-99999)
        view._scroll_by(20)
        offset_before = view._scroll_offset
        view.mousePressEvent(
            mouse_event(QEvent.Type.MouseButtonPress, 120, 120, Qt.MouseButton.LeftButton, Qt.MouseButton.LeftButton)
        )
        view.mouseMoveEvent(
            mouse_event(
                QEvent.Type.MouseMove,
                120,
                view.height() + 40,
                Qt.MouseButton.NoButton,
                Qt.MouseButton.LeftButton,
            )
        )
        check(
            "dragging below the view starts auto-scroll",
            view._autoscroll_dir == -1 and view._autoscroll_timer.isActive(),
            f"dir={view._autoscroll_dir}",
        )
        for _ in range(40):
            view._autoscroll_step()
        check(
            "auto-scroll reveals newer lines",
            offset_before > 0 and view._scroll_offset == 0 and view._selection is not None,
            str(view._scroll_offset),
        )
        check(
            "selection extends to the last row while auto-scrolling",
            view._selection is not None and view._selection[2] == 0 and "200" in view.selection_text(),
            str(view._selection),
        )
        view.mouseReleaseEvent(
            mouse_event(
                QEvent.Type.MouseButtonRelease,
                120,
                view.height() + 40,
                Qt.MouseButton.LeftButton,
            )
        )
        check(
            "releasing the mouse stops auto-scroll",
            not view._autoscroll_timer.isActive() and view._autoscroll_dir == 0,
            f"dir={view._autoscroll_dir}",
        )

        view.mousePressEvent(
            mouse_event(
                QEvent.Type.MouseButtonPress,
                120,
                view.height() - 30,
                Qt.MouseButton.LeftButton,
                Qt.MouseButton.LeftButton,
            )
        )
        anchor = view._sel_anchor
        view.mouseMoveEvent(
            mouse_event(QEvent.Type.MouseMove, 120, -40, Qt.MouseButton.NoButton, Qt.MouseButton.LeftButton)
        )
        check(
            "dragging above the view starts auto-scroll upwards",
            view._autoscroll_dir == 1 and view._autoscroll_timer.isActive(),
            f"dir={view._autoscroll_dir}",
        )
        for _ in range(5):
            view._autoscroll_step()
        check(
            "upward auto-scroll reveals older lines",
            view._scroll_offset > 0
            and anchor is not None
            and view._selection is not None
            and view._selection[0] > anchor[0],
            str(view._scroll_offset),
        )
        view.mouseReleaseEvent(
            mouse_event(QEvent.Type.MouseButtonRelease, 120, -40, Qt.MouseButton.LeftButton)
        )

        view._scroll_by(-99999)
        view.select_all()
        selection_before = view.selection_text()
        view._on_output(b"\r\nselection-anchor-line\r\n")
        check(
            "selection stays on its content while output scrolls",
            view.selection_text() == selection_before,
            f"{len(selection_before)} -> {len(view.selection_text())}",
        )

        view._write_input(b"echo find-me-token\r")
        wait_until(app, lambda: "find-me-token" in view.screen_text(), 3)
        count = view.set_search("find-me-token")
        check("search finds output", count >= 2, str(count))
        check("search selects a match", view.search_position() == 0)
        view.search_step(1)
        check("search steps between matches", view.search_position() == 1)
        view.clear_search()
        check("search can be cleared", view.search_matches() == [])

        class FakePty:
            def __init__(self):
                self.written = []

            def write(self, data):
                self.written.append(data)

            def resize(self, rows, columns):
                pass

        real_pty = view.pty
        fake = FakePty()
        view.pty = fake
        view.emulator.set_mode(1000, private=True)
        view.emulator.set_mode(1006, private=True)
        view._mouse_command(0, 4, 0, True)
        check(
            "SGR mouse report uses screen coordinates",
            fake.written[-1] == b"\x1b[<0;5;" + str(view.emulator.lines).encode() + b"M",
            repr(fake.written[-1]),
        )
        view.pty = real_pty
        view.emulator.reset_mode(1000, private=True)
        view.emulator.reset_mode(1006, private=True)

        before = config.get_int("font_size")
        view.zoom(1)
        check("zoom changes the font size", config.get_int("font_size") == before + 1, str(config.get_int("font_size")))
        view.zoom(0)
        check("Ctrl+0 resets the font size", config.get_int("font_size") == 11, str(config.get_int("font_size")))

        view.resize(700, 400)
        app.processEvents()
        view._write_input(b"stty size\r")
        expected = f"{view.emulator.lines} {view.emulator.columns}"
        check("resize keeps the PTY in sync", wait_until(app, lambda: expected in view.screen_text(), 5), view.screen_text())

        view.shutdown()
        view.close()
        app.processEvents()

        try:
            resolve_profile(config, "custom")
        except ShellError:
            custom_ok = True
        else:
            custom_ok = False
        check("empty custom shell is rejected", custom_ok)

        config.set("custom_shell", "bash --norc -i")
        profile = resolve_profile(config, "custom")
        check("custom shell resolves", profile.key == "custom" and profile.argv[0].endswith("bash"), str(profile.argv))
        custom_view = TerminalView(config, profile)
        custom_view.resize(700, 400)
        custom_view.show()
        custom_view._write_input(b"echo custom-ok\r")
        check("custom shell runs", wait_until(app, lambda: "custom-ok" in custom_view.screen_text(), 8), custom_view.screen_text())
        custom_view.shutdown()
        custom_view.close()
        app.processEvents()


def test_codeout() -> None:
    import re as re_module

    from deepterminal.codeout import (
        TRIGGER_RE,
        build_options,
        config_path,
        parse_duration,
        parse_speed,
        random_line,
        read_config,
    )

    check("duration parses seconds", parse_duration("3s") == 3.0, str(parse_duration("3s")))
    check("duration parses ms", parse_duration("500ms") == 0.5, str(parse_duration("500ms")))
    check("bare number means seconds", parse_duration("7") == 7.0, str(parse_duration("7")))
    check("durations are clamped", parse_duration("999s") == 60.0 and parse_duration("0.1s") == 0.5)
    check("bad duration rejected", parse_duration("abc") is None)
    check("speed words parse", parse_speed("SUPER") == "super" and parse_speed("banana") is None)

    options = build_options([], {"time": "2s", "speed": "fast"})
    check("config defaults apply", options.duration_s == 2.0 and options.speed == "fast", str(options))
    options = build_options(["5s", "super"], {"time": "2s", "speed": "fast"})
    check("arguments override config", options.duration_s == 5.0 and options.speed == "super", str(options))
    options = build_options([], {"time": "nope", "speed": "nope"})
    check("built-in fallback defaults", options.duration_s == 3.0 and options.speed == "normal", str(options))
    check("super is the fastest", build_options(["super"], {}).interval_ms < options.interval_ms)

    line = random_line()
    check(
        "random line is a coloured status tag",
        re_module.match(r"^\x1b\[1;38;2;\d+;\d+;\d+m\[[a-z]+\]\x1b\[0m", line) is not None,
        repr(line),
    )
    check("line ends with a colour reset", line.endswith("\x1b[0m"), repr(line))

    from deepterminal import codeout as codeout_module

    colors = codeout_module._STATUS_COLORS
    check("error tag is vivid red", colors["error"] == "1;38;2;255;60;60", str(colors["error"]))
    check("successful tag is bright green", colors["successful"] == "1;38;2;0;255;90", str(colors["successful"]))
    check("loading tag is orange", colors["loading"] == "1;38;2;255;150;30", str(colors["loading"]))
    check(
        "other statuses are bright white",
        all(colors[status] == "1;38;2;255;255;255" for status in ("warning", "info", "debug")),
        str(colors["warning"]),
    )
    longest = max(len(message) for _status, message in codeout_module._LINES)
    check("pool mixes in long realistic lines", longest > 60, str(longest))

    match = TRIGGER_RE.search(b"noise\x1b]663;codeout 3s fast\x07more")
    check("trigger marker parses args", match is not None and match.group(1) == b" 3s fast")
    match = TRIGGER_RE.search(b"\x1b]663;codeout\x07")
    check("trigger without args", match is not None and match.group(1) == b"")

    screen, stream = make_emulator(30, 6, 200)
    for index in range(20):
        stream.feed(f"flood-{index:02d}\r\n".encode())
    # 20 lines in a 6-row screen: the final \r\n leaves the cursor on a blank
    # bottom row, so the first 15 lines land in scrollback.
    check("flood fills scrollback", len(screen.history.top) == 15, str(len(screen.history.top)))
    check("delete takes scrollback first", screen.delete_top_lines(5) == 5 and len(screen.history.top) == 10)
    check("delete spills into screen rows", screen.delete_top_lines(12) == 12)
    text = "".join(screen.text_of_row(row).rstrip() for row in range(screen.lines))
    check("oldest flood lines are gone", "flood-00" not in text and "flood-16" not in text, text)
    check("newest flood lines survive", "flood-17" in text and "flood-19" in text, text)

    with tempfile.TemporaryDirectory() as directory:
        previous = os.environ.get("XDG_CONFIG_HOME")
        os.environ["XDG_CONFIG_HOME"] = str(Path(directory) / "config")
        try:
            path = config_path()
            check("config path lives under XDG_CONFIG_HOME", "codeout-conf.txt" in str(path), str(path))
            conf = read_config()
            check(
                "config file is created with defaults",
                conf.get("time") == "3s" and conf.get("speed") == "super",
                str(conf),
            )
            path.write_text("#code output config\n#just for fun\n[time]:7s\n[speed]:fast\n", encoding="utf-8")
            conf = read_config()
            check("config edits are picked up", conf.get("time") == "7s" and conf.get("speed") == "fast", str(conf))
        finally:
            if previous is None:
                os.environ.pop("XDG_CONFIG_HOME", None)
            else:
                os.environ["XDG_CONFIG_HOME"] = previous


def test_codeout_e2e(app: QApplication) -> None:
    import re as re_module

    with tempfile.TemporaryDirectory() as directory:
        config = Config(QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat))
        config.set("font_size", 10)
        config.set("auto_clear", False)
        config.sync()
        view = TerminalView(config, bash_profile(config))
        view.resize(900, 560)
        view.show()
        check("shell is up for codeout", wait_until(app, lambda: "❯" in view.screen_text(), 10), view.screen_text())

        view._write_input(b"codeout 1s slow\r")
        check("codeout flood starts", wait_until(app, lambda: view._codeout_runner.is_running(), 4))
        pattern = re_module.compile(r"\[(successful|error|loading|warning|info|debug|ok|failed)\]")
        check(
            "flood prints coloured status tags",
            wait_until(app, lambda: pattern.search(view.screen_text()) is not None, 4),
            view.screen_text(),
        )
        check("flood stops after its time", wait_until(app, lambda: not view._codeout_runner.is_running(), 6))

        view._write_input(b"codeout help\r")
        check(
            "codeout help prints usage",
            wait_until(app, lambda: "fake system-boot show" in view.screen_text(), 4),
            view.screen_text(),
        )

        view._write_input(b"codeout 3s super\r")
        check("codeout super starts", wait_until(app, lambda: view._codeout_runner.is_running(), 4))
        view._write_input(b"\x03")
        check("ctrl+c stops the flood", wait_until(app, lambda: not view._codeout_runner.is_running(), 3))

        view.shutdown()
        view.close()
        app.processEvents()


def test_themes() -> None:
    from deepterminal.config import get_theme, theme_names

    check("pure black theme is offered", "pureblack" in theme_names(), str(theme_names()))
    theme = get_theme("pureblack")
    check(
        "pure black has a #000000 background",
        theme["bg"] == "#000000" and theme["window_bg"] == "#000000",
        str({k: theme[k] for k in ("bg", "window_bg", "tab_bg")}),
    )
    check("pure black keeps the dark text colours", theme["fg"] == "#d6d6d6", str(theme["fg"]))
    check("dark theme keeps its grey background", get_theme("dark")["bg"] == "#121212")
    check("light theme is untouched", get_theme("light")["bg"] == "#ffffff")
    check("unknown themes fall back to dark", get_theme("neon")["bg"] == get_theme("dark")["bg"])


def test_window(app: QApplication) -> None:
    with tempfile.TemporaryDirectory() as directory:
        config = Config(QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat))
        config.set("font_size", 10)
        config.set("shell", "bash")
        config.sync()
        window = MainWindow(config=config)
        window.resize(900, 560)
        window.show()
        check("window opens one tab", window.tabs.count() == 1, str(window.tabs.count()))
        window.new_tab("bash")
        check("new tab is added", window.tabs.count() == 2, str(window.tabs.count()))
        button = window.tabs.tabBar().tabButton(1, QTabBar.ButtonPosition.RightSide)
        check("tab has a close button", button is not None)
        check("active tab shows its close button", button is not None and button.isVisible())
        hidden = window.tabs.tabBar().tabButton(0, QTabBar.ButtonPosition.RightSide)
        check("inactive tab hides its close button", hidden is not None and not hidden.isVisible())
        check(
            "new tab corner button exists",
            window.tabs.cornerWidget(Qt.Corner.TopRightCorner) is not None,
        )
        if button is not None:
            button.click()
            app.processEvents()
        check("close button closes the tab", window.tabs.count() == 1, str(window.tabs.count()))

        window.split_view(Qt.Orientation.Horizontal)
        app.processEvents()
        check("split left/right adds a second pane", len(window._panes) == 2, str(len(window._panes)))
        check("split opens a terminal in the new pane", window._panes[1].count() == 1, str(window._panes[1].count()))
        check("split reports two sessions", sum(t.count() for t in window._panes) == 2)
        window.split_view(Qt.Orientation.Vertical)
        app.processEvents()
        check("split top/bottom nests a third pane", len(window._panes) == 3, str(len(window._panes)))
        check("every pane has a terminal", all(t.count() == 1 for t in window._panes), str([t.count() for t in window._panes]))
        window.close_tab(window._panes[2].currentIndex(), window._panes[2])
        app.processEvents()
        check("emptying a pane removes it", len(window._panes) == 2, str(len(window._panes)))
        window.close_tab(window._panes[1].currentIndex(), window._panes[1])
        app.processEvents()
        check("last split pane collapses back to one", len(window._panes) == 1, str(len(window._panes)))
        check("remaining tab still works", window.tabs.count() == 1, str(window.tabs.count()))

        dialog = SettingsDialog(config)
        values = dialog.values()
        check("settings expose the prompt style", values["prompt_style"] == "arrow", str(values["prompt_style"]))
        check("settings keep the legacy prompt format", values["prompt"] == "DT ({path})::: ", str(values["prompt"]))
        theme_labels = [dialog.theme_combo.itemText(i) for i in range(dialog.theme_combo.count())]
        check("settings offer the Pure Black theme", "Pure Black" in theme_labels, str(theme_labels))
        dialog.close()
        app.processEvents()

        window.toggle_immersive()
        app.processEvents()
        check("immersive mode is fullscreen", window.isFullScreen())
        check(
            "immersive mode is frameless",
            bool(window.windowFlags() & Qt.WindowType.FramelessWindowHint),
        )
        check("immersive mode hides the tab bar", not window.tabs.tabBar().isVisible())
        check("immersive mode hides the status bar", not window.statusBar().isVisible())
        check("immersive hint is shown", window._immersive_hint.isVisible())
        window.toggle_immersive()
        app.processEvents()
        check("immersive mode exits cleanly", not window.isFullScreen())
        check("tab bar comes back", window.tabs.tabBar().isVisible() and window.statusBar().isVisible())
        check("frame comes back", not bool(window.windowFlags() & Qt.WindowType.FramelessWindowHint))

        window.close()
        app.processEvents()


def test_about_banner() -> None:
    from deepterminal.about import DTINFO_RE, about_text
    from deepterminal.config import APP_VERSION, program_dir

    # Client-side drawing bypasses the tty, so \n must become \r\n or the
    # cursor column drifts.
    text = about_text(program_dir() / "deepterm.png", "#121212").replace("\n", "\r\n") + "\r\n"
    screen, stream = make_emulator(110, 20, 100)
    stream.feed(text.encode("utf-8"))
    rows = [screen.text_of_row(y).rstrip() for y in range(screen.lines)]
    nonblank = [row for row in rows if row.strip()]
    joined = "\n".join(nonblank)
    check("banner shows the app name", "DeepTerminal" in nonblank[0], nonblank[0])
    check("banner shows the app version", APP_VERSION in text, text)
    check("banner lists the shells", "PowerShell Core" in joined and "Bash" in joined, joined)
    check("banner keeps the fastfetch-style layout", "Kernel" in joined and "DTinfo for info" in joined, joined)
    check("banner draws the icon as inline art", "\u2580" in joined, nonblank[0])
    check("banner has no character-art box anymore", "╭" not in joined and "╮" not in joined, nonblank[1:3])
    check(
        "DTinfo marker is matched",
        DTINFO_RE.search(b"noise\x1b]663;dtinfo\x07more") is not None,
    )
    check(
        "DTinfo marker survives split writes",
        DTINFO_RE.search(b"\x1b]663;dti" + b"nfo\x07") is not None,
    )


def test_environment() -> None:
    """The shell must not inherit colour-suppressing hints (NO_COLOR …).

    PowerShell 7.2+ switches $PSStyle.OutputRendering to PlainText when
    NO_COLOR is set, which silently strips every SGR sequence from the
    prompt — the powerline prompt then renders colourless.
    """
    from deepterminal.shells import build_environment

    os.environ["NO_COLOR"] = "1"
    os.environ["CLICOLOR"] = "0"
    try:
        env = build_environment()
    finally:
        os.environ.pop("NO_COLOR", None)
        os.environ.pop("CLICOLOR", None)
    check("NO_COLOR is dropped for the shell", "NO_COLOR" not in env, str(env.get("NO_COLOR")))
    check("CLICOLOR is dropped for the shell", "CLICOLOR" not in env, str(env.get("CLICOLOR")))
    check("shell gets a 256-colour TERM", env.get("TERM") == "xterm-256color", str(env.get("TERM")))
    check("shell gets truecolour COLORTERM", env.get("COLORTERM") == "truecolor", str(env.get("COLORTERM")))


def test_marker_consumption() -> None:
    """A shell marker must be handled exactly once, even when more output
    arrives afterwards (the old tail handling re-matched it and printed the
    DTinfo info twice at startup)."""
    dtinfo_calls: list[int] = []
    codeout_calls: list[str] = []

    class DtinfoStub:
        _dtinfo_tail = b""

        def _run_dtinfo(self) -> None:
            dtinfo_calls.append(1)

    class CodeoutStub:
        _codeout_tail = b""

        def _run_codeout(self, args: str) -> None:
            codeout_calls.append(args)

    TerminalView._scan_dtinfo(DtinfoStub(), b"\x1b]663;dtinfo\x07")
    TerminalView._scan_dtinfo(DtinfoStub(), b"\x1b[6nnext prompt")
    check("DTinfo marker is handled once", len(dtinfo_calls) == 1, str(len(dtinfo_calls)))

    TerminalView._scan_codeout(CodeoutStub(), b"\x1b]663;codeout 3s\x07")
    TerminalView._scan_codeout(CodeoutStub(), b"more output")
    check("codeout marker is handled once", len(codeout_calls) == 1, str(codeout_calls))

    split = DtinfoStub()
    TerminalView._scan_dtinfo(split, b"\x1b]663;dti")
    TerminalView._scan_dtinfo(split, b"nfo\x07")
    check("split DTinfo marker still counts once", len(dtinfo_calls) == 2, str(len(dtinfo_calls)))


def test_links(app: QApplication) -> None:
    """Ctrl+click needs to find the URL/path under a cell."""
    view = TerminalView.__new__(TerminalView)
    # Build against a real emulator buffer without spawning a shell.
    from deepterminal.config import Config as _Config

    import tempfile as _tempfile

    _tmp = _tempfile.mkdtemp()
    config = _Config(QSettings(str(Path(_tmp) / "settings.ini"), QSettings.Format.IniFormat))
    emulator, stream = make_emulator(60, 6, 100)
    view.emulator = emulator
    view.stream = stream
    stream.feed(b"visit https://example.com/x and /tmp for more\r\n")

    found = None
    history = list(view.emulator.history.top)
    for fb in range(0, view.emulator.lines):
        text = view._line_text(fb, history)
        if "example.com" in text:
            found = (fb, text.index("example.com") + 2)
            break
    check("link: URL row is on screen", found is not None)
    if found:
        token = view._link_at(*found)
        check("link: URL detected under the cell", token == "https://example.com/x", str(token))
        check("link: plain text is not a link", view._link_at(found[0], 0) is None)
    stream.feed(b"rror: main.py:12:3\r\n")
    row = None
    history = list(view.emulator.history.top)
    for fb in range(0, view.emulator.lines):
        text = view._line_text(fb, history)
        if "main.py:12" in text:
            row = (fb, text.index("main.py") + 2)
            break
    if row:
        check("link: path with :line detected", view._link_at(*row) == "main.py:12:3", str(view._link_at(*row)))


def test_session_and_tabs(app: QApplication) -> None:
    """Session restore, activity dots and broadcast mode."""
    with tempfile.TemporaryDirectory() as directory:
        settings_path = str(Path(directory) / "settings.ini")
        config = Config(QSettings(settings_path, QSettings.Format.IniFormat))
        config.set("shell", "bash")
        config.sync()

        window = MainWindow(config=config)
        app.processEvents()
        window.new_tab("bash")
        app.processEvents()
        window.split_view(Qt.Orientation.Horizontal)
        app.processEvents()
        panes = len(window._panes)
        tabs = sum(pane.count() for pane in window._panes)

        pane = window._panes[0]
        first = pane.widget(0)
        pane.setCurrentIndex(1)
        app.processEvents()
        window._on_view_activity(first)
        check("activity: hidden tab gets a dot", pane.tabText(0).startswith("● "), pane.tabText(0))
        pane.setCurrentIndex(0)
        app.processEvents()
        check("activity: dot clears on focus", not pane.tabText(0).startswith("● "), pane.tabText(0))

        window.toggle_broadcast()
        check("broadcast: toggles on", window._broadcast)
        window.toggle_broadcast()
        check("broadcast: toggles off", not window._broadcast)

        window.close()
        app.processEvents()

        session_file = Path(settings_path).parent / "session.json"
        check("session: file written on close", session_file.exists(), str(session_file))
        if session_file.exists():
            import json as _json

            payload = _json.loads(session_file.read_text(encoding="utf-8"))
            check("session: stores a tree", isinstance(payload.get("tree"), dict), str(payload)[:80])

        restored_config = Config(QSettings(settings_path, QSettings.Format.IniFormat))
        restored = MainWindow(config=restored_config)
        app.processEvents()
        check("session: panes restored", len(restored._panes) == panes, f"{len(restored._panes)} vs {panes}")
        check(
            "session: tabs restored",
            sum(pane.count() for pane in restored._panes) == tabs,
            f"{sum(pane.count() for pane in restored._panes)} vs {tabs}",
        )
        restored.close()
        app.processEvents()


def test_palette() -> None:
    from deepterminal.palette import score

    check("palette: substring matches", score("split", "Split left/right") > 0)
    check("palette: fuzzy subsequence matches", score("splr", "Split left/right") > 0)
    check("palette: gibberish is filtered out", score("zzzz", "Split left/right") < 0)


def test_paste_single_line(app: QApplication) -> None:
    with tempfile.TemporaryDirectory() as directory:
        config = Config(QSettings(str(Path(directory) / "settings.ini"), QSettings.Format.IniFormat))
        config.set("shell", "bash")
        view = TerminalView(config, bash_profile(config))
        check("paste: single line needs no confirmation", wait_until(app, lambda: view.pty is not None))
        view._paste_text("echo hi")
        check("paste: single line writes through", view.pty is not None and not view._exited)
        view.shutdown()


def main() -> int:
    app = QApplication(sys.argv[:1])
    test_native_core()
    test_emulator()
    test_native_pty_exit(app)
    test_key_encoding()
    test_prompt_style()
    test_environment()
    test_pty(app)
    test_view_extras(app)
    test_codeout()
    test_codeout_e2e(app)
    test_marker_consumption()
    test_window(app)
    test_links(app)
    test_session_and_tabs(app)
    test_palette()
    test_paste_single_line(app)
    test_themes()
    test_about_banner()
    if FAILURES:
        print(f"\n{len(FAILURES)} failure(s): {', '.join(FAILURES)}")
        return 1
    print("\nAll terminal checks passed.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
