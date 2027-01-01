"""Compare C# 14 by-reference writes with .NET 10.0.14 and both installed NovaCLR builds."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "coverage/csharp"))
from observe import FRAMEWORK, PROFILES, observe
from reference import FX, MODES, SDK, digest, require, write

VARIANTS = ("original", "rewrite")
SOURCES = ("Ledger.cs", "Inventory.cs", "Oracle.cs")
# Sorted UTF-8 entry,argument,expected rows with LF, excluding the CSV header.
EXPECTED = "183eeb3eabd3fdce66282ac02f5744a1285b2bec313af012ddcb7216bfe294a0"


def run(folder, label, args, stdout, stderr):
    with (folder / stdout).open("xb") as output, (folder / stderr).open("xb") as error:
        result = subprocess.run(args, cwd=folder, stdout=output, stderr=error, timeout=90)
    write(folder / (label + ".json"), dict(command=list(map(str, args)), exit_code=result.returncode,
                                          stdout=stdout, stderr=stderr))
    result.check_returncode()


def generate(root):
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = [pack / f"System.{name}.dll" for name in ("Runtime", "Console", "Runtime.InteropServices")]
    inputs = {str(p): digest(p) for p in (dotnet, csc, *refs)}
    for mode in MODES:
        for variant in VARIANTS:
            folder = root / mode / variant
            folder.mkdir(parents=True)
            for name in SOURCES:
                shutil.copyfile(HERE / name, folder / name)
            common = [dotnet, csc, "/nologo", "/nostdlib", "/noconfig", "/warnaserror+",
                      "/langversion:14", "/deterministic+", f"/r:{refs[0]}",
                      "/optimize+" if mode == "Release" else "/optimize-"]
            library = [*common, "/target:library", "/unsafe+", "/out:Parcel.dll"]
            if variant == "rewrite":
                library.append("/define:REWRITE")
            run(folder, "library", [*library, "Ledger.cs", "Inventory.cs"], "library.log", "library.err")
            oracle = [*common, "/target:exe", "/out:Oracle.dll", "/r:Parcel.dll",
                      f"/r:{refs[1]}", f"/r:{refs[2]}", "Oracle.cs"]
            run(folder, "oracle", oracle, "oracle.log", "oracle.err")
            fx = dict(name="Microsoft.NETCore.App", version=FX)
            write(folder / "Oracle.runtimeconfig.json",
                  dict(runtimeOptions=dict(tfm="net10.0", framework=fx, rollForward="Disable")))
            run(folder, "reference", [dotnet, "Oracle.dll"], "rows.csv", "methods.csv")
    require(all(digest(Path(p)) == sha for p, sha in inputs.items()), "Toolchain changed")
    write(root / "inputs.json", inputs)


def read_image(root, mode, variant):
    folder = root / mode / variant
    image = folder / "Parcel.dll"
    sha = digest(image)
    for name in SOURCES:
        require(digest(folder / name) == digest(HERE / name), f"Source mismatch {name}")
    with (folder / "rows.csv").open(encoding="utf-8", newline="") as f:
        rows = list(csv.reader(f))
    require(rows.pop(0) == ["entry", "argument", "expected"], "Invalid CSV header")
    fingerprint = "".join(",".join(row) + "\n" for row in sorted(rows)).encode("utf-8")
    require(hashlib.sha256(fingerprint).hexdigest() == EXPECTED, "Changed reference rows")
    require(len(rows) == len({(r[0], r[1]) for r in rows}) == 80, "Duplicate or missing request")
    with (folder / "methods.csv").open(encoding="utf-8", newline="") as f:
        definitions = list(csv.DictReader(f))
    methods = {row["entry"]: row for row in definitions}
    require(len(definitions) == len(methods), "Ambiguous method name")
    require(methods["Shipping.Ledger::Initialized"]["initlocals"] == "True", "Missing control")
    for name in ("First", "Last", "Direct", "Reversed", "Joined", "Wrapped", "Alias",
                 "AliasReversed", "Generic", "Seeded"):
        require(methods["Shipping.Ledger::" + name]["initlocals"] == "False", name)
    fresh = methods["Shipping.Inventory::Fresh"]
    require(fresh["initlocals"] == "False" and int(fresh["handlers"]) > 0, "Missing partial write")
    cases = [dict(entry=entry, argument=int(argument), expected=int(expected), asm_hash=sha,
                  image=image.relative_to(root).as_posix(), optimization=mode, group=variant,
                  method_token=int(methods[entry]["token"], 16)) for entry, argument, expected in rows]
    return methods, cases


def inspect(root):
    images = {}
    for mode in MODES:
        original = {}
        for variant in VARIANTS:
            methods, rows = read_image(root, mode, variant)
            if variant == "original":
                original = methods
            else:
                for entry in ("Shipping.Ledger::Split", "Shipping.Ledger::Put", "Shipping.Inventory::Write"):
                    require(methods[entry]["il"] != original[entry]["il"], f"Unchanged rewrite {entry}")
                for row in rows:
                    entry = row["entry"]
                    require(methods[entry]["il"] == original[entry]["il"], f"Changed caller {entry}")
            images[rows[0]["image"]] = rows
    require(len({rows[0]["asm_hash"] for rows in images.values()}) == 4, "Repeated image")
    return images


def transcript(folder):
    with (folder / "observations.jsonl").open(encoding="utf-8") as f:
        for line in f:
            row = json.loads(line)
            del row["abi_configuration"]
            yield row


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("--debug", type=Path, required=True)
    parser.add_argument("--release", type=Path, required=True)
    parser.add_argument("--reuse", type=Path, help="Existing Microsoft reference directory")
    parser.add_argument("--profile", choices=PROFILES, default="default",
                        help="Host capability profile (default or r9-c2)")
    args = parser.parse_args()
    out = args.out.resolve()
    paths = {mode: getattr(args, mode.lower()).resolve() for mode in MODES}
    require(len({digest(p / "lib/novaclr.lib") for p in paths.values()}) == 2, "Repeated installation")
    out.mkdir(parents=True)
    reference = args.reuse.resolve() if args.reuse else out / "reference"
    if not args.reuse:
        generate(reference)
    images = inspect(reference)
    manifest = dict(executor="Microsoft .NET", sdk=SDK, runtime=FX, images=images,
                    sources={name: digest(HERE / name) for name in SOURCES})
    if args.reuse:
        saved = json.loads((reference / "manifest.json").read_text(encoding="utf-8"))
        require(saved == manifest, "Changed reference")
    else:
        write(reference / "manifest.json", manifest)
    results = {}
    for mode in MODES:
        results[mode] = observe(out / mode, reference, images, paths[mode], mode, True, args.profile)
        print(mode, results[mode]["counts"], flush=True)
    parity = all(a == b for a, b in zip(*(transcript(out / mode) for mode in MODES), strict=True))
    ok = parity and all(r["counts"] == {"match": 320} for r in results.values())
    summary = dict(reference=digest(reference / "manifest.json"),
                   framework=FRAMEWORK, parity=parity, passed=ok, results=results)
    if args.profile != "default":
        summary["profile"] = args.profile
    write(out / "summary.json", summary)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
