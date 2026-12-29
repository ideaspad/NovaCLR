"""Export an already verified Windows development SDK without external binaries.

The manifest pin must come from a trusted build, independently of the source
directory. This command checks bytes and inventory. It never runs package code.
"""

import argparse
import io
import json
from pathlib import Path
import sys
import zipfile

import full_sdk
import local_sdk as base
from local_sdk import digest, require


def read_manifest(folder, pin):
    raw = (folder / "manifest.json").read_bytes()
    require(digest(raw) == pin, "manifest digest mismatch")
    record = json.loads(raw)
    require(record["product_enabled"] is False, "expected development SDK")
    return raw, record


def add_files(files, folder, record, allowed, prefix=""):
    # Never obtain paths to read from an input manifest.
    require(set(record["sha256"]) == set(allowed), "incomplete file inventory")
    for name in allowed:
        data = (folder / name).read_bytes()
        require(digest(data) == record["sha256"][name], f"component digest mismatch: {name}")
        files[prefix + name] = data


def snapshot(folder, pin):
    raw, record = read_manifest(folder, pin)
    files = {"manifest.json": raw}
    prefix = ""
    if record["profile"] in full_sdk.PROFILES:
        require(record["format"] == 1 and record["corelib"] == full_sdk.CORE
                and record["dhe"] is False, "unexpected extension package")
        full_sdk.check_tree(folder, record["profile"])
        add_files(files, folder, record, full_sdk.components(record["profile"]))
        folder = folder / "base"
        prefix = "base/"
        files["base/manifest.json"], record = read_manifest(folder, record["base_sha256"])
    base.check_inventory(folder)
    base.check_notices(folder)
    require(record["format"] == 3 and record["license"] == "MIT"
            and record["profile"] == "local-C01-C02", "unexpected base package")
    add_files(files, folder, record, base.FILES, prefix)
    return files


def archive(files):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w") as output:
        for name, data in sorted(files.items()):
            output.writestr(zipfile.ZipInfo(name), data, zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(stream) as check:
        require(len(check.infolist()) == len(files), "unexpected ZIP entry count")
        for name, data in files.items():
            require(check.read(name) == data, f"ZIP round trip failed: {name}")
    return stream.getvalue()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", type=Path)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    require(not args.out.resolve().is_relative_to(args.package.resolve()),
            "archive must be outside the input package")
    files = snapshot(args.package.absolute(), args.sha256)
    data = archive(files)
    with args.out.open("xb") as output:
        output.write(data)
    print(f"{len(files)} files, {len(data)} bytes, ZIP SHA256 {digest(data)}")


if __name__ == "__main__":
    try:
        main()
    except (KeyError, OSError, RuntimeError, TypeError, ValueError, zipfile.BadZipFile) as error:
        sys.exit(f"Export rejected: {error}")
