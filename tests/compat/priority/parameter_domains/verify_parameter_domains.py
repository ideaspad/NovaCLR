"""Compare parameter metadata across local, registered and collectible assemblies."""

import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
ENTRIES = ("Control", "Imported", "Isolated", "ArrayOnly", "Constructor", "Absent", "Dates",
           "Prices", "Siblings", "Values", "Reference", "Cached")
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)


def invoke(folder, label, *command, missing=False):
    result = subprocess.run(command, cwd=folder, capture_output=True, timeout=360)
    (folder / (label + ".out")).write_bytes(result.stdout)
    (folder / (label + ".err")).write_bytes(result.stderr)
    if missing:
        if (result.returncode != 1 or b"PASS " in result.stdout or b"sentinel overwritten" in result.stderr or
                result.stderr.count(b"status=5") != len(ENTRIES) * len(INPUTS)):
            raise ValueError(f"unexpected missing-CoreLib behavior {result.stderr[:1000]!r}")
        return
    if result.returncode or result.stderr:
        raise RuntimeError(f"{label} failed with {result.returncode}\n{result.stdout!r}\n{result.stderr[:1500]!r}")
    return result.stdout.decode("utf-8").splitlines()


def prepare(folder, dotnet):
    exe = dotnet / "dotnet.exe"
    csc = dotnet / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    ref = dotnet / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Runtime.Loader", "System.Reflection", "System.Console",
                 "System.IO", "System.Collections", "System.Runtime.InteropServices")

    def build(name, source, *links, executable=False):
        invoke(folder, name, exe, csc, "-nologo", "-langversion:14", "-nullable:enable", "-codepage:65001",
               "-deterministic", "-optimize+", "-warnaserror+", "-target:exe" if executable else "-target:library",
               *(f"-r:{ref / (lib + '.dll')}" for lib in libraries), f"-out:{name}.dll", HERE / source, *links)

    for library in ("East", "West"):
        build(library, "Defaults.cs", "-define:" + library.upper())
    build("ParameterDomains", "ParameterDomains.cs", "-r:East.dll", "-r:West=West.dll",
          "-resource:East.dll,One.dll", "-resource:West.dll,Two.dll", executable=True)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": FX}}}
    (folder / "ParameterDomains.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    version, *oracle = invoke(folder, "oracle", exe, "ParameterDomains.dll")
    expected = ["\t".join(["ParameterDomains", name, *(str(x ^ 15) for x in INPUTS)]) for name in ENTRIES]
    if version != FX or oracle != expected:
        raise ValueError((version, oracle))
    (folder / "cases.tsv").write_text("\n".join(oracle) + "\n", encoding="utf-8", newline="\n")
    return oracle


def audit(folder):
    fixture = sha256((folder / "ParameterDomains.dll").read_bytes()).hexdigest()
    stack = []
    calls = Counter()
    for row in (folder / "managed.tsv").read_text(encoding="utf-8").splitlines():
        root, source, caller, site, operand, digest, token, target, phase = row.split("\t")
        case = root.removeprefix("ParameterDomains::")
        if case not in ENTRIES or source not in (fixture, CORE) or digest != CORE:
            raise ValueError(row)
        if phase == "enter":
            stack.append(row.rsplit("\t", 1)[0])
        elif phase == "return":
            if not stack or stack.pop() != row.rsplit("\t", 1)[0]:
                raise ValueError(row)
            continue
        elif phase != "service":
            raise ValueError(row)
        calls[case, token, phase] += 1
        if token in ("0600878D", "0600878E", "0600878F"):
            if phase != "enter" or source != fixture or not target.startswith("System.Reflection.RuntimeParameterInfo::"):
                raise ValueError(row)
        if token == "06000CC9" and (caller, site, operand, phase) != ("0600030F", "IL_0016", "0A000084", "enter"):
            raise ValueError(row)
        if token == "060008E9" and (caller, site, operand, phase) != ("06000876", "IL_0042", "04000324", "enter"):
            raise ValueError(row)
        if token == "0600848E" and (caller, site, operand, phase) != ("06008793", "IL_003E", token, "enter"):
            raise ValueError(row)
        if token == "060084CE" and (caller, site, operand, phase) != ("0600848E", "IL_0009", token, "enter"):
            raise ValueError(row)
        if token == "060084CD" and (caller, site, operand, phase) != ("060084CE", "IL_000D", token, "service"):
            raise ValueError(row)
    if stack:
        raise ValueError(stack)
    for initializer in ("06000CC9", "060008E9"):
        if sum(calls[case, initializer, "enter"] for case in ENTRIES) != 1:
            raise ValueError(f"unexpected static initialization count for {initializer}")
    for case in ENTRIES:
        for token in ("0600878E", "0600878F", "06008790", "06008793", "0600848E", "060084CE"):
            if not calls[case, token, "enter"]:
                raise ValueError((case, token))
        rows = calls[case, "0600848E", "enter"]
        if rows != calls[case, "060084CE", "enter"] or rows != calls[case, "060084CD", "service"]:
            raise ValueError((case, rows))
    for case in ("Absent", "Reference", "Cached"):
        if calls[case, "0600848E", "enter"] != 2 * len(INPUTS) or calls[case, "0600878D", "enter"] != 2 * len(INPUTS):
            raise ValueError(f"unexpected negative cache for {case}")
        raw = (2 if case == "Cached" else 1) * len(INPUTS)
        if (calls[case, "06008791", "enter"] != raw or
                calls[case, "06008792", "enter"] != 2 * len(INPUTS) - raw):
            raise ValueError(f"unexpected attribute enumeration for {case}")
    for case in ("Prices", "Dates"):
        if not all(calls[case, key, "enter"] for key in ("06008791", "06008792")):
            raise ValueError(case)
    print("verified managed getter, metadata, attribute and cache paths", flush=True)


def verify(folder, args):
    dotnet = args.dotnet.resolve(strict=True)
    fx = dotnet / "shared/Microsoft.NETCore.App" / FX
    if sha256((fx / "System.Private.CoreLib.dll").read_bytes()).hexdigest() != CORE:
        raise ValueError("unexpected CoreLib")
    oracle = prepare(folder, dotnet)
    images = ["East.dll", "West.dll", fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    for label, host, modules in (("plain", args.plain, images), ("audit", args.audit, images[::-1]),
                                  ("isolated", args.plain, images[2:]), ("missing", args.plain, images[:-1])):
        selected = oracle
        if label == "isolated":
            selected = [row for row in oracle if row.split("\t")[1] not in ("Imported", "Prices", "Values")]
        cases = label + ".cases.tsv"
        (folder / cases).write_text("\n".join(selected) + "\n", encoding="utf-8", newline="\n")
        load = [option for image in modules for option in ("--load", image)]
        extra = ["raw.tsv", "managed.tsv"] if label == "audit" else []
        rows = invoke(folder, label, host.resolve(strict=True), *load, "ParameterDomains.dll", cases, *extra,
                      missing=label == "missing")
        if label == "missing":
            print("missing CoreLib rejected", len(selected) * len(INPUTS), "rows", flush=True)
            continue
        expected = [f"PASS ParameterDomains::{row.split()[1]} {len(INPUTS)}" for row in selected]
        expected.append(f"NovaCLR priority methods={len(selected)} rows={len(selected) * len(INPUTS)} exceptions=0")
        if rows != expected:
            raise ValueError(rows)
        print(label, rows[-1], flush=True)
    audit(folder)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--dotnet", type=Path, default=Path("C:/Program Files/dotnet"))
    parser.add_argument("--output", type=Path, help="new directory for the isolated fixture, oracle and host logs")
    options = parser.parse_args()
    if options.output:
        options.output.mkdir(parents=True)
        verify(options.output.resolve(), options)
    else:
        with tempfile.TemporaryDirectory(prefix="parameter-domains-") as work:
            verify(Path(work), options)
