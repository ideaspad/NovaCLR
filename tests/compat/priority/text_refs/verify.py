"""Run explicit text member calls on .NET 10 and the two priority hosts."""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import runpy
import tempfile

HERE = Path(__file__).resolve().parent
run = runpy.run_path(str(HERE.parent / "verify.py"))["run"]
ENTRIES = [
    "TextRefs::RuneGetHashCode",
    "TextRefs::RuneToString",
    "TextRefs::StringEquals",
    "TextRefs::StringGetHashCode",
    "TextRefs::StringBuilderToString",
    "TextRefs::DefaultInterpolatedStringHandlerToString",
    "TextRefs::RuneEquals",
    "TextRefs::StringToString",
    "TextRefs::StringImplicit",
]


def check_trace(work):
    sites = (work / "sites.tsv").read_text(encoding="ascii").splitlines()
    tokens = set()
    for i, (entry, row) in enumerate(zip(ENTRIES, sites, strict=True), 1):
        caller, offset, op, token, actual, method = row.split("\t")
        expected_op = "6F" if entry == "TextRefs::StringToString" else "28"
        if (entry != caller or entry != actual or op != expected_op or
                not re.fullmatch(r"IL_[0-9A-F]{4}", offset) or method != f"{0x06000000 + i:08X}" or
                not re.fullmatch(r"0A[0-9A-F]{6}", token) or token in tokens):
            raise ValueError(f"bad text declaration: {row}")
        tokens.add(token)

    raw = (work / "raw.tsv").read_text(encoding="ascii").splitlines()
    selected = []
    for row in raw:
        caller, offset, op, token, entry, method = row.split("\t")
        if (entry != caller or entry not in ENTRIES or
                method != f"{0x06000001 + ENTRIES.index(entry):08X}" or
                not re.fullmatch(r"IL_[0-9A-F]{4}", offset)):
            raise ValueError(f"bad caller: {row}")
        if token in tokens:
            selected.append(row)
        elif entry == ENTRIES[5] and offset == "IL_0017" and op == "28" and token == "0A000007":
            # AppendLiteral populates the handler before the direct override.
            continue
        elif entry == ENTRIES[8] and offset == "IL_0015" and op == "28" and token == "0A00000F":
            # ReadOnlySpan<char>.Length reads the conversion result.
            continue
        elif op not in {"73", "6F"} or not token.startswith("0A"):
            raise ValueError(f"unexpected supporting call: {row}")
    if selected != [site for site in sites for _ in range(5)]:
        raise ValueError("direct executions do not match generated sites")
    if len(raw) != 140 or any(n != 5 for n in Counter(raw).values()):
        raise ValueError("all inputs must follow the same call sites")
    with (work / "target.tsv").open("x", encoding="ascii", newline="\n") as stream:
        print(*selected, sep="\n", file=stream)
    print(f"TextRefs raw={len(raw)} targets={len(selected)} declarations={len(tokens)}")


def verify(work, traced, plain):
    run(work, "dotnet", "build", HERE / "Oracle.csproj", "--artifacts-path", work,
        "-c", "Release", "--nologo", "-m:1", "-p:NuGetAudit=false")
    version, = run(work, "dotnet", "--fx-version", "10.0.14", work / "bin/Oracle/release/Oracle.dll")
    if version != "10.0.14 9":
        raise ValueError(version)
    files = [work / name for name in ("TextRefs.dll", "cases.tsv", "sites.tsv")]
    before = [path.read_bytes() for path in files]
    print("TextRefs.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    expected = [f"PASS {entry} 5" for entry in ENTRIES]
    expected.append("NovaCLR priority methods=9 rows=45 exceptions=0")
    for host, options in ((plain, []), (traced, ["raw.tsv"])):
        if run(work, host, "TextRefs.dll", "cases.tsv", *options) != expected:
            raise ValueError(f"incomplete text host output from {host}")
    if before != [path.read_bytes() for path in files]:
        raise ValueError("reference inputs changed")
    print(expected[-1])
    check_trace(work)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True, help="Instrumented host")
    parser.add_argument("--plain", type=Path, required=True, help="Plain host")
    parser.add_argument("--output", type=Path, help="Fresh directory for reference and traces")
    args = parser.parse_args()
    native, plain = (host.resolve(strict=True) for host in (args.native, args.plain))
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, native, plain)
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-text-refs-") as directory:
            verify(Path(directory), native, plain)
