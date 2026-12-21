#!/usr/bin/env python3
"""End-to-end test of `syntra-cli`: file names outside ASCII, rendering a part of a song, JSON output.
Usage: test_cli.py --cli <syntra-cli> --project <song.snt>"""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

failures = []


def check(cond, what):
    print(("ok   " if cond else "FAIL ") + what)
    if not cond:
        failures.append(what)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cli", required=True)
    parser.add_argument("--project", required=True)
    args = parser.parse_args()

    def run(*arguments):
        return subprocess.run([args.cli, *arguments], capture_output=True, timeout=120)

    with tempfile.TemporaryDirectory() as folder:
        song = os.path.join(folder, "Übung größer.snt")
        shutil.copyfile(args.project, song)
        midi = os.path.join(folder, "Lied für Köln.mid")
        r = run("export-midi", song, midi)
        check(r.returncode == 0, f"opens a file with umlauts in its name {r.stderr!r}")
        check(os.path.isfile(midi), f"writes a file with umlauts in its name {sorted(os.listdir(folder))}")

        def render(name, *options):
            out = os.path.join(folder, name)
            r = run("render", song, out, "--tail", "0", "--json", *options)
            check(r.returncode == 0 and os.path.isfile(out), f"renders {name} {r.stderr!r}")
            check(b"\r\r" not in r.stdout, f"{name}: no doubled line ends")
            return json.loads(r.stdout.decode("utf-8"))

        whole = render("whole.wav")
        check(os.path.basename(whole["file"]) == "whole.wav", "JSON names the file")
        first, second = render("first.wav", "--to", "8"), render("second ü.wav", "--from", "8", "--to", "16")
        check(abs(first["durationSeconds"] - second["durationSeconds"]) < 0.01, "8 beats are as long as 8 beats")
        check(0 < first["durationSeconds"] < whole["durationSeconds"], "a part is shorter than the song")
        rest = render("rest.wav", "--from", "8")
        check(abs(first["durationSeconds"] + rest["durationSeconds"] - whole["durationSeconds"]) < 0.01, "both parts make the song")

        bad = os.path.join(folder, "bad.wav")
        for options in (["--from", "x"], ["--from", "1.2.3"], ["--from", "."], ["--from"], ["--to", "0"], ["--from", "100000"], ["--pattern", "--to", "4"]):
            check(run("render", song, bad, *options).returncode == 1 and not os.path.exists(bad), f"refuses {options}")

    print(f"{len(failures)} failures" if failures else "all ok")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
