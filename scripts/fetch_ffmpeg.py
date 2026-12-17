#!/usr/bin/env python3
"""Fetches the ffmpeg that the Windows and macOS installers ship (Session A, PLAN M5/M6).

Usage: python3 scripts/fetch_ffmpeg.py <windows|macos> <out-dir>

Downloads a pinned FFmpeg build, checks its sha256 and writes <out-dir>/ffmpeg(.exe) plus the license and a README with
the source information. Linux packages use the system's ffmpeg (a dependency of the Arch package; AppImage users install
it). src/io/Export.cpp finds a bundled ffmpeg next to the program (Windows) or in ../Resources (macOS).
"""
import hashlib
import io
import pathlib
import shutil
import stat
import sys
import urllib.request
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILDS = {
    "windows": {
        "url": "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip",
        "sha256": "b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd",
        "member": "ffmpeg-9.1-essentials_build/bin/ffmpeg.exe",
        "name": "ffmpeg.exe",
    },
    "macos": {
        "url": "https://ffmpeg.martin-riedl.de/download/macos/amd64/1795212433_9.1/ffmpeg.zip",
        "sha256": "35b3d82cccc2c1d644d49d15f5e57eb913a08ef68f798042c90eecec62c51f1e",
        "member": "ffmpeg",
        "name": "ffmpeg",
    },
}


def main() -> int:
    if len(sys.argv) != 3 or sys.argv[1] not in BUILDS:
        print(__doc__)
        return 2
    build = BUILDS[sys.argv[1]]
    out = pathlib.Path(sys.argv[2]).resolve()
    out.mkdir(parents=True, exist_ok=True)

    cache = ROOT / "content" / "cache" / "ffmpeg" / (sys.argv[1] + ".zip")
    cache.parent.mkdir(parents=True, exist_ok=True)
    if not cache.exists() or hashlib.sha256(cache.read_bytes()).hexdigest() != build["sha256"]:
        print(f"download {build['url']}")
        request = urllib.request.Request(build["url"], headers={"User-Agent": "syntra-packaging"})
        with urllib.request.urlopen(request, timeout=600) as response:
            data = response.read()
        digest = hashlib.sha256(data).hexdigest()
        if digest != build["sha256"]:
            print(f"checksum mismatch: {digest}", file=sys.stderr)
            return 1
        cache.write_bytes(data)

    with zipfile.ZipFile(io.BytesIO(cache.read_bytes())) as archive:
        with archive.open(build["member"]) as src, open(out / build["name"], "wb") as dst:
            shutil.copyfileobj(src, dst)
    target = out / build["name"]
    target.chmod(target.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    for extra in ("COPYING-GPLv3.txt", "README-ffmpeg.txt"):
        shutil.copy(ROOT / "packaging" / "ffmpeg" / extra, out / extra)
    print(f"{target}  {target.stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
