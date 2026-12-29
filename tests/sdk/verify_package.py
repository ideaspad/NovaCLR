"""Exercise TASK-010 from an x64 Developer prompt. See docs/tasks/010-sdk.md."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "tools/sdk/local_sdk.py"
EXPECTED = "C01=0,4,10 C02=10 edges=49 seed=0x4e434c52 pairs=256 OK"
BATCH_EXPECTED = "TASK-010 batch consumer OK"
BATCH = "examples/batch_consumer.c"
NOTICES = ("LICENSE", "THIRD_PARTY_NOTICES.txt")


def check(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def invoke(work, tool, *args, reject=None, legacy=False):
    # Keep 900 s for packaging and validation in addition to the cold native build.
    timeout_seconds = 1800 if args[0] == "build" and reject is None else 900
    result = subprocess.run([sys.executable, "-B", tool, *args], cwd=work,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=timeout_seconds)
    text = result.stdout.decode("utf-8", errors="replace").strip()
    if reject:
        check(result.returncode == 1 and reject in text and
              EXPECTED not in text and BATCH_EXPECTED not in text,
              f"expected rejection {reject!r}, got {text!r}")
        print(f"Rejected {args[1].name}: {reject}", flush=True)
    else:
        check(result.returncode == 0 and EXPECTED in text and
              (legacy or BATCH_EXPECTED in text), text)
        if "--cpp" in args:
            check(text.splitlines() == [
                f"{args[1].name} TASK-004 NovaCLR Clamp {EXPECTED}",
                f"{args[1].name} {BATCH_EXPECTED}",
                f"{args[1].name} C++17 TASK-004 NovaCLR Clamp {EXPECTED}",
                f"{args[1].name} C++17 {BATCH_EXPECTED}",
            ], f"missing or unexpected C11/C++17 results: {text}")
        print(text, flush=True)
    return text


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(work, package, optimization):
    output = invoke(work, TOOL, "build", package, "--version", package.name,
                    "--optimization", optimization)
    pin = digest(package / "manifest.json")
    check(output.endswith("manifest SHA256 " + pin), "wrong build digest")
    record = json.loads((package / "manifest.json").read_bytes())
    check(record["format"] == 3 and record["license"] == "MIT" and
          record["product_enabled"] is False and "redistribution" not in record,
          "unexpected SDK format, license or product status")
    check(record["batch_stdout"] == BATCH_EXPECTED and
          digest(package / BATCH) == record["sha256"][BATCH] and
          "kernel32.dll" in record["batch_imports"], "missing batch evidence")
    symbols = (package / "symbols.txt").read_text(encoding="utf-8").splitlines()
    check(len(set(symbols)) == 8 and "novaclr_invoke_i32_batch" in symbols,
          "missing batch symbol")
    for name in NOTICES:
        check(digest(ROOT / name) == digest(package / name) == record["sha256"][name],
              f"wrong or missing notice: {name}")
    (work / (package.name + ".sha256")).write_text(pin + "\n", encoding="utf-8")
    return pin


def verify(work):
    old, new = work / "local.1", work / "local.2"
    second = build(work, new, "O2")
    first = build(work, old, "O1")
    check(digest(old / "lib/novaclr.lib") != digest(new / "lib/novaclr.lib"),
          "mixing test needs two distinct libraries")
    check(digest(old / "examples/Probe.dll") == digest(new / "examples/Probe.dll"),
          "fixture was not reproduced across the two builds")
    # The verifier and host no longer need the source checkout or build directory.
    tool = work / TOOL.name
    shutil.copyfile(TOOL, tool)

    def replay(package, pin, reject=None, *, cpp=False):
        options = ("--cpp",) if cpp else ()
        invoke(work, tool, "verify", package, "--sha256", pin, *options, reject=reject)

    def clone(name):
        return shutil.copytree(new, work / name)

    def rewrite(candidate, record, reject, *, cpp=False):
        manifest = candidate / "manifest.json"
        manifest.write_bytes((json.dumps(record, indent=2, sort_keys=True) + "\n").encode("ascii"))
        replay(candidate, digest(manifest), reject, cpp=cpp)

    replay(old, first)
    replay(new, second)
    replay(new, second, cpp=True)
    replay(new, first, "manifest digest mismatch", cpp=True)
    # Even after a successful C11 replay the optional C++ compile must run.
    cpp_only = clone("cpp-rejection")
    source = cpp_only / BATCH
    source.write_bytes(b"#ifdef __cplusplus\n#error NOVACLR_CPP_REJECT\n#endif\n" + source.read_bytes())
    record = json.loads((cpp_only / "manifest.json").read_bytes())
    record["sha256"][BATCH] = digest(source)
    rewrite(cpp_only, record, "NOVACLR_CPP_REJECT", cpp=True)
    invoke(work, TOOL, "build", old, "--version", "replace", reject="already exists")
    replay(old, second, "manifest digest mismatch")
    mixed = clone("mixed")
    shutil.copyfile(old / "lib/novaclr.lib", mixed / "lib/novaclr.lib")
    replay(mixed, second, "component digest mismatch")
    missing = clone("missing")
    (missing / "lib/novaclr.lib").unlink()
    replay(missing, second, "missing components")
    extra = clone("extra")
    (extra / "engine.dll").write_bytes(b"unexpected")
    replay(extra, second, "unexpected component")
    corelib = clone("corelib")
    (corelib / "examples/System.Private.CoreLib.dll").write_bytes(b"unexpected")
    replay(corelib, second, "unexpected component")
    legacy = clone("legacy")
    (legacy / "LICENSE-REVIEW.txt").write_text("obsolete", encoding="utf-8")
    replay(legacy, second, "legacy SDK requires its original tool")
    missing_batch = clone("missing-batch")
    (missing_batch / BATCH).unlink()
    replay(missing_batch, second, "missing components")
    wrong_batch = clone("replaced-batch")
    shutil.copyfile(new / "examples/scalar_consumer.c", wrong_batch / BATCH)
    replay(wrong_batch, second, "component digest mismatch")
    symbols = clone("incomplete-symbols")
    listing = symbols / "symbols.txt"
    listing.write_text(listing.read_text(encoding="utf-8").replace(
        "novaclr_invoke_i32_batch\n", ""), encoding="utf-8")
    record = json.loads((symbols / "manifest.json").read_bytes())
    record["sha256"]["symbols.txt"] = digest(listing)
    rewrite(symbols, record, "symbol list mismatch")

    # Recompute a synthetic pin only for policy tests, so a hash failure alone
    # cannot conceal a missing check of target, dependency or license metadata.
    for field, value, message in [
        ("abi", 2, "incompatible manifest"),
        ("target", "windows-arm64", "incompatible manifest"),
        ("toolchain", {"VCToolsVersion": "0.0"}, "incompatible manifest"),
        ("imports", ["engine.dll"], "dependency mismatch"),
        ("batch_imports", ["engine.dll"], "batch dependency mismatch"),
        ("batch_stdout", "OK", "incompatible manifest"),
        ("format", 2, "unsupported SDK format"),
        ("product_enabled", True, "incompatible manifest"),
        ("license", "unverified", "incompatible manifest"),
    ]:
        candidate = clone(field)
        manifest = candidate / "manifest.json"
        record = json.loads(manifest.read_bytes())
        record[field] = value
        rewrite(candidate, record, message)

    for name in NOTICES:
        absent = clone("missing-" + name)
        (absent / name).unlink()
        replay(absent, second, "missing components")
        damaged = clone("damaged-" + name)
        (damaged / name).write_bytes((damaged / name).read_bytes()[:-8])
        replay(damaged, second, "component digest mismatch")
        forged = clone("forged-" + name)
        shutil.copyfile(damaged / name, forged / name)
        record = json.loads((forged / "manifest.json").read_bytes())
        record["sha256"][name] = digest(forged / name)
        rewrite(forged, record, f"unrecognized notice content: {name}")

    replay(new, second)
    replay(old, first)
    print("TASK-010 local scalar rollback OK", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="retain packages and test cases in a new directory")
    output = parser.parse_args().output
    temp = Path(tempfile.gettempdir()).resolve()
    parent = output.resolve().parent if output else temp
    if parent.is_relative_to(ROOT):
        parser.error("choose a directory outside the checkout")
    if output:
        work = output.resolve()
        work.mkdir()
    else:
        work = Path(tempfile.mkdtemp(prefix="NovaCLR SDK test ", dir=temp))
    print(f"Work directory: {work}", flush=True)
    verify(work)
    if not output:
        check(work.resolve().parent == temp and not work.is_symlink(), "test directory changed")
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
