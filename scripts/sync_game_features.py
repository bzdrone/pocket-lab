#!/usr/bin/env python3
"""Copy Kconfig boolean feature choices into a game's generated YAML line."""

import argparse
import json
from pathlib import Path
import re
import sys
from tempfile import NamedTemporaryFile


PROJECT = Path(__file__).resolve().parents[1]
HEADER = b"# Generated feature list from game.conf. Edit game.conf and sync."
ASSIGNMENT = re.compile(r"CONFIG_([A-Z][A-Z0-9_]*)=([yn])")
DISABLED = re.compile(r"# CONFIG_([A-Z][A-Z0-9_]*) is not set")


def read_features(path):
    choices = {}
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        assignment = ASSIGNMENT.fullmatch(line)
        disabled = DISABLED.fullmatch(line)
        if assignment:
            symbol, value = assignment.groups()
        elif disabled:
            symbol, value = disabled[1], "n"
        elif not line or (line.startswith("#") and not line.startswith("# CONFIG_")):
            continue
        else:
            raise ValueError(f"{path}:{number}: expected a boolean Kconfig feature choice")
        if symbol in choices:
            raise ValueError(f"{path}:{number}: duplicate CONFIG_{symbol}")
        choices[symbol] = value == "y"
    return sorted(symbol.lower() for symbol, enabled in choices.items() if enabled)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_dir", type=Path, help="directory containing game.conf and game.yaml")
    args = parser.parse_args()

    try:
        game = args.game_dir.resolve()
        config = (game / "game.conf").resolve()
        output = (game / "game.yaml").resolve()
        if not all(path.is_relative_to(PROJECT / "games") for path in (game, config, output)):
            raise ValueError("game files must be inside the project's games directory")
        features = read_features(config)
        original = output.read_bytes()
        lines = original.splitlines(keepends=True)
        if len(lines) < 2 or lines[0].rstrip(b"\r\n") != HEADER or not re.fullmatch(
            rb"features: \[[^\r\n]*\]", lines[1].rstrip(b"\r\n")
        ):
            raise ValueError(f"{output}: expected a generated features line at the top")
        ending = lines[1][len(lines[1].rstrip(b"\r\n")):]
        lines[1] = ("features: " + json.dumps(features)).encode("utf-8") + ending
        updated = b"".join(lines)
        if updated != original:
            with NamedTemporaryFile(dir=output.parent, delete=False) as stream:
                temporary = Path(stream.name)
                try:
                    stream.write(updated)
                    stream.close()
                    temporary.chmod(output.stat().st_mode & 0o777)
                    temporary.replace(output)
                finally:
                    temporary.unlink(missing_ok=True)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
