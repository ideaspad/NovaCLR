"""Replay open and mismatched delegates against a Priority.dll and its original .NET oracle.

Use the paired Priority.dll and cases.tsv emitted by the Priority reference build.
Pass --hosts pointing to the directory containing priority_plain and bcl_audit_host,
--runtime pointing to the .NET 10.0.14 shared framework and --out a new directory.
"""

import argparse
import hashlib
import os
from pathlib import Path
import subprocess


DEPENDENCIES = (
    "Microsoft.VisualBasic.Core.dll",
    "System.Runtime.dll",
    "System.Private.CoreLib.dll",
    "System.Memory.dll",
    "System.Text.Encodings.Web.dll",
    "System.Text.Json.dll",
)
PRIMARY = {(b"DelegateEventCases", b"OpenMethod"), (b"NamedDelegateCases", b"DerivedReceiver")}
ADJACENT = {
    (b"DelegateEventCases", b"InstanceMethod"), (b"DelegateEventCases", b"LoadEvent"),
    (b"DelegateEventCases", b"ResolveEvent"), (b"DelegateEventCases", b"StaticMethod"),
    (b"DelegateEventCases", b"UnhandledEvent"), (b"DelegateEventCases", b"WrongMethod"),
    (b"NamedDelegateCases", b"Instance"), (b"NamedDelegateCases", b"Mismatch"),
    (b"NamedDelegateCases", b"Overloads"), (b"NamedDelegateCases", b"Static"),
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def select(path, required):
    rows = []
    found = set()
    for line in path.read_bytes().splitlines():
        fields = line.split(b"\t")
        key = tuple(fields[:2])
        if key not in required:
            continue
        if key in found or len(fields) != 7:
            raise ValueError(f"Invalid oracle row in {path}: {line!r}")
        rows.append(line)
        found.add(key)
    if found != required:
        raise ValueError(f"Missing oracle rows in {path}: {required - found}")
    return rows


def replay(hosts, runtime, dll, cases, out, primary_oracle=None):
    images = [runtime / name for name in DEPENDENCIES]
    deps = [part for image in images for part in ("--load", image)]
    primary = select(primary_oracle or cases, PRIMARY)
    family = select(cases, PRIMARY | ADJACENT)
    if not set(primary) <= set(family):
        raise ValueError("The two .NET oracles disagree")
    pinned = {p: digest(p) for p in [*images, dll, cases, primary_oracle or cases]}
    out.mkdir(parents=True)
    env = dict(os.environ, TEMP=str(out), TMP=str(out), DOTNET_PROCESSOR_COUNT="1")
    bad = []
    for label, rows in [("original", primary), ("adjacent", family)]:
        tsv = out / f"{label}.tsv"
        tsv.write_bytes(b"\n".join(rows) + b"\n")
        expected = [b"PASS " + b"::".join(line.split(b"\t")[:2]) + b" 5" for line in rows]
        expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0".encode())
        for exe, extra in [("priority_plain", []), ("bcl_audit_host", ["dispatch.tsv", "managed.tsv"])]:
            folder = out / (label + "-" + exe)
            folder.mkdir()
            host = hosts / (exe + ".exe")
            cmd = [host, *deps, dll, tsv, *extra]
            (folder / "command.txt").write_text(subprocess.list2cmdline(cmd), encoding="utf-8")
            manifest = {**pinned, host: digest(host), tsv: digest(tsv)}
            (folder / "inputs.sha256").write_text(
                "".join(f"{sha}  {path}\n" for path, sha in manifest.items()), encoding="utf-8")
            res = subprocess.run(cmd, cwd=folder, env=env, capture_output=True, timeout=600)
            (folder / "stdout.log").write_bytes(res.stdout)
            (folder / "stderr.log").write_bytes(res.stderr)
            if res.returncode or res.stdout.splitlines() != expected or res.stderr:
                bad.append(folder.name)
                print(f"FAIL {folder.name} rc={res.returncode} {res.stderr[:300]!r}", flush=True)
            else:
                print(f"PASS {folder.name} {len(rows) * 5} rows", flush=True)
    if any(digest(p) != sha for p, sha in pinned.items()):
        raise RuntimeError("Priority inputs changed during replay")
    if bad:
        raise RuntimeError(f"Failed suites: {bad}. Evidence: {out}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "dll", "cases", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    replay(args.hosts.resolve(), args.runtime.resolve(), args.dll.resolve(),
           args.cases.resolve(), args.out.resolve())
