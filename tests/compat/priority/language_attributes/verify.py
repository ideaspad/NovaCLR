"""Exercise writable MethodImplAttribute fields and reject invalid field accesses."""
import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
# Method order in the emitted assembly, expected status and IL offset.
REJECTIONS = {
    "ReadOnly": (3, 8), "WrongReceiver": (3, 8), "WrongType": (5, 7),
    "WrongVersion": (5, 7), "Primitive": (5, 7), "FieldCase": (5, 7),
    "Trailing": (5, 7), "Static": (3, 7), "Address": (3, 6), "Volatile": (3, 7),
}


def check(ok, what):
    if not ok:
        raise ValueError(what)


def emit(work):
    for name in ("Program.cs", "Oracle.csproj"):
        shutil.copyfile(HERE / name, work / name)
    (work / "global.json").write_text(
        '{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="ascii")
    env = {k: v for k, v in os.environ.items() if k.upper() not in ("PLATFORM", "LIB")}
    subprocess.run(["dotnet", "build", "Oracle.csproj", "-c", "Release", "--nologo", "-m:1",
                    "-p:NuGetAudit=false", "--configfile", "NuGet.Config", "-o", "app"],
                   cwd=work, env=env, check=True, timeout=240)
    subprocess.run(["dotnet", "--fx-version", "10.0.14", "app/Oracle.dll"],
                   cwd=work, env=env, check=True, timeout=90)
    check((work / "good.tsv").read_text().splitlines() ==
          ["Tests\tCorrect" + "".join(f"\t{x}" for x in INPUTS)], "reference readback")
    check((work / "bad.tsv").read_text().splitlines() ==
          ["Tests\t" + entry + "\t0" * 5 for entry in REJECTIONS], "rejection inputs changed")


def run(work, host, traced, group):
    prefix = ("traced-" if traced else "plain-") + group
    trace = work / (prefix + ".tsv")
    cmd = [host, "Fields.dll", group + ".tsv"]
    if traced:
        cmd.append(trace.name)
    proc = subprocess.run(cmd, cwd=work, capture_output=True, timeout=120)
    (work / (prefix + ".out")).write_bytes(proc.stdout)
    (work / (prefix + ".err")).write_bytes(proc.stderr)
    if group == "good":
        check(proc.returncode == 0 and not proc.stderr, prefix + " failed")
        check(proc.stdout.decode().splitlines() ==
              ["PASS Tests::Correct 5", "NovaCLR priority methods=1 rows=5 exceptions=0"], prefix)
        if traced:
            sites = ((0, "73", 1), (7, "7D", 3), (12, "7B", 3))
            expected = [f"Tests::Correct\tIL_{at:04X}\t{op}\t0A{token:06X}\tTests::Correct\t06000001"
                        for at, op, token in sites] * len(INPUTS)
            check(trace.read_text().splitlines() == expected, "constructor/store/load sites")
        return
    check(proc.returncode == 1 and proc.stdout.decode().splitlines() ==
          ["NovaCLR priority methods=10 rows=50 exceptions=0"], prefix)
    lines = proc.stderr.decode().splitlines()
    check(len(lines) == 2 * len(INPUTS) * len(REJECTIONS), "unexpected diagnostic count")
    diagnostics = iter(lines)
    for rid, (entry, (status, at)) in enumerate(REJECTIONS.items(), 2):
        for x in INPUTS:
            check(next(diagnostics) == f"Tests::{entry} input={x} expected=0 actual=-2147483648 status={status}",
                  f"{entry} status or sentinel")
            pattern = rf"  invoke: 0x06{rid:06X} IL_{at:04X}: .+ \[Fields\.dll!Tests\.{entry}\]"
            check(re.fullmatch(pattern, next(diagnostics)), f"{entry} diagnostic location")
    if traced:
        check(not trace.read_bytes(), "rejected access was executed")


def verify(args, work):
    native, plain = args.native.resolve(strict=True), args.plain.resolve(strict=True)
    check(native.read_bytes() != plain.read_bytes(), "use separate instrumented and ordinary hosts")
    emit(work)
    inputs = [work / name for name in ("Fields.dll", "good.tsv", "bad.tsv")]
    before = [p.read_bytes() for p in inputs]
    for host, traced in ((plain, False), (native, True)):
        for group in ("bad", "good"):
            run(work, host, traced, group)
    check([p.read_bytes() for p in inputs] == before, "fixture drift")
    print("Fields.dll SHA256", hashlib.sha256(before[0]).hexdigest())
    print("Both hosts passed 5 writes and rejected 50 invalid accesses. Verified 15 execution sites.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("native", "plain"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--output", type=Path, help="new directory for generated inputs and results")
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        verify(options, options.output.resolve())
    else:
        with tempfile.TemporaryDirectory(prefix="language-fields-") as folder:
            verify(options, Path(folder))
