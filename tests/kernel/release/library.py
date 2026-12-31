"""A source-level production-library pretest. No approved customer application is implied."""
import argparse
from collections import Counter
import csv
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys

URL = "https://raw.githubusercontent.com/mathnet/mathnet-numerics/v5.0.0/"
FILES = {
    "LICENSE.md": ("LICENSE.md", "3f87fb0bec6467d87760555e3cb246646a51912b0e97f432c159ba6baf5738f2"),
    "Euclid.cs": ("src/Numerics/Euclid.cs", "384cc5c25b56531c3bfd690745bd93e8ea2b4a6c5c564a14f836d5c812fd72c6"),
}
DLL = "b797b384a1e92d53ea8793a0ad28297b491863b4aeb662c4bee9e83f9300a6a4"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(folder, label, *args, allow=False):
    cmd = list(map(str, args))
    proc = subprocess.run(cmd, cwd=folder, capture_output=True, timeout=120, check=False)
    (folder / f"{label}.stdout").write_bytes(proc.stdout)
    (folder / f"{label}.stderr").write_bytes(proc.stderr)
    (folder / f"{label}.json").write_text(json.dumps([proc.returncode, cmd]), encoding="utf8")
    if proc.returncode and not allow:
        raise ValueError(f"{label} failed, inspect {folder}")
    return proc.returncode, proc.stdout.decode("utf8", "replace"), proc.stderr.decode("utf8", "replace")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "install", "runtime", "out"):
        parser.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--fetch", action="store_true")
    source.add_argument("--cache", type=Path)
    args = parser.parse_args()
    work = args.out
    work.mkdir()
    ref, client = work / "reference", work / "client"
    ref.mkdir()
    client.mkdir()
    for name, (path, expected) in FILES.items():
        if args.fetch:
            run(ref, name, "curl.exe", "-fsSL", "--max-time", "45", "-o", name, URL + path)
        else:
            shutil.copyfile(args.cache / name, ref / name)
        if digest(ref / name) != expected:
            raise ValueError("unrecognized source or license " + name)
    sdk = args.runtime.parents[2]
    dn = sdk / "dotnet.exe"
    pack = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    compiler = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    options = [dn, compiler, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
               "-optimize+", "-r:" + str(pack / "System.Runtime.dll"), "-r:" + str(pack / "System.Runtime.Numerics.dll")]
    run(ref, "compile", *options, "-target:library", "-out:Euclid.dll", "Euclid.cs")
    if digest(ref / "Euclid.dll") != DLL:
        raise ValueError("library input drift")
    shutil.copyfile(Path(__file__).with_name("LibraryReference.cs"), ref / "LibraryReference.cs")
    run(ref, "driver", *options, "-r:" + str(pack / "System.Console.dll"), "-r:Euclid.dll",
        "-target:exe", "-out:Reference.dll", "LibraryReference.cs")
    (ref / "Reference.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": {
        "tfm": "net10.0", "rollForward": "Disable", "framework": {
            "name": "Microsoft.NETCore.App", "version": "10.0.14"}}}), encoding="utf8")
    _, observations, _ = run(ref, "microsoft", dn, "Reference.dll")
    rows = list(csv.DictReader(io.StringIO(observations)))
    if Counter(r["method"] for r in rows) != {"PowerOfTwo": 5, "Log2": 7, "CeilingToPowerOfTwo": 7}:
        raise ValueError("incomplete oracle")
    shutil.copyfile(ref / "Euclid.dll", client / "Euclid.dll")
    lib = args.install / "lib/novaclr.lib"
    host = args.root / "tests/kernel/novel/novel.c"
    run(client, "compile", "cl.exe", "/nologo", "/std:c11", "/TC", "/utf-8", "/W4", "/WX",
        "/MD", "/O2", "/I" + str(args.install / "include"), '/DNOVA_FIXTURE_DLL="Euclid.dll"',
        '/DNOVA_FIXTURE_TYPE="MathNet.Numerics.Euclid"', host, "/Fe:client.exe", "/link", lib, "bcrypt.lib")
    hashes = {p.name: digest(p) for p in (lib, args.install / "include/novaclr/api.h", compiler, host,
                                        client / "client.exe", ref / "LibraryReference.cs", ref / "Reference.dll")}
    for name in ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"):
        shutil.copyfile(args.runtime / name, client / name)
        hashes[name] = digest(client / name)
    for row in rows:
        method, value, want = (row[k] for k in ("method", "input", "result"))
        code, actual, diagnostic = run(client, method + "-" + value, client / "client.exe",
                                       method, value, allow=True)
        result = "MATCH" if actual.splitlines() == ["method,input,result", f"{method},{value},{want}"] else "DIFFER"
        row.update(status="REJECTED" if code else result, code=code, diagnostic=diagnostic, actual=actual)
    report = dict(sources=FILES, url=URL, application_approved=False, dll=DLL, files=hashes,
                  states=Counter(r["status"] for r in rows), rows=rows)
    (work / "library.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print(report["states"], "No approved application.")
    return 3


if __name__ == "__main__":
    sys.exit(main())
