#!/usr/bin/env python3
"""Minimal client for ti99sim-console --harness."""

from __future__ import annotations

import argparse
import subprocess
import sys
from typing import Iterable, List


def command_stream(args: List[str]) -> Iterable[str]:
    if args:
        for cmd in args:
            yield cmd
        return

    for line in sys.stdin:
        cmd = line.rstrip("\r\n")
        if cmd:
            yield cmd


def main() -> int:
    parser = argparse.ArgumentParser(description="Send commands to ti99sim harness mode.")
    parser.add_argument("binary", help="Path to ti99sim-console executable")
    parser.add_argument("commands", nargs="*", help="Commands to send (otherwise read from stdin)")
    ns = parser.parse_args()

    proc = subprocess.Popen(
        [ns.binary, "--harness"],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=sys.stderr,
        text=True,
        bufsize=1,
    )

    assert proc.stdin is not None
    assert proc.stdout is not None

    ready = proc.stdout.readline().rstrip("\r\n")
    if ready != "READY":
        print(f"unexpected startup response: {ready!r}", file=sys.stderr)
        proc.kill()
        return 1

    print(ready)
    for cmd in command_stream(ns.commands):
        proc.stdin.write(cmd + "\n")
        proc.stdin.flush()

        line = proc.stdout.readline()
        if line == "":
            print("harness terminated unexpectedly", file=sys.stderr)
            return 1

        print(line.rstrip("\r\n"))

        if cmd.lower() in {"exit", "quit"}:
            break

    proc.stdin.close()
    return proc.wait()


if __name__ == "__main__":
    raise SystemExit(main())
