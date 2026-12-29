"""Cross-assembly Box<int>/Box<string> fields survive a collection.

python -B verify.py --hosts HOSTS [--out NEW] [--baseline OLD_HOSTS]
"""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
PATCH = "10.0.14"


def prepare(work):
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    flags = [dotnet, csc, "-nologo", "-nostdlib+", "-noconfig", "-langversion:14", "-optimize+",
             "-warnaserror+", "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    subprocess.run([*flags, "-target:library", "-out:Box.dll", HERE / "Box.cs"],
                   cwd=work, check=True, timeout=120)
    subprocess.run([*flags, "-target:exe", "-out:Cases.dll", "-r:Box.dll", HERE / "Cases.cs"],
                   cwd=work, check=True, timeout=120)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (work / "Cases.runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    output = subprocess.check_output([dotnet, "--fx-version", PATCH, "Cases.dll"], cwd=work, timeout=90)
    row = output.decode("ascii").strip().split("\t")
    if len(row) != 7 or row[:2] != ["FieldCases", "ClosedFields"]:
        raise ValueError("incomplete field reference")
    (work / "cases.tsv").write_bytes(output)


def events(path):
    with path.open(encoding="utf-8", newline="") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    selected = [(name, op, token) for name, _, op, token, _, _ in rows
                if op in ("7D", "7B") or (op == "28" and name == "FieldCases::ClosedFields")]
    # Two stores in the two constructed types, collection, then the two reads.
    stores = [("Storage.Box`1::.ctor", "7D", "0A000006")] * 2
    reads = [("Storage.Box`1::Read", "7B", "0A000006")] * 2
    if selected != (stores + [("FieldCases::ClosedFields", "28", "0A000008")] + reads) * 5:
        raise ValueError(f"unexpected field operations in {path}")


def verify(args, work):
    prepare(work)
    options = ["--load", "Box.dll", "Cases.dll", "cases.tsv"]
    if args.baseline:
        run = subprocess.run([args.baseline.resolve() / "priority_plain.exe", *options],
                             cwd=work, capture_output=True, timeout=90)
        (work / "before.log").write_bytes(run.stdout + run.stderr)
        if (run.returncode != 1 or run.stderr.count(b"status=3") != 5 or b"sentinel overwritten" in run.stderr
                or run.stderr.count(b"IL_0000: invalid imported value field layout") != 5):
            raise ValueError("unexpected baseline")
    for name in ("priority_plain", "compat_priority", "bcl_audit_host"):
        traces = [] if name == "priority_plain" else [work / (name + ".tsv")]
        run = subprocess.run([args.hosts.resolve() / (name + ".exe"), *options, *traces],
                             cwd=work, capture_output=True, timeout=90)
        (work / (name + ".log")).write_bytes(run.stdout + run.stderr)
        if run.returncode or run.stderr or run.stdout.decode("ascii").splitlines() != [
                "PASS FieldCases::ClosedFields 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]:
            raise ValueError(f"incorrect closed fields: {name}")
        if traces:
            events(traces[0])
    print("PASS constructed class fields, 3 hosts, 5 inputs each, both instantiations live after collection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path)
    arguments = parser.parse_args()
    if arguments.out:
        arguments.out.mkdir(parents=True)
        verify(arguments, arguments.out.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="nclr-closed-fields-") as temp:
            verify(arguments, Path(temp))
