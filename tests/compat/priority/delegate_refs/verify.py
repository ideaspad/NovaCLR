"""Build targeted delegate references and compare both priority hosts to .NET 10."""
import argparse
from collections import Counter
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ENTRY = "SlotCases::Exercise"
SUMMARY = "NovaCLR priority methods=1 rows=5 exceptions=0"


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    result = subprocess.run(args, cwd=work, capture_output=True, env=env,
                            timeout=240, encoding="utf-8", errors="replace")
    if result.returncode != code:
        raise RuntimeError(f"{args} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines(), result.stderr


def check_trace(path, tokens):
    sites = Counter()
    for row in path.read_text(encoding="ascii").splitlines():
        caller, site, op, token, entry, _ = row.split("\t")
        if token not in tokens:
            continue
        name = tokens[token]
        opcode = "28" if name.startswith("op_") else "6F"
        if caller != ENTRY or entry != ENTRY or op != opcode:
            raise ValueError(f"unexpected delegate trace: {row}")
        sites[name, site] += 1
    expected = Counter(tokens.values())
    expected["GetHashCode"] += 1
    if Counter(name for name, _ in sites) != expected or set(sites.values()) != {5}:
        raise ValueError(f"incomplete delegate trace: {sites}")
    return tuple(min(site for name, site in sites if name == wanted)
                 for wanted in ("op_Equality", "GetHashCode"))


def rejected(work, traced, plain, mode, offset, reason):
    trace = f"{mode}-raw.tsv"
    for host, args in ((traced, [trace]), (plain, [])):
        output, errors = run(work, host, f"{mode}.dll", "ordinary.tsv", *args, code=1)
        failures = [s for s in errors.splitlines() if s.startswith(ENTRY + " input=")]
        if (output != [SUMMARY] or len(failures) != 5 or
                any(not s.endswith(" status=5") for s in failures) or
                errors.count(f" {offset}: {reason}") != 5):
            raise ValueError(f"{mode} was not rejected cleanly: {errors}")
    if (work / trace).read_bytes():
        raise ValueError(f"{mode} reached execution")


def verify(work, traced, plain, *, b19=False):
    run(work, "dotnet", "build", HERE / "Verifier.csproj", "--artifacts-path", work,
        "--nologo", "-m:1", "-c", "Release", "-p:NuGetAudit=false")
    info, _ = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Verifier/release/Verifier.dll")
    if not info or info[-1] != "dotnet 10.0.14":
        raise ValueError(f"unexpected oracle output: {info}")
    print(*info, sep="\n")
    entries = (work / "tokens.tsv").read_text(encoding="ascii").splitlines()
    tokens = {token: name for name, token in (line.split("\t") for line in entries)}
    if len(tokens) != 5:
        raise ValueError("expected five distinct slot references")

    offsets = set()
    for mode in ("ordinary", "base", "multi"):
        dll = f"{mode}.dll"
        cases = f"{mode}.tsv"
        trace = f"{mode}-raw.tsv"
        if (work / cases).read_bytes() != (work / "ordinary.tsv").read_bytes():
            raise ValueError(f"reference results differ for {mode}")
        result = run(work, traced, dll, cases, trace)
        if result != ([f"PASS {ENTRY} 5", SUMMARY], "") or run(work, plain, dll, cases) != result:
            raise ValueError(f"unexpected client output for {mode}")
        offsets.add(check_trace(work / trace, tokens))

    # Reject both unsupported inputs during planning. A direct Object call
    # cannot silently acquire the semantics of the virtual delegate override.
    (equality, hashing), = offsets
    # The owner and argument types disagree. Before b20 the six-byte
    # intrinsic size guard rejected this signature ahead of the final fallback.
    mismatch = "unsupported external signature" if b19 else "unbound external method"
    rejected(work, traced, plain, "wrong", equality, mismatch)
    rejected(work, traced, plain, "direct", hashing, "object builtin requires virtual dispatch")
    print(f"Both hosts passed 15 rows and 10 rejections at {equality}, {hashing}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--b19", action="store_true", help="Require the b19 diagnostic for the malformed signature")
    parser.add_argument("--output", type=Path, help="New directory for retained inputs and traces")
    options = parser.parse_args()
    if options.output:
        folder = options.output.resolve()
        folder.mkdir(parents=True)
    else:
        folder = Path(tempfile.mkdtemp(prefix="nclr-delegate-refs-"))
    try:
        verify(folder, options.native.resolve(strict=True), options.plain.resolve(strict=True), b19=options.b19)
    except BaseException:
        print("Retained inputs:", folder)
        raise
    if not options.output:
        shutil.rmtree(folder)
