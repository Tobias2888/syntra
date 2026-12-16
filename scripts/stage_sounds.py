#!/usr/bin/env python3
"""Puts the sounds that installers ship into a folder (Session A, issue #66).

Usage: python3 scripts/stage_sounds.py <out-dir>

Downloads the "core" sound content with scripts/fetch_content.py (sha256-checked, cached in content/cache) and writes
  <out-dir>/FluidR3_GM.sf2            General MIDI SoundFont for the ready-made instruments (builtin:multisampler)
  <out-dir>/FluidR3_GM-LICENSE.txt    its license (MIT), from the original archive
SoundLibrary::getFile() looks for them in <exe>/Instruments (Windows), <exe>/../share/syntra/Instruments (Linux)
and <exe>/../Resources/Instruments (macOS).
"""
import pathlib
import shutil
import subprocess
import sys
import tarfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
PACKAGE = "fluidr3-gm"
FILES = {"FluidR3_GM.sf2": "FluidR3_GM.sf2", "COPYING": "FluidR3_GM-LICENSE.txt"}


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    out = pathlib.Path(sys.argv[1]).resolve()
    out.mkdir(parents=True, exist_ok=True)

    subprocess.run([sys.executable, str(ROOT / "scripts" / "fetch_content.py"), "fetch", PACKAGE], check=True, cwd=ROOT)
    archives = sorted((ROOT / "content" / "cache" / PACKAGE).glob("*.tar.gz"))
    if not archives:
        print(f"no archive for {PACKAGE} in content/cache", file=sys.stderr)
        return 1

    found = set()
    with tarfile.open(archives[0], "r:gz") as tar:
        for member in tar:
            name = member.name.rsplit("/", 1)[-1]
            # only the top folder's files: the archive also has other SoundFonts and docs
            if member.isfile() and name in FILES and member.name.count("/") <= 1 and name not in found:
                with tar.extractfile(member) as src, open(out / FILES[name], "wb") as dst:
                    shutil.copyfileobj(src, dst)
                found.add(name)
    missing = set(FILES) - found
    if missing:
        print(f"not in the archive: {', '.join(sorted(missing))}", file=sys.stderr)
        return 1
    for target in FILES.values():
        print(f"{out / target}  {(out / target).stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
