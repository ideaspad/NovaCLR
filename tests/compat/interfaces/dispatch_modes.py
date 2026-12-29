"""Exercise DebuggableAttribute and MethodImpl flags using dispatch_timing.py fixture outputs.

Generate a fresh timing directory per dispatch_timing.py first. Then run
python -B tests/compat/interfaces/dispatch_modes.py TIMING NEW --native HOST
where HOST is the public ABI consumer from dispatch_timing.cpp.
"""
import argparse
from pathlib import Path
import shutil
import subprocess


def generate(timing, out, names):
    root = Path(shutil.which("dotnet")).resolve().parent
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    probe = Path(__file__).resolve().with_name("dispatch_modes.cs.in")
    out.mkdir(parents=True)
    subprocess.run(["dotnet", compiler, "-nologo", "-langversion:14", "-warnaserror+", "-nostdlib+",
                    "-deterministic+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    "-out:Modes.dll", probe], cwd=out, check=True, timeout=180)
    subprocess.run(["dotnet", "exec", "--runtimeconfig", timing / "Host.runtimeconfig.json",
                    "Modes.dll", timing / "release/conflict/Legal.dll", out, *names],
                   cwd=out, check=True, timeout=180)


def run(args):
    timing = args.timing.resolve(strict=True)
    out = args.out.resolve()
    ordinary = (timing / "release/conflict/default.tsv").read_text().splitlines()
    tracked = (timing / "release/toggle/default.tsv").read_text().splitlines()
    names = list(dict.fromkeys(s.split("\t")[0] for s in ordinary))
    if not names or ordinary == tracked:
        raise ValueError("Expected distinct timing references")
    if not args.replay:
        generate(timing, out, names)
    total = failed = 0
    variants = sorted(out.glob("*/expected.tsv"))
    if len(variants) != 13:
        raise ValueError("Incomplete mode fixtures")
    for file in variants:
        expected = file.read_text().splitlines()
        ref = "default" if expected == ordinary else "tracked" if expected == tracked else "other"
        if [s.rpartition("\t")[0] for s in ordinary] != [s.rpartition("\t")[0] for s in expected]:
            raise ValueError(f"Invalid reference rows {file}")
        total += len(expected)
        print(file.parent.name, ref, flush=True)
        if args.native:
            host = args.native.resolve(strict=True)
            result = subprocess.run([host, file.with_name("Legal.dll"), *names], timeout=180,
                                    text=True, capture_output=True, check=True)
            file.with_name("native.tsv").write_text(result.stdout, encoding="utf-8")
            actual = result.stdout.splitlines()
            for a, b in zip(expected, actual, strict=True):
                if a != b:
                    failed += 1
                    print("difference", a, b, flush=True)
    print(f"reference={total} native={total if args.native else 0} differences={failed}")
    return int(bool(failed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("timing", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--replay", action="store_true")
    parser.add_argument("--native", type=Path)
    raise SystemExit(run(parser.parse_args()))
