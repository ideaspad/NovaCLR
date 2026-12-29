"""Re-link a second host, then test mismatch and intact rollback without editing inputs."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import uuid

from archive import check_pair, digest, link, require, verify


def rejects(expected, operation):
    try:
        operation()
    except ValueError as error:
        if expected in str(error):
            print("rejected", expected)
            return
        raise
    raise ValueError(f"accepted invalid input: {expected}")


def test(args, work):
    original = verify(args.archive, args.sdk, args.sha256)
    rejects("manifest digest mismatch", lambda: verify(args.archive, args.sdk, "0" * 64))
    link(work, args.sdk, original["sdk_sha256"], args.corelib)
    other = check_pair(work / "host.exe", work / "host.pdb")
    require(other[0] != original["guid"], "second link must produce a distinct GUID")
    print("second host", *other)
    rejects("PDB GUID or age mismatch",
            lambda: check_pair(args.archive / "host.exe", work / "host.pdb"))
    rejects("PDB GUID or age mismatch",
            lambda: check_pair(work / "host.exe", args.archive / "host.pdb"))

    copy = work / "copy"
    shutil.copytree(args.archive, copy)
    manifest = copy / "manifest.json"

    # Change only the CodeView age on a non-executed test copy. This keeps
    # the correct GUID, so a GUID-only implementation would accept it.
    host = copy / "host.exe"
    encoded = host.read_bytes()
    prefix = b"RSDS" + uuid.UUID(original["guid"]).bytes_le
    marker = prefix + original["age"].to_bytes(4, "little")
    require(encoded.count(marker) == 1, "ambiguous CodeView record")
    changed = prefix + (original["age"] + 1).to_bytes(4, "little")
    host.write_bytes(encoded.replace(marker, changed))
    rejects("PDB GUID or age mismatch", lambda: check_pair(host, copy / "host.pdb"))
    host.write_bytes(encoded)

    def rewrite(name):
        original["sha256"][name] = digest(copy / name)
        manifest.write_text(json.dumps(original), encoding="ascii")
        return verify(copy, args.sdk, digest(manifest))

    shutil.copyfile(work / "host.pdb", copy / "host.pdb")
    rejects("PDB GUID or age mismatch", lambda: rewrite("host.pdb"))
    shutil.copyfile(args.archive / "host.pdb", copy / "host.pdb")
    (copy / "novaclr.lib").write_bytes(b"truncated")
    rejects("different static library", lambda: rewrite("novaclr.lib"))
    verify(args.archive, args.sdk, args.sha256)
    print("TASK-010 symbol mismatches rejected, original pair OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--corelib", type=Path)
    try:
        with tempfile.TemporaryDirectory() as tmp:
            test(parser.parse_args(), Path(tmp))
    except (ValueError, OSError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
