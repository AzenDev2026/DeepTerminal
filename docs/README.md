# DeepTerminal — Release History

Every release and what changed in it. The main project page lives in
[../README.md](../README.md).

## Contents

- [6.0.x](#60x)
  - [6.0.0](#600--2026-12-13)
- [5.0.x](#50x)
  - [5.0.0](#500--2026-12-13)
- [3.0.x](#30x)
  - [3.0.0](#300--2026-12-01)
- [2.8.x](#28x)
  - [2.8.0](#280--2026-11-30)
- [2.7.x](#27x)
  - [2.7.4](#274--2026-11-23)
  - [2.7.3](#273--2026-11-23)
  - [2.7.2](#272--2026-11-23)
  - [2.7.0](#270--2026-11-23)
- [2.6.x](#26x)
  - [2.6.7](#267--2026-11-22)
  - [2.6.6](#266--2026-11-22)
  - [2.6.5](#265--2026-11-21)
  - [2.6.1](#261--2026-11-21)
  - [2.6.0](#260--2026-11-20)
- [2.5.x](#25x)
  - [2.5.1](#251)
- [2.1](#21)
- [Beta 2 and Beta 1](#beta-2-and-beta-1)
- [Screenshots](#screenshots)

## 6.0.x

### 6.0.0 — 2026-12-13

The **native-window** release: DeepTerminal's GUI moved from PyQt6 to a C++
Qt6 application, completing most of the C++ migration started in 5.0.0.
Python remains the shell-integration helper and the legacy fallback UI.

- **C++ Qt6 window** (`native/qt/`) — QMainWindow with tabs, split panes,
  menus, status bar, settings dialog, find bar, immersive fullscreen and
  session restore. `deepter.py` now execs `build/native/deepterminal-qt`;
  `--legacy` still starts the Python window.
- **C++ terminal widget** — paints the native screen cells directly with
  QPainter: themes, truecolour SGR, bold/italic/underline/strike, cursor and
  blink, selection, search highlights, IME pre-edit, mouse reporting, links,
  scrollback, paste guard, zoom and auto font. Input keys are encoded to the
  same byte sequences as before.
- **DTinfo refresh** — reports `DeepTerminal 6.0.0 — native Qt6 / C++
  terminal`, the Qt version, the C++ core version, PowerShell/Bash versions
  and the kernel, with the inline half-block icon art retained.
- **C++ codeout** — the invisible shell marker starts the fake boot log in
  the Qt widget; `codeout [time] [speed]`, `stop`, `help` and Ctrl+C work
  without a second Python process.
- **Python profile helper** — `deepterminal/profilehelper.py` emits the tab's
  `argv`, prompt setup and echo flag as JSON, reusing the existing prompt
  designer, DTinfo/codeout shell functions and shell resolution. On failure
  the Qt app falls back to a plain shell.
- **Tabs/splits/session** — activity dots, broadcast input, rename/middle-click
  close, split orientation nesting, and `session.json` restore are implemented
  in C++ with the same settings keys as the Python UI.
- **Build/test** — `build.sh` now builds core + Qt6 app and runs CTest:
  native-core plus a headless `qt-frontend` test covering startup, output,
  `stty size`, resize, alternate screen, DTinfo, codeout, search, selection,
  clipboard, tabs, splits, settings and session restore.
- **Version 6.0.0** — Python `APP_VERSION`, `DT_CORE_VERSION`, CMake project,
  `--version`, About and DTinfo all agree.

Known boundary: the advanced prompt colour editor remains in the legacy
Python settings for now; Qt6 Settings covers preset/symbol/custom format/
user@host/powerline mode.

## 5.0.x

### 5.0.0 — 2026-12-13

The **native-core** release: the first stage of moving DeepTerminal's main
implementation from Python to C++20. The Qt user interface and the shell /
prompt / `codeout` integration stay in Python; the terminal engine and the
PTY process are now native.

- **New C++20 screen engine** (`native/src/terminal.cpp`) — written from
  scratch, no pyte: UTF-8 decoding, CSI/ESC/OSC parsing, cursor addressing,
  scroll regions, alternate screen (47/1047/1049), origin mode, DEC special
  graphics, insert/delete, tab stops, 16/256/true-colour SGR, title reporting,
  bell and DSR/DA replies.
- **Native scrollback and reflow** — soft-wrap tracking, bounded scrollback,
  wide-cell handling and re-wrapping on resize are implemented in the core.
  Growing the window pads below the content instead of sinking the prompt;
  shrinking it removes padding before pushing text into history.
- **Native PTY** (`native/src/pty_process.cpp`) — `forkpty`, `execvpe`,
  a reader thread, a bounded output queue, `TIOCSWINSZ`, process-group
  `SIGHUP`/`SIGKILL` and `waitpid` reaping. Python only drains bytes and
  emits the Qt signals.
- **C ABI + ctypes bridge** — `native/include/deepterminal_core.h` is a stable
  C interface; `deepterminal/native.py` wraps it with `ctypes`. No Python
  extension module, no pybind11, no extra runtime dependency.
- **Python adapter keeps the old surface** — `TerminalScreen` still exposes
  `buffer`, `history`, `cursor`, cells and modes, so the 1500-line Qt view
  keeps working with only small paint/scrollback adjustments.
- **Build and tests** — `build.sh` builds the shared library, copies it next
  to the package, runs CTest (`native/tests/core_test.cpp`) and works from
  `install.sh` too. The existing headless smoke suite still drives a real
  bash on a PTY and passes.
- **Version 5.0.0** — `APP_VERSION`, DTinfo, the About dialog and
  `--version` now report 5.0.0 and show the C++ core version instead of pyte.

This is deliberately a partial rewrite: the UI, settings, prompt designer,
session restore and shell integration remain Python for now — the terminal
data path (PTY → parser → screen → cells) is what moved.

## 3.0.x

### 3.0.0 — 2026-12-01

The "workspace" release. Everything here is about keeping context between
sessions and making the tabs work together.

- **Session restore** — on exit DeepTerminal saves the splitter tree (panes,
  orientation and sizes), every tab's shell and the shell's current working
  directory (read from `/proc/<pid>/cwd`) to `session.json` next to the
  settings file. The next start rebuilds the layout and `cd`s each shell back
  into place. Toggle: *Settings → Restore tabs, splits and folders on start*.
- **Clickable output** — Ctrl+click a URL, `www.` address, `~/path` or a
  `file.py:12:3` location and it opens in the browser / file manager. The
  cursor turns into a pointer while Ctrl is held over something clickable.
  Paths are resolved against the shell's working directory; missing files are
  simply ignored.
- **Activity dots** — a background tab that receives output gets `● ` in front
  of its title; switching to the tab clears it.
- **Broadcast input (`Ctrl+Shift+I`)** — keystrokes go to every terminal view in
  the window (written straight to each PTY, so nothing is echoed twice). The
  status bar shows `⇄ broadcast` while it is on.
- **Paste guard** — pasting text that contains line breaks asks for
  confirmation first (default on, *Settings → Ask before pasting several
  lines*).
- **Copy on select** — optional X11-style copy as soon as a selection is made.
- **Command palette (`Ctrl+Shift+P`)** — a fuzzy-searchable list of window
  actions (new tabs, splits, rename, find, copy-all, broadcast, immersive,
  settings, about). `Up`/`Down` navigate, `Enter` runs, `Esc` closes.
- Settings page gained the three new behaviour switches; `APP_VERSION` is now
  `3.0.0`.

## 2.8.x

### 2.8.0 — 2026-11-30

- **Copy All Output** — `Ctrl+Shift+A` copies the complete buffer (scrollback
  plus the visible screen) to the clipboard in one keystroke, without
  selecting anything first. The status bar reports “Copied N lines to
  clipboard”, and the right-click menu gains **Copy All Output**. In the
  alternate screen (`vim`, `less`, `htop`) it copies the visible screen, so a
  pager page can be grabbed quickly.
- **Auto-scroll while drag-selecting** — dragging the pointer above the top or
  below the bottom edge of the terminal keeps scrolling the viewport in that
  direction and grows the selection with it, so a selection can run through
  thousands of scrollback lines. The speed scales with the distance from the
  edge (1–6 lines per 40 ms tick).
- **Selections stay on their text** when the shell prints new output while a
  selection exists: the endpoints now move with the content instead of
  staying at fixed screen rows.
- Tests: copy-all and `Ctrl+Shift+A`, upward/downward auto-scroll, selection
  anchoring while output scrolls.

## 2.7.x

### 2.7.4 — 2026-11-23

- **DTinfo now draws the icon as chafa-style inline terminal art**: the app
  icon (`deepterm.png`) is rendered straight into the terminal with half-block
  characters (`▀`, upper pixel as foreground, lower pixel as background,
  truecolour). Contrast is lifted from the icon's own luminance range, so it
  stays readable on dark and light themes. The version info sits on the right
  (fastfetch/sysfetch layout) and gains a Kernel line. The floating image
  banner is gone.
- New `art.py` module and rendering tests.
- The art adapts to the window width: 28×14 cells on wide tabs, 20×10 on
  medium ones, and info-only in very narrow split panes.

### 2.7.3 — 2026-11-23

- Fixed **DTinfo printing twice**: the marker scanner matched the oscillator
  marker but never consumed the matched bytes, so the next output chunk
  matched it again. Matched bytes are now consumed (same fix for `codeout`),
  with regression tests.

### 2.7.2 — 2026-11-23

- Fixed **colourless powerline prompts**: when the launch environment contains
  `NO_COLOR` (some launchers and CI-like contexts set it), PowerShell 7.2+
  switches `$PSStyle.OutputRendering` to `PlainText` and silently strips every
  ANSI sequence from the prompt. DeepTerminal now removes `NO_COLOR` /
  `CLICOLOR` for the shell it starts, so truecolour prompts look as designed.

### 2.7.0 — 2026-11-23

- New **split view**: `Ctrl+Shift+E` splits left/right, `Ctrl+Shift+O` splits
  top/bottom (Konsole style). Every pane keeps its own tabs; closing a pane's
  last tab removes the pane.
- **DTinfo is no longer a character box**: the shell side only prints an
  invisible OSC marker and DeepTerminal renders the icon and version info
  client-side.

## 2.6.x

### 2.6.7 — 2026-11-22

- `codeout` polish: tags use only four colours — vivid red errors, bright green
  successes, orange loading, bright white for everything else — and the stream
  mixes in longer kernel-log style lines (paths, timestamps, hex addresses) so
  it reads like a real boot console.

### 2.6.6 — 2026-11-22

- New **immersive mode**: press `F11` for a frameless fullscreen terminal with
  no tab bar and no status bar. Move the mouse to the very top edge to reveal
  the tabs; `F11` again exits. `Shift+F11` keeps the old plain fullscreen.
- The Appearance page gains a **Pure Black** theme: the same dark palette with a
  true `#000000` background.

### 2.6.5 — 2026-11-21

- New **`codeout`** easter egg: type `codeout` in a Bash or PowerShell tab and
  the screen floods with a fake "system boot" log
  (`[successful]eating a pizza`, `[error]dont want to go to school`,
  `[loading]system DeepTerminal`, …).
- Tune it with `codeout 3s`, `codeout fast`, `codeout super`,
  `codeout 3s super`. Every 60 lines the oldest 30 are cleaned up so the flood
  never piles up. Defaults live in
  `~/.config/AzenDev/DeepTerminal/codeout-conf.txt`:

  ```
  #code output config
  #just for fun
  [time]:3s
  [speed]:super
  ```

- `codeout stop` ends the show, `codeout conf` prints the config path.

### 2.6.1 — 2026-11-21

- Fixed the garbled banner on first open (it now renders line-aligned instead of
  drifting right).
- Runs `clear` automatically each time a Bash or PowerShell tab opens
  (toggle in Settings → General).
- The prompt stays in place instead of sinking when the window grows.

### 2.6.0 — 2026-11-20

- Resizing the window no longer clears the screen (reflow only).
- New **auto font size**: the font scales with the window area (6–32 pt,
  toggle in Settings → Appearance).
- Every new tab shows an **About DeepTerminal** banner.
- The in-terminal about command is back: type **`DTinfo`** in a Bash or
  PowerShell tab.

## 2.5.x

### 2.5.1

- Resizing the window re-wraps the screen and scrollback at the new width
  instead of clipping text.

## 2.1

- Modern tab strip (accent underline, hover close buttons, middle-click close).
- **Customisable prompts**: presets (Arrow, Angled, Minimal, Powerline,
  Whale, …), custom symbol and colours, live preview in Settings. The prompt is
  injected into Bash (`PS1`) and PowerShell (a `prompt` function) with
  truecolour SGR, and the injected setup line itself is never echoed.

## Beta 2 and Beta 1

Beta 2 rewrote the terminal core: Beta 1 piped `pwsh` through `QProcess`;
Beta 2 runs the shell on a real PTY and rendered it with pyte (5.0.0 replaced
that Python engine with the native C++ core described above). Full-screen
programs, job control, colours and window resizing behave like a normal
terminal.

## Screenshots

| Dark theme / DTinfo art | Split view | Light theme |
|---|---|---|
| ![dark](pic/screenshot.png) | ![split](pic/screenshot-split.png) | ![light](pic/screenshot-light.png) |

Everything lives in [`pic/`](pic/). Regenerate the main screenshot with:

```bash
QT_QPA_PLATFORM=offscreen .venv/bin/python tests/make_screenshot.py
```
