# DeepTerminal

A native **Qt terminal for Linux**: run PowerShell 7, Bash or any shell on a real
pseudo-terminal, with tabs, split view, scrollback, search, IME input and
styled prompts. The terminal window is a native C++ Qt6 application; the
terminal engine and PTY process are C++20 as well. Python is kept for the
shell-profile / prompt helper and as a legacy fallback UI.

![DeepTerminal](docs/pic/screenshot.png)

## What's new — 6.0.0

The native-window release. DeepTerminal's main window, terminal widget, tabs,
split view, settings, find bar and session restore are now a **C++ Qt6
application** (`native/qt/`). Python is reduced to the shell-profile helper
that keeps the existing prompt designer/DTinfo/codeout setup working, plus
the old PyQt6 window for `--legacy`.

- **Native Qt6 window** — QMainWindow + QTabWidget/QSplitter, a QPainter
  terminal widget, tabs, close/rename/middle-click actions, split panes,
  immersive fullscreen, session restore, activity dots and broadcast input.
- **C++ terminal widget** — direct access to the native VT screen, custom
  painting of cells/selection/search/IME pre-edit, mouse reporting, clickable
  links, scrollback and paste guard; keyboard input translates straight to
  PTY bytes.
- **C++ settings + find** — General / Appearance / Prompt pages, font/theme/
  scrollback controls, and the non-modal find bar with match counter.
- **DTinfo refresh** — the in-terminal banner now reports DeepTerminal 6.0.0,
  the Qt version, the C++ core version, both shell versions and the kernel,
  with the chafa-style icon art still drawn inline.
- **Python boundary** — `deepterminal/profilehelper.py` is a small JSON
  helper that reuses the existing prompt designer, DTinfo/codeout shell setup
  and shell resolution (`deepterminal/shells.py`). If Python or PyQt6 is
  missing, the app falls back to a plain shell without styled prompts.
- **Launcher** — `deepter.py` now execs the Qt6 binary by default and passes
  `DEEPTERMINAL_ROOT` / `DEEPTERMINAL_PYTHON` for the helper; `--legacy`
  starts the old Python window.
- **Version 6.0.0** — `APP_VERSION`, `DT_CORE_VERSION`, CMake, DTinfo,
  About and `--version` all report 6.0.0.

Full history and every past release: **[docs/README.md](docs/README.md)**.

## Screenshots

| Split view (`Ctrl+Shift+E`) | Light theme |
|---|---|
| ![Split view](docs/pic/screenshot-split.png) | ![Light theme](docs/pic/screenshot-light.png) |

## Features

- **Native Qt6 window**: tabs, split panes, session restore, activity dots,
  broadcast input, immersive fullscreen, search and a settings dialog, all in
  C++.
- **Real terminal**: PTY with job control (`Ctrl+C`, `Ctrl+Z`), `isatty()`,
  `stty size`, `ssh`, `sudo`, `tmux`, `vim`, `less`, `htop`.
- **Wide ANSI/xterm support** through the native C++ engine: cursor
  addressing, erase/insert/delete, scroll regions, autowrap, alternate screen,
  origin mode, character sets, 16/256/true-colour SGR, bold, italic,
  underline, reverse, strikethrough.
- **Tabs**: per-tab shell, close buttons, middle-click to close,
  double-click to rename, restart, drag to reorder.
- **Split view**: `Ctrl+Shift+E` left/right, `Ctrl+Shift+O` top/bottom; closing
  a pane's last tab removes the pane.
- **Immersive mode** (`F11`): fullscreen with the menu/tab bar/status bar
  hidden; `F11` exits. The legacy Python UI also has Shift+F11 plain fullscreen.
- **DTinfo**: draw the app icon as inline terminal art together with the
  version info; also prints automatically in every new tab.
- **Styled prompts**: presets with truecolour icons (❯ ➜ 🐳), custom symbol
  and format, optional `username@host`, powerline segments. The legacy Python
  UI additionally has the full colour designer and live preview.
- **Scrollback** (default 5000 lines, configurable), mouse wheel and scrollbar.
- **Session restore**: layout, tabs and working directories survive a restart.
- **Clickable output**: Ctrl+click URLs, paths and `file:line:col` locations.
- **Activity dots**: background tabs mark themselves when new output arrives.
- **Broadcast input** (`Ctrl+Shift+I`). The legacy Python UI additionally has
  a command palette (`Ctrl+Shift+P`).
- **Reflow on resize**: the screen and scrollback re-wrap instead of clipping.
- **Auto font size**: the font scales with the window (or zoom with
  `Ctrl+=` / `Ctrl+-` / `Ctrl+0`).
- **Search** across screen and scrollback (`Ctrl+Shift+F`) with highlight.
- **Selection and clipboard**: drag select with auto-scroll past the top/bottom
  edge, double-click word, select all, copy all output (`Ctrl+Shift+A`),
  copy/paste, middle-click paste, bracketed paste, X11 primary selection.
- **Mouse reporting** for TUI programs (X10 and SGR 1006/1000/1002/1003),
  focus reporting; hold `Shift` to select text while an app owns the mouse.
- **IME input** with pre-edit display (Chinese/Japanese/Korean).
- **Resize propagation**: the child gets `SIGWINCH` and the new grid size.
- **Settings**: General / Appearance / Prompt pages — shell, startup command,
  theme (dark / light / pure black), font, scrollback, cursor blink, start
  directory, prompt designer.
- **Command line**: `--shell`, `--command`, `--working-dir`, `--version`.
- **`codeout` easter egg**: `codeout`, `codeout 3s fast`, `codeout super`,
  configurable via `codeout-conf.txt`.
- **Installer** with desktop entry, icon and `--uninstall`.

## Download & install

### Install from source (recommended)

```bash
git clone https://github.com/AzenDev2026/DeepTerminal.git
cd DeepTerminal
bash install.sh
```

The installer builds the C++ core and the Qt6 window, creates `.venv`,
installs the Python dependencies and adds **DeepTerminal** to the application
menu (with icon and desktop entry).

### Run without installing

```bash
git clone https://github.com/AzenDev2026/DeepTerminal.git
cd DeepTerminal
./build.sh
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/python deepter.py          # execs the C++ Qt6 app
# or run the binary directly:
./build/native/deepterminal-qt
# old Python window:
.venv/bin/python deepter.py --legacy
```

### Uninstall

```bash
bash install.sh --uninstall
```

### Requirements

- Linux (X11 or Wayland; tested on KDE Wayland)
- Python 3.10+ (3.14 tested)
- PyQt6 (installed by the installer)
- CMake 3.16+ and a C++20 compiler (g++ 11+ or clang++ 14+)
- Qt6 development packages (Widgets); on Arch `qt6-base`, Fedora
  `qt6-qtbase-devel`, Debian/Ubuntu `qt6-base-dev`
- PowerShell 7 (`pwsh`) and/or Bash; other shells work through the custom
  command

## Shells

Set the default shell in **Settings** (⚙), or pick one from the **＋ New Tab** menu:

| Choice | Command |
|---|---|
| PowerShell 7 | `pwsh -NoLogo -NoExit -Command <prompt setup>` |
| Bash | `bash -i` |
| Custom command | anything you type, e.g. `fish -i`, `/bin/zsh -l`, `nu` |

Styled prompts apply to PowerShell and Bash; **Shell default** leaves the
shell's own prompt untouched and custom shells always keep theirs. The
**Custom format** style supports the legacy plain string with `{path}`.

## Keyboard shortcuts

| Shortcut | Action |
|---|---|
| `Ctrl+Shift+T` | New tab |
| `Ctrl+W` | Close tab |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / previous tab |
| `Ctrl+Shift+E` / `Ctrl+Shift+O` | Split view left/right / top/bottom |
| `Ctrl+Shift+C` / `Ctrl+Shift+V` | Copy / paste |
| `Ctrl+Shift+A` | Copy the whole scrollback + screen |
| `Ctrl+Insert` / `Shift+Insert` | Copy / paste (terminal convention) |
| `Ctrl+Shift+F` | Find in terminal |
| `Ctrl+=` / `Ctrl+-` / `Ctrl+0` | Zoom in / out / reset |
| `F11` | Immersive fullscreen (menu/tab/status bars hidden) |
| `Ctrl+,` | Settings |

Everything else is sent to the shell unchanged (`Ctrl+C`, `Ctrl+Z`, `Ctrl+D`,
function keys, arrows, …). Alternate-screen apps (vim, less, htop) get the
application cursor-key mode automatically.

## Settings

| Setting | Meaning |
|---|---|
| Default shell | Shell used for new tabs. |
| Custom command | Executable and arguments for the custom shell choice. |
| Startup command | Typed into every new tab after the shell starts. |
| Start directory | Working directory for new shells (default: home). |
| Theme | `dark`, `light` or `pure black`. |
| Terminal font | Fixed-pitch family and point size. |
| Scrollback | Number of lines kept above the screen. |
| Cursor blink | Blinking block cursor. |
| Prompt style | Arrow, Angled, Minimal, Powerline, Whale, Custom format or Shell default. |
| Symbol | Override the preset's prompt icon (advanced colours in the legacy UI). |
| username@host | Prefix the prompt with the current user and machine. |

Shell, prompt style and startup command apply to new tabs; theme, font and
blinking apply immediately.

## Known limits

- No sixel or kitty graphics protocol; DTinfo draws the icon as half-block
  text art instead.
- No OSC 7 shell-integration directory tracking and no OSC 8 hyperlinks yet;
  Ctrl+click detects URLs and paths in the visible text instead.
- Mouse reporting supports X10 and SGR (1000/1002/1003/1006), not 1005/1015.
- Search is single-line and capped at 5000 matches.
- The advanced prompt colour editor and the fuzzy command palette still live
  in the legacy Python UI (`deepter.py --legacy`); the Qt6 Settings page covers
  presets, symbol, custom format, user@host and powerline mode.
- Selection/search anchors can drift if new output arrives while you interact
  with scrollback; the viewport itself stays anchored.
- Linux only.

## Development

```
deepter.py                 launcher: execs the Qt6 app, --legacy runs the Python UI
build.sh                   builds the core + Qt6 frontend + copies the .so, runs ctest
native/
  CMakeLists.txt           core + Qt6 frontend targets
  include/deepterminal_core.h   stable C ABI used by Python
  src/terminal.{h,cpp}     VT/xterm parser, cell grid, scrollback, reflow
  src/pty_process.{h,cpp}  forkpty, reader thread, resize, signals, waitpid
  src/c_api.cpp            C ABI wrapper around the C++ classes
  tests/core_test.cpp      native core unit checks
  qt/
    main.cpp               QApplication + command line
    mainwindow.{h,cpp}     tabs, splits, menus, session restore, status bar
    terminalwidget.{h,cpp} QPainter terminal widget, input, selection, search
    qtconfig.{h,cpp}       QSettings wrapper and themes
    shellprofile.{h,cpp}   shell resolution + Python profile helper call
    settingsdialog.{h,cpp} General / Appearance / Prompt settings
    finddialog.{h,cpp}     non-modal find bar
    dtinfo.{h,cpp}         inline icon art + version banner
    apppaths.{h,cpp}       checkout paths, Python interpreter, helper env
    tests/qt_test.cpp      headless Qt frontend checks
deepterminal/
  profilehelper.py         JSON shell-profile helper for the Qt frontend
  shells.py                shell resolution / prompt setup used by the helper
  promptstyle.py           styled prompt presets and PS1/prompt builders
  native.py                ctypes bindings for the C ABI
  config.py                QSettings wrapper, themes, application constants
  art.py / about.py        legacy Python DTinfo
  ptyproc.py / emulator.py legacy Python PTY + screen adapters
  view.py / window.py      legacy Python/Qt6 window (--legacy)
tests/smoke_test.py        headless checks (offscreen Qt, real bash PTY)
tests/make_screenshot.py   regenerates the legacy Python screenshot
```

The primary UI is the C++ Qt6 application. It talks to the C++ screen and PTY
directly, so painting, input and resize never cross a language boundary. The
Python package remains the shell-integration service (prompt designer,
DTinfo/codeout setup) and the legacy fallback.

## Tests

The headless suite drives a real `bash` on the native PTY and checks the
emulator, key encoding, alternate screen, colours, scrollback, selection,
clipboard, search, mouse reporting, split view, DTinfo art and resize:

```bash
./build.sh
QT_QPA_PLATFORM=offscreen .venv/bin/python tests/smoke_test.py
```

`./build.sh` also runs the native core and Qt6 frontend tests through CTest.
To run them directly:

```bash
ctest --test-dir build/native --output-on-failure
```

The Qt frontend test creates real terminals offscreen and checks prompt
startup, output, `stty size`, resize, alternate screen, DTinfo, codeout,
search, selection, clipboard, tabs, split panes, settings and session restore.

## License

GPL-3.0. See [LICENSE](LICENSE).
