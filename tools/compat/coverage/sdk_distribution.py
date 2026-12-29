"""TASK-049/052. Check a format 3 Windows SDK as actually delivered, offline.

Python 3.11+. Supply independent pins for the ordinary library, manifest and ZIP.
An exit of 0 validates the supplied evidence only. Errors exit 1, usage exits 2.
"""
import argparse
import hashlib
import json
from pathlib import Path
import sys
from zipfile import BadZipFile, ZipFile

from assign import digest, require
import sdk_reports


FILES = (*sdk_reports.FILES, "manifest.json")
ERRORS = (OSError, ValueError, RuntimeError, KeyError, TypeError, BadZipFile)


def verify_folder(folder, expected):
    # The allowlist is from the trusted tool. A supplied manifest does not
    # choose which paths are opened. Check both copies, including extra files.
    names = {p.relative_to(folder).as_posix() for p in folder.rglob("*") if p.is_file()}
    require(names == set(FILES), f"{folder.name}: distribution inventory mismatch")
    for name in FILES:
        require(digest(folder / name) == expected[name], f"{folder.name}/{name}: file mismatch")


def verify_archive(path, archive_pin, expected, expanded, restore=None):
    """Check the exact container and each member before using any of its files."""
    require(digest(path) == archive_pin, "ZIP digest mismatch")
    with ZipFile(path) as archive:
        require(len(archive.infolist()) == len(FILES) and set(archive.namelist()) == set(FILES),
                "ZIP inventory mismatch")
        if restore is not None:
            restore.mkdir()
        for name in FILES:
            info = archive.getinfo(name)
            require(info.file_size == (expanded / name).stat().st_size, f"ZIP length mismatch: {name}")
            with archive.open(info) as stream:
                if restore is None:
                    actual = hashlib.file_digest(stream, "sha256").hexdigest()
                else:
                    target = restore / name
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with target.open("xb") as dest:
                        while chunk := stream.read(1024 * 1024):
                            dest.write(chunk)
                    actual = digest(target)
            require(actual == expected[name], f"ZIP member mismatch: {name}")
    require(digest(path) == archive_pin, "ZIP changed during verification")


def check_files(kit, manifest_pin, archive_pin, restore=None):
    manifest, sha = sdk_reports.load_record(kit / "expanded/manifest.json")
    require(sha == manifest_pin, "independent manifest digest mismatch")
    require(manifest["format"] == 3 and manifest["sha256"].keys() == set(sdk_reports.FILES),
            "wrong package inventory")
    expected = {**manifest["sha256"], "manifest.json": sha}
    for folder in ("package", "expanded"):
        verify_folder(kit / folder, expected)
    verify_archive(kit / "kit.zip", archive_pin, expected, kit / "expanded", restore)
    return expected


def verify(source, kit, library_pin, manifest_pin, archive_pin, restore=None):
    """Bind retained consumers to one snapshot, delivery and ordinary install."""
    report = sdk_reports.audit([(source, kit)], artifacts=True)["kits"][0]
    installs = report["installation_sha256"]
    require(installs["installed"][sdk_reports.LIBRARY] == library_pin,
            "independent installation digest mismatch")
    require(report["package"]["package_sha256"] == manifest_pin, "independent manifest digest mismatch")
    files = check_files(kit, manifest_pin, archive_pin, restore)
    require(all(files[name] == sha for name, sha in installs["zip-check"].items()),
            "delivered SDK does not match ZIP consumers")
    return {"scope": "Windows SDK delivery and report consistency", "release_approval": None,
            "archive_sha256": archive_pin, "files_sha256": files, "consumers": report}


def arguments(parser):
    parser.add_argument("--source", type=Path, required=True, help="source snapshot used by the kit")
    parser.add_argument("--kit", type=Path, required=True, help="raw report root with install, package and kit.zip")
    parser.add_argument("--library-sha256", required=True, help="ordinary install pin")
    parser.add_argument("--manifest-sha256", required=True, help="independently retained format 3 manifest pin")
    parser.add_argument("--archive-sha256", required=True, help="independently retained ZIP pin")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    arguments(parser)
    args = parser.parse_args()
    try:
        record = verify(args.source, args.kit, args.library_sha256, args.manifest_sha256, args.archive_sha256)
    except ERRORS as exc:
        print(f"SDK distribution rejected: {exc}", file=sys.stderr)
        return 1
    print(json.dumps(record, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
