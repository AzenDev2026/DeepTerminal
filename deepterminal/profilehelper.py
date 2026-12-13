"""Emit a shell profile (argv, prompt setup, echo flag) as JSON.

The C++ Qt6 frontend uses this small Python helper so the existing prompt
designer, DTinfo/codeout setup and shell resolution keep working unchanged.
On any error the helper prints a JSON object with an ``error`` key.
"""

from __future__ import annotations

import argparse
import json
import sys

from .config import Config
from .shells import ShellError, resolve_profile


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="deepterminal-profilehelper")
    parser.add_argument("--shell", default="", help="pwsh, bash or custom")
    parser.add_argument("--command", default="", help="override the custom shell command")
    args = parser.parse_args(argv)

    config = Config()
    if args.command.strip():
        config.set("custom_shell", args.command)
    try:
        profile = resolve_profile(config, args.shell or None)
    except ShellError as error:
        print(json.dumps({"error": str(error)}))
        return 2
    except Exception as error:  # pragma: no cover - defensive
        print(json.dumps({"error": f"{type(error).__name__}: {error}"}))
        return 2

    print(
        json.dumps(
            {
                "key": profile.key,
                "label": profile.label,
                "argv": list(profile.argv),
                "prompt_command": profile.prompt_command or "",
                "echo_off": bool(profile.echo_off),
            },
            ensure_ascii=False,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
