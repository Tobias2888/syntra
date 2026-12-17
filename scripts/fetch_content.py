#!/usr/bin/env python3
from __future__ import annotations

import argparse
import hashlib
import json
import platform
import re
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any

Entry = dict[str, Any]
Download = dict[str, Any]
Manifest = dict[str, Any]

ROOT: Path = Path(__file__).resolve().parent.parent
MANIFEST_PATH: Path = ROOT / "content" / "manifest.json"
CACHE_PATH: Path = ROOT / "content" / "cache"
CREDITS_PATH: Path = ROOT / "docs" / "licenses" / "THIRD_PARTY.md"

SCHEMA_VERSION: int = 1
KINDS: tuple[str, ...] = ("instrument", "effect", "samples", "font", "library")
PLATFORMS: tuple[str, ...] = ("any", "linux-x64", "windows-x64", "macos")
DELIVERIES: tuple[str, ...] = ("repository", "program", "core", "bundle", "optional", "source", "vendor")
INSTALLER_DELIVERIES: tuple[str, ...] = ("core", "bundle")
REQUIRED_FIELDS: dict[str, type] = {
    "id": str,
    "name": str,
    "kind": str,
    "version": str,
    "homepage": str,
    "license": str,
    "licenseUrl": str,
    "redistributable": bool,
    "delivery": str,
    "linuxAvailable": bool,
    "downloads": list,
}
OPTIONAL_FIELDS: tuple[str, ...] = ("sourceUrl", "sourceLicense", "attribution", "notes", "rolling")
DELIVERY_TITLES: dict[str, str] = {
    "repository": "Part of the SYNTRA repository",
    "program": "Built into the program",
    "core": "Core content (always in the installer)",
    "bundle": "Bundled plugins (in the installer, where a build exists for the OS)",
    "optional": "Optional downloads (Content Manager)",
    "source": "Open source without a usable official binary (not shipped yet)",
    "vendor": "Not redistributed by SYNTRA (link to the vendor only)",
}

ID_PATTERN: re.Pattern[str] = re.compile(r"[a-z0-9]+(-[a-z0-9]+)*")
SHA256_PATTERN: re.Pattern[str] = re.compile(r"[0-9a-f]{64}")
CHUNK_SIZE: int = 1 << 20
TIMEOUT_SECONDS: int = 60
ATTEMPTS: int = 3


class ContentError(Exception):
    pass


def load_manifest(path: Path) -> Manifest:
    return json.loads(path.read_text(encoding="utf-8"))


def save_manifest(path: Path, manifest: Manifest) -> None:
    path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def is_https(url: Any) -> bool:
    return isinstance(url, str) and url.startswith("https://")


def file_name(url: str) -> str:
    name: str = urllib.parse.unquote(urllib.parse.urlsplit(url).path).rsplit("/", 1)[-1]
    if name in ("", ".", "..") or "\\" in name or "\0" in name:
        raise ContentError(f"no usable file name in {url}")

    return name


def validate_download(entry_id: str, download: Download) -> list[str]:
    errors: list[str] = []
    if download.get("platform") not in PLATFORMS:
        errors.append(f"{entry_id}: unknown platform {download.get('platform')!r}")
    if not is_https(download.get("url")):
        errors.append(f"{entry_id}: download url must be https")
    if not isinstance(download.get("size"), int) or download["size"] <= 0:
        errors.append(f"{entry_id}: download size missing")
    if not isinstance(download.get("sha256"), str) or not SHA256_PATTERN.fullmatch(download["sha256"]):
        errors.append(f"{entry_id}: download sha256 missing or malformed")

    return errors


def validate_entry(entry: Entry) -> list[str]:
    entry_id: str = str(entry.get("id", "<no id>"))
    errors: list[str] = [
        f"{entry_id}: field {field!r} missing or not {kind.__name__}"
        for field, kind in REQUIRED_FIELDS.items()
        if not isinstance(entry.get(field), kind)
    ]
    if errors:
        return errors

    unknown: set[str] = set(entry) - set(REQUIRED_FIELDS) - set(OPTIONAL_FIELDS)
    errors += [f"{entry_id}: unknown field {field!r}" for field in sorted(unknown)]
    if not ID_PATTERN.fullmatch(entry_id):
        errors.append(f"{entry_id}: id must be kebab-case")
    if entry["kind"] not in KINDS:
        errors.append(f"{entry_id}: unknown kind {entry['kind']!r}")
    if entry["delivery"] not in DELIVERIES:
        errors.append(f"{entry_id}: unknown delivery {entry['delivery']!r}")
    if not is_https(entry["homepage"]) or not is_https(entry["licenseUrl"]):
        errors.append(f"{entry_id}: homepage and licenseUrl must be https")

    if entry["redistributable"] == (entry["delivery"] == "vendor"):
        errors.append(f"{entry_id}: delivery 'vendor' is required exactly when redistributable is false")
    if entry["delivery"] in ("repository", "program", "source", "vendor") and entry["downloads"]:
        errors.append(f"{entry_id}: delivery {entry['delivery']!r} must not list downloads")
    if entry["delivery"] in ("core", "bundle", "optional") and not entry["downloads"]:
        errors.append(f"{entry_id}: delivery {entry['delivery']!r} needs downloads")
    if "GPL" in entry["license"] and not is_https(entry.get("sourceUrl")):
        errors.append(f"{entry_id}: GPL content needs a sourceUrl")
    if entry["license"].startswith("CC-BY") and not entry.get("attribution"):
        errors.append(f"{entry_id}: {entry['license']} needs an attribution")

    for download in entry["downloads"]:
        errors += validate_download(entry_id, download)
    return errors


def validate_manifest(manifest: Manifest) -> list[str]:
    if manifest.get("schemaVersion") != SCHEMA_VERSION:
        return [f"schemaVersion must be {SCHEMA_VERSION}"]

    errors: list[str] = []
    seen: set[str] = set()
    for entry in manifest["entries"]:
        errors += validate_entry(entry)
        if entry.get("id") in seen:
            errors.append(f"{entry['id']}: duplicate id")
        seen.add(entry.get("id"))

    return errors


def current_platform() -> str:
    system: str = platform.system()
    if system == "Darwin":
        return "macos"
    if system == "Windows":
        return "windows-x64"

    return "linux-x64"


def select_downloads(
    manifest: Manifest, ids: list[str], include_optional: bool, platforms: set[str]
) -> list[tuple[Entry, Download]]:
    entries: dict[str, Entry] = {entry["id"]: entry for entry in manifest["entries"]}
    unknown: list[str] = [entry_id for entry_id in ids if entry_id not in entries]
    if unknown:
        raise ContentError(f"unknown content id: {', '.join(unknown)}")

    refused: list[str] = [entry_id for entry_id in ids if not entries[entry_id]["redistributable"]]
    if refused:
        raise ContentError(f"not redistributable, get it from the vendor: {', '.join(refused)}")

    deliveries: tuple[str, ...] = INSTALLER_DELIVERIES + (("optional",) if include_optional else ())
    chosen: list[Entry] = [entries[entry_id] for entry_id in ids] or [
        entry for entry in entries.values() if entry["redistributable"] and entry["delivery"] in deliveries
    ]
    selected: list[tuple[Entry, Download]] = [
        (entry, download)
        for entry in chosen
        for download in entry["downloads"]
        if download["platform"] == "any" or download["platform"] in platforms
    ]

    covered: set[str] = {entry["id"] for entry, _ in selected}
    missing: list[str] = [entry_id for entry_id in ids if entry_id not in covered]
    if missing:
        raise ContentError(f"no download for {', '.join(sorted(platforms))}: {', '.join(missing)}")

    return selected


def hash_file(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def transfer(url: str, target: Path) -> None:
    request: urllib.request.Request = urllib.request.Request(url, headers={"User-Agent": "syntra-fetch-content"})
    with urllib.request.urlopen(request, timeout=TIMEOUT_SECONDS) as response, target.open("wb") as output:
        expected: str | None = response.headers.get("Content-Length")
        while chunk := response.read(CHUNK_SIZE):
            output.write(chunk)

    if expected is not None and target.stat().st_size != int(expected):
        raise ConnectionError(f"incomplete transfer, got {target.stat().st_size} of {expected} bytes")


def transfer_with_retry(url: str, target: Path) -> None:
    for attempt in range(1, ATTEMPTS + 1):
        try:
            transfer(url, target)
            return
        except (urllib.error.URLError, OSError) as error:
            permanent: bool = isinstance(error, urllib.error.HTTPError) and error.code in (401, 403, 404, 410)
            if permanent or attempt == ATTEMPTS:
                target.unlink(missing_ok=True)
                raise ContentError(f"{url}: {error}") from error

            time.sleep(2**attempt)


def cache_path(cache: Path, entry: Entry, download: Download) -> Path:
    return cache / entry["id"] / file_name(download["url"])


def fetch(entry: Entry, download: Download, cache: Path) -> Path:
    target: Path = cache_path(cache, entry, download)
    if target.is_file() and hash_file(target) == download["sha256"]:
        print(f"cached   {entry['id']}: {target.name}")
        return target

    print(f"download {entry['id']}: {target.name} ({download['size'] / 1e6:.1f} MB)", flush=True)
    target.parent.mkdir(parents=True, exist_ok=True)
    partial: Path = target.with_name(target.name + ".part")
    transfer_with_retry(download["url"], partial)

    actual: str = hash_file(partial)
    if actual != download["sha256"]:
        partial.unlink()
        raise ContentError(f"{entry['id']}: sha256 mismatch, expected {download['sha256']}, got {actual}")

    partial.replace(target)
    return target


def fill_hashes(manifest: Manifest, manifest_path: Path, cache: Path) -> None:
    for entry in manifest["entries"]:
        for download in entry["downloads"]:
            if download.get("sha256"):
                continue

            target: Path = cache_path(cache, entry, download)
            print(f"hash     {entry['id']}: {target.name}", flush=True)
            target.parent.mkdir(parents=True, exist_ok=True)
            transfer_with_retry(download["url"], target)

            download["size"] = target.stat().st_size
            download["sha256"] = hash_file(target)
            save_manifest(manifest_path, manifest)


def render_entry(entry: Entry) -> list[str]:
    lines: list[str] = [
        f"### {entry['name']} {entry['version']}".rstrip(),
        "",
        f"- License: [{entry['license']}]({entry['licenseUrl']})",
    ]
    if "sourceLicense" in entry:
        lines.append(f"- License of the project's own source code: {entry['sourceLicense']}")
    lines.append(f"- Homepage: <{entry['homepage']}>")
    if "sourceUrl" in entry:
        lines.append(f"- Source: <{entry['sourceUrl']}>")
    if "attribution" in entry:
        lines.append(f"- Attribution: {entry['attribution']}")
    if "notes" in entry:
        lines.append(f"- Notes: {entry['notes']}")

    return lines + [""]


def render_credits(manifest: Manifest) -> str:
    lines: list[str] = [
        "# Third-party content",
        "",
        "Generated from `content/manifest.json` by `scripts/fetch_content.py credits`. Do not edit by hand.",
        "",
        f"Licenses last verified against the upstream projects on {manifest['verified']}.",
        "",
    ]
    for delivery in DELIVERIES:
        entries: list[Entry] = [entry for entry in manifest["entries"] if entry["delivery"] == delivery]
        if not entries:
            continue

        lines += [f"## {DELIVERY_TITLES[delivery]}", ""]
        for entry in sorted(entries, key=lambda item: item["name"].lower()):
            lines += render_entry(entry)

    return "\n".join(lines).rstrip() + "\n"


def parse_arguments(arguments: list[str]) -> argparse.Namespace:
    parser: argparse.ArgumentParser = argparse.ArgumentParser(
        description="Download and verify the third-party content listed in content/manifest.json"
    )
    parser.add_argument("--manifest", type=Path, default=MANIFEST_PATH)
    parser.add_argument("--cache", type=Path, default=CACHE_PATH)

    commands = parser.add_subparsers(dest="command", required=True)
    fetch_parser: argparse.ArgumentParser = commands.add_parser("fetch", help="download into the cache and verify")
    fetch_parser.add_argument("ids", nargs="*", help="content ids, default: everything the installer ships")
    fetch_parser.add_argument("--optional", action="store_true", help="also fetch optional downloads")
    fetch_parser.add_argument("--platform", action="append", choices=PLATFORMS[1:], help="default: this machine")
    fetch_parser.add_argument("--dry-run", action="store_true", help="only list what would be downloaded")
    commands.add_parser("validate", help="check the manifest")
    commands.add_parser("hash", help="fill in missing sha256 and size values (maintainers)")
    commands.add_parser("credits", help="regenerate docs/licenses/THIRD_PARTY.md")
    return parser.parse_args(arguments)


def run(options: argparse.Namespace) -> None:
    manifest: Manifest = load_manifest(options.manifest)
    if options.command == "hash":
        fill_hashes(manifest, options.manifest, options.cache)

    errors: list[str] = validate_manifest(manifest)
    if errors:
        raise ContentError("\n".join(errors))

    if options.command == "credits":
        CREDITS_PATH.write_text(render_credits(manifest), encoding="utf-8")
        return
    if options.command != "fetch":
        print(f"{len(manifest['entries'])} entries valid")
        return

    platforms: set[str] = set(options.platform or [current_platform()])
    selected: list[tuple[Entry, Download]] = select_downloads(manifest, options.ids, options.optional, platforms)
    for entry, download in selected:
        if options.dry_run:
            print(f"{entry['id']}: {download['url']} ({download['size'] / 1e6:.1f} MB)")
            continue

        fetch(entry, download, options.cache)


def main(arguments: list[str]) -> int:
    try:
        run(parse_arguments(arguments))
    except ContentError as error:
        print(f"error: {error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
