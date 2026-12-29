"""Exercise full_sdk.py with isolated trusted tools, rejection cases and rollback."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[3]
PROFILES = ("bcl", "bcl-aot")
TOOL = ROOT / "tools/sdk/full_sdk.py"


def check(condition, message):
    if not condition:
        raise RuntimeError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def encode(record):
    return (json.dumps(record, indent=2, sort_keys=True) + "\n").encode("ascii")


def invoke(work, *args, rejected=None):
    process = subprocess.run([sys.executable, "-B", *args], cwd=work, timeout=600,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    log = process.stdout.decode("utf-8", errors="replace")
    if rejected is None:
        check(process.returncode == 0, log)
        print(log.strip(), flush=True)
    else:
        check(process.returncode == 1 and rejected in log and " PASS" not in log,
              f"expected rejection {rejected!r}, got {process.returncode}: {log}")
        print("Rejected:", rejected, flush=True)
    return log


def verify(folder, core, pins, *, cpp=False):
    old, new = (folder / profile for profile in PROFILES)
    records = []
    for profile, pin in zip(PROFILES, pins):
        path = folder / profile
        raw = (path / "manifest.json").read_bytes()
        check(digest(raw) == pin, "untrusted fixture")
        record = json.loads(raw)
        check(record["profile"] == profile, "incorrect profile")
        check(not record["corelib"]["bundled"] and not list(path.rglob("*CoreLib*.dll")),
              "CoreLib must not be redistributed")
        check(json.loads((path / "base/manifest.json").read_bytes())["format"] == 3,
              "wrong base SDK format")
        records.append(record)
    check(records[0]["base_sha256"] == records[1]["base_sha256"], "unequal base packages")
    check(records[0]["signature_sha256"] != records[1]["signature_sha256"],
          "missing profile distinction in public ABI")
    with tempfile.TemporaryDirectory(prefix="ncf-test-", dir=folder) as scratch:
        work = Path(scratch)
        for script in ("full_sdk.py", "local_sdk.py"):
            shutil.copyfile(TOOL.parent / script, work / script)

        def replay(path, pin, error=None, implementation=core, *, dual=False):
            options = ("--cpp",) if dual else ()
            log = invoke(work, "full_sdk.py", "verify", path, "--sha256", pin,
                         "--corelib", implementation, *options, rejected=error)
            if not error:
                expected = ["NOVACLR CORELIB PASS", "NOVACLR BCL PASS"]
                if path == new:
                    expected.append("NOVACLR AOT PASS")
                if dual:
                    expected += [f"C++17 {line}" for line in expected]
                check(log.splitlines()[:-1] == expected, "unexpected extension host output")

        replay(old, pins[0], dual=cpp)
        replay(new, pins[1], dual=cpp)
        invoke(work, "full_sdk.py", "build", new, "--version", "reused", "--profile", "bcl",
               "--corelib", core, rejected="destination already exists")
        replay(new, pins[0], "manifest digest mismatch")
        replay(new, pins[1], "external CoreLib mismatch", new / "base/examples/Probe.dll")
        # A same-length, different input exercises the SHA check without copying
        # any third-party implementation bytes into our regression fixtures.
        wrong_core = work / "wrong.dll"
        with wrong_core.open("wb") as stream:
            stream.truncate(core.stat().st_size)
        replay(new, pins[1], "external CoreLib mismatch", wrong_core)

        broken = work / "broken"
        shutil.copytree(new, broken)
        meta = broken / "manifest.json"
        original = meta.read_bytes()
        # Re-pin only synthetic mutations. Reject an unsupported claim even
        # if a caller mistakenly supplies a new matching transport digest.
        for field, replacement, message in [
            ("profile", "bcl", "unexpected file"),
            ("abi", 2, "incompatible manifest"),
            ("format", 3, "incompatible manifest"),
            ("signature_sha256", records[0]["signature_sha256"], "incompatible manifest"),
            ("corelib", {**records[1]["corelib"], "bundled": True}, "incompatible manifest"),
            ("base_sha256", "0" * 64, "manifest digest mismatch"),
            ("target", "windows-arm64", "incompatible manifest"),
            ("product_enabled", True, "incompatible manifest"),
            ("imports", ["third_party.dll"], "dependency mismatch"),
        ]:
            changed = encode({**records[1], field: replacement})
            meta.write_bytes(changed)
            replay(broken, digest(changed), message)
        meta.write_bytes(original)
        if cpp:
            # C11 must succeed without publishing a pass when the C++17 host fails.
            name = "examples/consumer.c"
            sample = broken / name
            modified = b"#ifdef __cplusplus\n#error NOVACLR_EXTENSION_CPP_REJECT\n#endif\n" + sample.read_bytes()
            sample.write_bytes(modified)
            hashes = {**records[1]["sha256"], name: digest(modified)}
            changed = encode({**records[1], "sha256": hashes})
            meta.write_bytes(changed)
            replay(broken, digest(changed), "NOVACLR_EXTENSION_CPP_REJECT", dual=True)
            shutil.copyfile(new / name, sample)
            meta.write_bytes(original)

        def swap(name, replacement, message):
            target = broken / name
            shutil.copyfile(replacement, target)
            replay(broken, pins[1], message)
            shutil.copyfile(new / name, target)

        swap("install/lib/novaclr_bcl_aot.lib", old / "install/lib/novaclr_bcl.lib",
             "component digest mismatch")
        swap("examples/Scalar.dll", old / "base/examples/Probe.dll", "component digest mismatch")
        swap("base/examples/Probe.dll", new / "examples/Scalar.dll", "component digest mismatch")
        swap("install/include/novaclr_extensions.h", new / "base/include/novaclr.h",
             "unrecognized ABI header")
        (broken / "examples/Scalar.dll").unlink()
        replay(broken, pins[1], "missing package components")
        (broken / "unlisted.dll").write_bytes(b"test")
        replay(broken, pins[1], "unexpected file")
        # No package in this sequence is ever modified in place. Every run
        # recompiles and links a fresh C11 host and starts a new process.
        replay(new, pins[1])
        replay(old, pins[0])
    print("TASK-010 full SDK bcl -> bcl-aot -> bcl rollback OK", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group(required=True)
    modes.add_argument("--output", type=Path, help="build into a new folder and keep both packages")
    modes.add_argument("--existing", type=Path, help="use an existing trusted build-pair output")
    parser.add_argument("--pins", nargs=2, metavar=("BCL_SHA256", "AOT_SHA256"))
    parser.add_argument("--corelib", type=Path, required=True)
    parser.add_argument("--cpp", action="store_true",
                        help="also check C++17 consumers of both profiles and a C++-only failure")
    args = parser.parse_args()
    if bool(args.existing) != bool(args.pins):
        parser.error("supply --pins exactly when using --existing")
    folder = (args.output or args.existing).resolve()
    core = args.corelib.resolve()
    if folder.is_relative_to(ROOT):
        parser.error("use a new directory outside the checkout")
    pins = args.pins
    if args.output:
        build = subprocess.run([sys.executable, "-B", TOOL, "build-pair", folder,
                                "--version", "dev.1", "--debug-symbols", "--corelib", core],
                               check=True, timeout=2400, stdout=subprocess.PIPE)
        pins = []
        for profile in PROFILES:
            match = re.search(rf"^{profile} manifest SHA256 ([0-9a-f]{{64}})$",
                              build.stdout.decode("ascii", errors="replace").replace("\r", ""), re.M)
            check(match, f"missing {profile} pin")
            pins.append(match[1])
            print(profile, "manifest SHA256", match[1], flush=True)
    verify(folder, core, pins, cpp=args.cpp)


if __name__ == "__main__":
    main()
