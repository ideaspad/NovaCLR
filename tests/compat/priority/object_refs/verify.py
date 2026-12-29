"""Exercise explicit System.Object.ReferenceEquals MemberRefs on both priority hosts."""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NAMES = ["BothNull", "NullLeft", "NullRight", "Alias", "EqualValueBoxes",
         "FreshArrays", "RepeatedLiteral", "ConditionalAlias"]
ENTRIES = ["ObjectRefs::" + name for name in NAMES]
SUMMARY = "NovaCLR priority methods=8 rows=40 exceptions=0"


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, env=env, capture_output=True, timeout=240,
                            encoding="utf-8", errors="replace")
    if result.returncode != code:
        raise RuntimeError(f"{args} returned {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines(), result.stderr


def check_rejected(work, host, sites, *args):
    lines, errors = run(work, host, "wrong.dll", "cases.tsv", *args, code=1)
    failures = errors.splitlines()
    if lines != [SUMMARY] or len(failures) != 2 * len(sites) * 5:
        raise ValueError(f"incomplete rejection report: {lines}\n{errors}")
    for i, row in enumerate(sites):
        entry, offset, _, _, _, method = row.split("\t")
        for j, value in enumerate((0, 1, -1, -2147483648, 2147483647)):
            k = 10 * i + 2 * j
            line, diagnostic = failures[k:k + 2]
            if (not line.startswith(f"{entry} input={value} ") or not line.endswith(" status=5") or
                    f"0x{method} {offset}: unbound external method" not in diagnostic):
                raise ValueError(f"unexpected signature rejection: {line}\n{diagnostic}")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work, "-c", "Release",
        "-m:1", "--nologo", "-p:NuGetAudit=false")
    lines, _ = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if lines != ["10.0.14 8"]:
        raise ValueError(f"unexpected reference output {lines}")
    dll = (work / "ObjectRefs.dll").read_bytes()
    bad = (work / "wrong.dll").read_bytes()
    if len(dll) != len(bad) or [(a, b) for a, b in zip(dll, bad) if a != b] != [(2, 8)]:
        raise ValueError("unexpected negative control")
    print("ObjectRefs.dll SHA256", hashlib.sha256(dll).hexdigest())
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    if len(sites) != len(ENTRIES):
        raise ValueError("missing MemberRef sites")
    for i, row in enumerate(sites, start=1):
        entry, offset, op, token, caller, method = row.split("\t")
        if (entry != ENTRIES[i - 1] or caller != entry or op != "28" or token != "0A000001" or
                method != f"{0x06000000 + i:08X}" or not offset.startswith("IL_")):
            raise ValueError(f"unexpected call site: {row}")

    expected = ([f"PASS {entry} 5" for entry in ENTRIES] + [SUMMARY], "")
    for host, args in ((traced, ["raw.tsv"]), (plain, [])):
        if run(work, host, "ObjectRefs.dll", "cases.tsv", *args) != expected:
            raise ValueError(f"incomplete result for {host}")
    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    if Counter(raw) != Counter({site: 5 for site in sites}):
        raise ValueError("executed trace differs from explicit MemberRefs")
    check_rejected(work, traced, sites, "wrong-raw.tsv")
    check_rejected(work, plain, sites)
    if (work / "wrong-raw.tsv").read_bytes():
        raise ValueError("wrong signature reached execution")
    print("Both hosts passed 40 ReferenceEquals rows and rejected 40 incorrect return types")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True, help="Instrumented compat_priority executable")
    parser.add_argument("--plain", type=Path, required=True, help="Ordinary priority_plain executable")
    parser.add_argument("--output", type=Path, help="New directory for retained inputs and traces")
    options = parser.parse_args()
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-object-refs-"))
    try:
        verify(folder, options.native.resolve(strict=True), options.plain.resolve(strict=True))
    except BaseException:
        print("Retained inputs:", folder)
        raise
    if not options.output:
        shutil.rmtree(folder)
