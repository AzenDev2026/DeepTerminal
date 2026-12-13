#!/usr/bin/env python3
"""DeepTerminal — a native Qt terminal for PowerShell, Bash and any shell.

This is the launcher. The application itself lives in the ``deepterminal``
package. The primary window is the C++ Qt6 application in build/native/
deepterminal-qt; this launcher execs it. Pass --legacy to run the old Python
PyQt6 window instead.
"""

from __future__ import annotations

import argparse
import os
import sys

try:
    from deepterminal.config import APP_NAME, APP_VERSION, Config, program_dir
except ImportError as error:  # PyQt6 or the package itself is missing.
    print(
        f"DeepTerminal cannot start: {error}\nRun ./install.sh to create the "
        "virtual environment and install the dependencies.",
        file=sys.stderr,
    )
    raise SystemExit(1)


def qt_binary():
    """Path to the native Qt6 frontend, or None when it has not been built."""
    override = os.environ.get("DEEPTERMINAL_QT", "").strip()
    if override:
        return override if os.path.isfile(override) else None
    root = program_dir()
    for candidate in (root / "build" / "native" / "deepterminal-qt", root / "deepterminal-qt"):
        if candidate.is_file():
            return str(candidate)
    return None


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="deepterminal",
        description="DeepTerminal — a native Qt terminal for PowerShell, Bash and any shell.",
    )
    parser.add_argument("--version", action="version", version=f"{APP_NAME} {APP_VERSION}")
    parser.add_argument(
        "--shell",
        choices=["pwsh", "bash", "custom"],
        help="Shell for the first tab (default: the saved setting)",
    )
    parser.add_argument(
        "--command",
        metavar="COMMAND",
        help='Custom shell command used with --shell custom, e.g. "fish -i"',
    )
    parser.add_argument(
        "--working-dir",
        metavar="DIR",
        help="Start directory for the first tab (default: home, or the saved setting)",
    )
    parser.add_argument(
        "--legacy",
        action="store_true",
        help="Run the old Python/PyQt6 window instead of the C++ Qt6 frontend",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    raw = list(sys.argv[1:] if argv is None else argv)
    if "--legacy" not in raw and "--help" not in raw and "-h" not in raw:
        binary = qt_binary()
        if binary:
            environment = os.environ.copy()
            environment["DEEPTERMINAL_ROOT"] = str(program_dir())
            environment["DEEPTERMINAL_PYTHON"] = sys.executable
            try:
                os.execve(binary, [binary, *raw], environment)
            except OSError as error:
                print(f"warning: cannot start the Qt6 frontend ({error}); "
                      "falling back to the Python window.", file=sys.stderr)
        else:
            print("note: the C++ Qt6 frontend is not built; running the legacy "
                  "Python window. Run ./build.sh to build it.", file=sys.stderr)

    args, qt_args = build_parser().parse_known_args(raw)

    try:
        from deepterminal import native

        native.load_library()
    except (ImportError, RuntimeError, AttributeError) as error:
        print(f"DeepTerminal cannot start: {error}", file=sys.stderr)
        return 1
    if native.version() != APP_VERSION:
        print(
            f"warning: native core {native.version()} does not match "
            f"DeepTerminal {APP_VERSION}; run ./build.sh to rebuild it.",
            file=sys.stderr,
        )

    from PyQt6.QtGui import QIcon
    from PyQt6.QtWidgets import QApplication

    from deepterminal.window import MainWindow

    app = QApplication([sys.argv[0], *qt_args])
    app.setApplicationName(APP_NAME)
    app.setApplicationDisplayName(APP_NAME)
    app.setOrganizationName("AzenDev")
    app.setDesktopFileName("deepterminal")
    icon_path = program_dir() / "deepterm.png"
    if icon_path.exists():
        app.setWindowIcon(QIcon(str(icon_path)))

    config = Config()
    if args.command:
        config.set("custom_shell", args.command)
    window = MainWindow(config=config, shell_key=args.shell, working_dir=args.working_dir)
    window.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
