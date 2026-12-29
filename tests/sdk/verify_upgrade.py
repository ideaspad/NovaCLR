"""Check pinned Windows SDKs. Supply a trusted external tool and digest for format 2."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile

from verify_package import TOOL, check, digest, invoke


def verify(work, old, new, old_pin, new_pin, old_tool=None, old_tool_pin=None):
    tool = work / TOOL.name
    shutil.copyfile(TOOL, tool)

    prior = tool
    if old_tool is not None:
        prior = work / "prior.py"
        shutil.copyfile(old_tool, prior)
        check(digest(prior) == old_tool_pin, "old verifier digest mismatch")

    def replay(package, pin, reject=None):
        legacy = prior != tool and pin == old_pin
        invoke(work, prior if legacy else tool, "verify", package, "--sha256", pin,
               reject=reject, legacy=legacy)

    replay(old, old_pin)
    replay(new, new_pin)
    first, second = [json.loads((p / "manifest.json").read_bytes()) for p in (old, new)]
    check(first["format"] == (2 if prior != tool else 3) and second["format"] == 3,
          "wrong SDK formats")
    if prior != tool:
        invoke(work, tool, "verify", old, "--sha256", old_pin, reject="missing components")
        invoke(work, prior, "verify", new, "--sha256", new_pin, reject="unexpected component")
    for field in ("inputs_sha256", "version"):
        check(first[field] != second[field], f"expected different {field}")
    library = Path("lib/novaclr.lib")
    check(digest(old / library) != digest(new / library), "identical libraries")
    for name, base, other, pin in (("old-with-new", old, new, old_pin),
                                   ("new-with-old", new, old, new_pin)):
        mixed = shutil.copytree(base, work / name)
        shutil.copyfile(other / library, mixed / library)
        replay(mixed, pin, "component digest mismatch")
        if base == new and prior != tool:
            # Even if a synthetic test pin accepts the substituted v2 library,
            # its missing batch entry must block linking before either host runs.
            manifest = mixed / "manifest.json"
            record = json.loads(manifest.read_bytes())
            record["sha256"][library.as_posix()] = digest(mixed / library)
            manifest.write_bytes((json.dumps(record, indent=2, sort_keys=True) + "\n").encode("ascii"))
            replay(mixed, digest(manifest), "missing symbol novaclr_invoke_i32_batch")
    replay(new, new_pin)
    replay(old, old_pin)
    print(f"Upgrade and rollback OK: {first['version']} -> {second['version']} -> {first['version']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for version in ("old", "new"):
        parser.add_argument(version, type=Path)
        parser.add_argument(f"--{version}-sha256", required=True)
    parser.add_argument("--old-tool", type=Path, help="trusted, archived format 2 verifier")
    parser.add_argument("--old-tool-sha256")
    args = parser.parse_args()
    if (args.old_tool is None) != (args.old_tool_sha256 is None):
        parser.error("supply both --old-tool and --old-tool-sha256 for a format 2 source")
    with tempfile.TemporaryDirectory(prefix="NovaCLR-upgrade-") as directory:
        verify(Path(directory), args.old.resolve(), args.new.resolve(),
               args.old_sha256, args.new_sha256, args.old_tool, args.old_tool_sha256)
