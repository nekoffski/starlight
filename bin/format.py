#!/usr/bin/env python3
"""Format the current checkout's tracked and untracked C++ sources."""

import argparse
import os
import shlex
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", default="clang-format")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()

    output = subprocess.check_output(
        [
            "git", "ls-files", "--cached", "--others", "--exclude-standard", "-z",
            "--", "*.cpp", "*.hh", "*.h", "*.mm",
        ],
        cwd=ROOT,
    )
    paths = sorted({os.fsdecode(path) for path in output.split(b"\0") if path})
    files = [
        path for path in paths
        if (ROOT / path).is_file() and not (ROOT / path).is_symlink()
    ]
    if not files:
        return 0

    tool = shlex.split(args.tool)
    flags = ["--dry-run", "--Werror"] if args.check else ["-i"]
    if args.check:
        subprocess.run([*tool, "--version"], check=True)
    return subprocess.run([*tool, *flags, "--", *files], cwd=ROOT).returncode


if __name__ == "__main__":
    raise SystemExit(main())
