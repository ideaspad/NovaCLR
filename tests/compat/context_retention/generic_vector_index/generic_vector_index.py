"""Compile GenericVectorIndex with the .NET 10.0.14 reference pack and compare both NovaCLR hosts."""

import argparse
from collections import Counter
import hashlib
import os
import re
from pathlib import Path
import shutil
import subprocess

FX = "10.0.14"
APP = "GenericVectorIndex"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
MASKS = {
    "Strings": 31, "Objects": 31, "Local": 31, "Closed": 31, "Nested": 31, "Vector": 31,
    "WriteText": 7, "WriteObject": 7, "WriteLocal": 7, "WriteClosed": 7,
    "Distinct": 14, "Same": 15, "Mixed": (1 << 20) - 1, "Narrow": (1 << 27) - 1, "Wide": (1 << 31) - 1,
}


def run(folder, label, *command, code=0, tier="1"):
    result = subprocess.run(command, cwd=folder, env={**os.environ, "DOTNET_TieredCompilation": tier},
                            capture_output=True, timeout=180)
    (folder / (label + ".out")).write_bytes(result.stdout)
    (folder / (label + ".err")).write_bytes(result.stderr)
    if result.returncode != code or (code == 0 and result.stderr):
        raise ValueError(f"{label} failed with exit {result.returncode}, see {folder}")
    return result.stdout.decode("utf-8").splitlines()


def expected(name, x):
    return x ^ (11 if name.startswith("Write") and x not in (0, 1) else MASKS[name])


def audit(folder, app, core):
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    source, target = digest(app), digest(core)
    factory = "System.Array::Empty"
    cctor = "System.Array+EmptyArray`1::.cctor"
    enters = Counter()
    initializers = Counter()
    stack = []
    calls = Counter()
    sites = set()
    targets = {}
    for row in (folder / "calls.raw").read_text().splitlines():
        cols = row.split("\t")
        if len(cols) == 6 and cols[2] == "28" and cols[3].startswith("2B"):
            calls[cols[4], cols[5], cols[1], cols[3]] += 1
    for row in (folder / "calls.linked").read_text().splitlines():
        cols = row.split("\t")
        if len(cols) != 9 or cols[7] not in (factory, cctor):
            continue
        if cols[5] != target or not cols[6].startswith("06"):
            raise ValueError("unexpected target image or definition")
        if targets.setdefault(cols[7], cols[6]) != cols[6]:
            raise ValueError("a single implementation has multiple MethodDefs")
        if cols[8] == "return" and stack and stack[-1] == cols[:-1]:
            stack.pop()
            continue
        if cols[8] != "enter":
            raise ValueError("unbalanced managed return")
        name = cols[0].split("::")[-1]
        if cols[7] == factory:
            key = cols[0], cols[2], cols[3], cols[4]
            if stack or cols[1] != source or not cols[4].startswith("2B") or not calls[key]:
                raise ValueError("missing source MethodSpec")
            sites.add(cols[4])
            calls[key] -= 1
            enters[name] += 1
        else:
            if (len(stack) != 1 or cols[0] != stack[0][0] or cols[1] != target or cols[2] != stack[0][6]
                    or cols[3] != "IL_0000" or not cols[4].startswith("0A")):
                raise ValueError("initializer outside the original static field read")
            initializers[name] += 1
        stack.append(cols[:-1])
    if len(set(targets.values())) != 2 or any(n for key, n in calls.items() if key[3] in sites):
        raise ValueError("incomplete factory trace")
    simple = ("Strings", "Objects", "Local", "Closed", "Nested", "Vector")
    counts = {name: 3 for name in simple}
    counts.update(Distinct=4, Same=4, Mixed=12, Narrow=15, Wide=18)
    once = {name: 1 for name in simple}
    once.update(Distinct=2, Narrow=5, Wide=6)
    if stack or enters != Counter({name: count * len(INPUTS) for name, count in counts.items()}) or initializers != once:
        raise ValueError(f"incomplete or repeated linked execution {enters} {initializers}")
    print(f"CoreLib {target}, Array.Empty calls {sum(enters.values())}, .cctor calls {sum(initializers.values())}")


def wrong_scope(folder, native, app, core, facade, by_name):
    # Inspect<U> uses both !0 and !!0, while Check and RoundTrip only use
    # !!0. Preserve the readonly prefix and change only the first Inspect
    # operand to its neighboring MethodVar TypeSpec.
    image = bytearray(app.read_bytes())
    sites = list(re.finditer(rb"\xfe\x1e\x8f(...\x1b)\x26", image, re.S))
    if len(sites) != 4 or not (sites[0][1] == sites[1][1] == sites[3][1] != sites[2][1]):
        raise ValueError("expected four readonly ldelema instructions with two TypeSpecs")
    image[sites[2].start(1):sites[2].end(1)] = sites[3][1]
    variant = folder / "wrong-scope"
    variant.mkdir()
    dll = variant / app.name
    dll.write_bytes(image)
    vectors = variant / "input.tsv"
    vectors.write_text("\n".join(by_name[name] for name in ("Distinct", "Same", "Mixed")) + "\n",
                       encoding="utf-8", newline="\n")
    rows = run(variant, "native", native, "--load", facade, "--load", core, dll, vectors, code=1)
    errors = (variant / "native.err").read_text().splitlines()
    sentinels = [f"{APP}::Distinct input={x} expected={expected('Distinct', x)} actual=-2147483648 status=3"
                 for x in INPUTS]
    if (errors[::2] != sentinels or len(errors) != 10 or
            any("IL_0013: operand type mismatch" not in row or "Owner`1.Inspect" not in row for row in errors[1::2]) or
            rows != [f"PASS {APP}::Same 5", f"PASS {APP}::Mixed 5", "NovaCLR priority methods=3 rows=15 exceptions=0"]):
        raise ValueError("incorrect type substitution, damaged output or failed same-image recovery")
    print("Swapped !0 and !!0, 5 type mismatches rejected, 10 valid invocations recovered")


def compare(options):
    folder = options.out.resolve()
    folder.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    root = dotnet.parent
    csc = root / "sdk" / options.sdk / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    runtime = root / "shared/Microsoft.NETCore.App" / FX
    core = runtime / "System.Private.CoreLib.dll"
    facade = runtime / "System.Runtime.dll"
    source = Path(__file__).with_name(APP + ".cs").resolve()
    app = folder / (APP + ".dll")
    run(folder, "compile", dotnet, csc, "-nologo", "-langversion:14", "-optimize+", "-target:exe",
        "-out:" + str(app), "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll"), source)
    (folder / (APP + ".runtimeconfig.json")).write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"' + FX + '"}}}')
    wanted = ["\t".join([APP, name, *(str(expected(name, x)) for x in INPUTS)]) for name in MASKS]
    for tier in ("0", "1"):
        rows = run(folder, "reference-" + tier, dotnet, "--fx-version", FX, app, tier=tier)
        if rows != wanted:
            raise ValueError(f"unexpected .NET reference results for tier {tier}")
    vectors = folder / "expected.tsv"
    vectors.write_text("\n".join(rows) + "\n", encoding="utf-8", newline="\n")
    passed = [f"PASS {APP}::{name} 5" for name in MASKS]
    passed.append(f"NovaCLR priority methods={len(MASKS)} rows={len(MASKS) * len(INPUTS)} exceptions=0")
    native = options.native.resolve(strict=True)
    for label, first, second in (("ordinary", facade, core), ("reverse", core, facade)):
        if run(folder, label, native, "--load", first, "--load", second, app, vectors) != passed:
            raise ValueError(label + " host result mismatch")
    missing = folder / "missing.tsv"
    by_name = dict(zip(MASKS, rows))
    missing.write_text("\n".join(by_name[name] for name in ("Strings", "Wide", "WriteText")) + "\n",
                       encoding="utf-8", newline="\n")
    recovered = run(folder, "missing", native, "--load", core, app, missing, code=1)
    errors = (folder / "missing.err").read_text().splitlines()
    sentinels = []
    for name in ("Strings", "Wide"):
        for x in INPUTS:
            value = expected(name, x)
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            sentinels.append(f"{APP}::{name} input={x} expected={value} actual={sentinel} status=5")
    if (errors[::2] != sentinels or len(errors) != 20 or
            recovered != [f"PASS {APP}::WriteText 5", "NovaCLR priority methods=3 rows=15 exceptions=0"]):
        raise ValueError("missing facade changed output or prevented a subsequent valid invocation")
    print(f"{len(MASKS)} methods, {len(rows) * len(INPUTS)} rows per load order, 10 rejections and 5 recoveries")
    wrong_scope(folder, native, app, core, facade, by_name)
    if options.audit:
        if run(folder, "audit", options.audit.resolve(strict=True), "--load", facade, "--load", core, app,
               vectors, folder / "calls.raw", folder / "calls.linked") != passed:
            raise ValueError("audit host result mismatch")
        audit(folder, app, core)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="new evidence directory")
    parser.add_argument("--native", type=Path, required=True, help="priority_plain executable")
    parser.add_argument("--audit", type=Path, help="bcl_audit_host executable")
    parser.add_argument("--sdk", default="10.0.403")
    compare(parser.parse_args())
