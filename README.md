# DeepTerminal

A native **Qt terminal for Linux**: run PowerShell 7, Bash or any shell on a real
pseudo-terminal, with tabs, split view, scrollback, search, IME input and
styled prompts. The terminal engine and PTY process live in a C++20 core; the
Qt interface and the shell/prompt integrations are Python. DeepTerminal 5.0.0
is the first release of that native-core migration.

![DeepTerminal](docs/pic/screenshot.png)

## What's new — 5.0.0

The native-core release. The most performance-sensitive half of DeepTerminal
moved from Python to C++20, while the Python/Qt layer stays for the UI,
settings, prompt design and the `codeout` easter egg.

- **New C++20 terminal core** (`native/`) — a from-scratch VT/xterm engine:
  UTF-8 input, CSI/ESC/OSC parsing, cursor addressing, scroll regions,
  alternate screen, origin mode, DEC graphics charsets, insert/delete,
  tabs, 16/256/true-colour SGR, title reporting, bell and device-status
  replies. `pyte` is no longer a dependency.
- **Native PTY layer** — `forkpty`/`execvpe`, a dedicated reader thread,
  `SIGWINCH` resizing, process-group hangup and `waitpid` reaping all happen
  in C++; the Qt side drains a byte queue on a small timer.
- **Scrollback + reflow in C++** — the 5000-line scrollback, soft-wrap
  tracking and resize reflow now live in the native screen, so growing or
  shrinking the window never clips or loses text.
- **Thin `ctypes` bridge** — `deepterminal/native.py` maps the C ABI
  (`native/include/deepterminal_core.h`) to Python; `emulator.py` and
  `ptyproc.py` keep their old public surface, so the Qt view barely changed.
- **Same features, less Python in the hot path** — tabs, splits, session
  restore, broadcast input, clickable links, search, selection, mouse
  reporting, IME, styled prompts and DTinfo are unchanged.
- **Build once** — `./build.sh` compiles the core and runs its C++ unit
  tests; `install.sh` does it automatically before creating the desktop
  entry.

Full history and every past release: **[docs/README.md](docs/README.md)**.

## Screenshots

| Split view (`Ctrl+Shift+E`) | Light theme |
|---|---|
| ![Split view](docs/pic/screenshot-split.png) | ![Light theme](docs/pic/screenshot-light.png) |

## Features

- **Real terminal**: PTY with job control (`Ctrl+C`, `Ctrl+Z`), `isatty()`,
  `stty size`, `ssh`, `sudo`, `tmux`, `vim`, `less`, `htop`.
- **Wide ANSI/xterm support** through the native C++ engine: cursor
  addressing, erase/insert/delete, scroll regions, autowrap, alternate screen,
  origin mode, character sets, 16/256/true-colour SGR, bold, italic,
  underline, reverse, strikethrough.
- **Tabs**: per-tab shell, hover close buttons, middle-click to close,
  double-click to rename, restart, duplicate, drag to reorder.
- **Split view**: `Ctrl+Shift+E` left/right, `Ctrl+Shift+O` top/bottom; closing
  a pane's last tab removes the pane.
- **Immersive mode** (`F11`): frameless fullscreen, chrome hidden, reveal the
  tabs by touching the top edge. `Shift+F11` is plain fullscreen.
- **DTinfo**: draw the app icon as inline terminal art together with the
  version info; also prints automatically in every new tab.
- **Styled prompts**: presets with truecolour icons (❯ ➜ 🐳), custom symbol and
  colours, optional `username@host`, powerline segments, live preview.
- **Scrollback** (default 5000 lines, configurable), mouse wheel and scrollbar.
- **Session restore**: layout, tabs and working directories survive a restart.
- **Clickable output**: Ctrl+click URLs, paths and `file:line:col` locations.
- **Activity dots**: background tabs mark themselves when new output arrives.
- **Broadcast input** (`Ctrl+Shift+I`) and a **command palette** (`Ctrl+Shift+P`).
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

The installer builds the C++ core, creates `.venv`, installs the Python
dependencies and adds **DeepTerminal** to the application menu (with icon and
desktop entry).

### Run without installing

```bash
git clone https://github.com/AzenDev2026/DeepTerminal.git
cd DeepTerminal
./build.sh
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
.venv/bin/python deepter.py
```

### Uninstall

```bash
bash install.sh --uninstall
```

### Requirements

- Linux (X11 or Wayland; tested on KDE Wayland)
- Python 3.10+ (3.14 tested)
- PyQt6 (installed by the installer)
- CMake 3.16+ and a C++20 compiler (g++ 11+ or clang++ 14+) to build the
  native core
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
| `F11` | Immersive fullscreen (frameless, no tab bar) |
| `Shift+F11` | Plain fullscreen |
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
| Symbol / colours | Override the preset's prompt icon and truecolour segments. |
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
- Selection/search anchors can drift if new output arrives while you interact
  with scrollback; the viewport itself stays anchored.
- Linux only.

## Development

```
deepter.py                 launcher: argument parsing, QApplication, main window
build.sh                   builds the C++ core + copies the .so + runs ctest
native/
  CMakeLists.txt           CMake project for libdeepterminal_core.so
  include/deepterminal_core.h   stable C ABI used by Python
  src/terminal.{h,cpp}     VT/xterm parser, cell grid, scrollback, reflow
  src/pty_process.{h,cpp}  forkpty, reader thread, resize, signals, waitpid
  src/c_api.cpp            C ABI wrapper around the C++ classes
  tests/core_test.cpp      native core unit checks
deepterminal/
  native.py                ctypes bindings for the C ABI
  config.py                QSettings wrapper, themes, application constants
  promptstyle.py           styled prompt presets, PS1/prompt builders, preview
  art.py                   chafa-style icon art for DTinfo (half blocks)
  about.py                 DTinfo text + shell-side marker
  shells.py                shell profiles, prompt setup, environment
  ptyproc.py               Qt wrapper around the native PTY queue
  emulator.py              Python adapter over the native screen
  view.py                  QPainter terminal widget: input, selection, search, IME
  find_dialog.py           non-modal find bar
  settings_dialog.py       sidebar settings dialog with the prompt designer
  window.py                split view, tabs, shortcuts, menus, status bar
tests/smoke_test.py        headless checks (offscreen Qt, real bash PTY)
tests/make_screenshot.py   regenerates docs/pic/screenshot.png offscreen
```

The Qt view paints the native cell grid directly: theme tokens come from
`config.py`, selection and search highlights are painted in the same grid, and
keyboard/mouse/IME events are translated to the byte sequences a real terminal
sends. The C++ core exposes cells through a small C ABI instead of binding a
Python extension module, which keeps the build a plain CMake shared library.

## Tests

The headless suite drives a real `bash` on the native PTY and checks the
emulator, key encoding, alternate screen, colours, scrollback, selection,
clipboard, search, mouse reporting, split view, DTinfo art and resize:

```bash
./build.sh
QT_QPA_PLATFORM=offscreen .venv/bin/python tests/smoke_test.py
```

`./build.sh` also runs the C++ core tests through CTest. To run them directly:

```bash
ctest --test-dir build/native --output-on-failure
```

## License

GPL-3.0. See [LICENSE](LICENSE).
