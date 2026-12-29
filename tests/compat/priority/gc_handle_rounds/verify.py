"""Verify typed GC heap arrays, exceptions and repeated resurrection across entry plans."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


SOURCE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)

DIRECT = {"Array": 17, "Single": 23, "Unsigned": 29, "Observe": 43, "Registration": 47,
          "Exact": 73, "Publish": 31, "Release": 37, "Next": 41}
MIXED = {"Start": 53, "Interrupt": 59, "Detach": 61, "CheckRescue": 67, "Release": 71}
THROWS = {"Interrupt": "InvalidOperationException", "Detach": "ArgumentException",
          "Release": "InvalidOperationException"}


def case(owner, name, mask):
    # The ordinary host compares integers. For exceptional rows the checker
    # additionally verifies status 6, untouched output, method and exception.
    throws = owner == "MixedRounds" and name in THROWS
    values = ["0" if throws and x == 0 else str(x ^ mask) for x in INPUTS]
    return "\t".join([owner, name, *values])


def expected_cases():
    for name, mask in DIRECT.items():
        yield case("HandleRounds", name, mask)
    for total in (102, 201, 302):
        for name, mask in MIXED.items():
            yield case("MixedRounds", name, mask)
        yield case("MixedRounds", "Complete", total)


def run(work, *args, code=0, tiered=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != code:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" + "\n".join(output + errors))
    return output, errors


def prepare(work):
    versions, _ = run(work, "dotnet", "--list-sdks")
    folders = [Path(row[len(SDK) + 2:-1]) for row in versions if row.startswith(f"{SDK} [")]
    if len(folders) != 1:
        raise ValueError(f"Need SDK {SDK}, found {versions}")
    csc = folders[0] / SDK / "Roslyn/bincore/csc.dll"
    refs = folders[0].parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq",
                 "System.Runtime.InteropServices", "System.IO", "System.IO.FileSystem", "System.Runtime.Extensions")
    dll = work / "HandleRounds.dll"
    args = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
            "-optimize+", "-debug-", "-warnaserror+"]
    references = [f"-r:{refs / (lib + '.dll')}" for lib in libraries]
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "Cases.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    if rows != list(expected_cases()) or errors:
        raise ValueError(f"Unexpected .NET observations {rows} {errors}")
    second, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    if second != rows or errors:
        raise ValueError("Reference results changed with tiering disabled")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases


def variants(work, dll):
    # Change one newarr element type at a time. The two TypeRefs come from
    # this compiler output. Do not assume fixed metadata row numbers.
    bodies = (work / "bodies.txt").read_text(encoding="utf-8-sig").splitlines()
    exact, unsigned = map(bytes.fromhex, bodies)
    image = dll.read_bytes()

    def arrays(body):
        return [i + 1 for i in range(len(body) - 4) if body[i] == 0x8d and body[i + 4] == 1]

    ctor, setter = arrays(exact)
    source, = arrays(unsigned)
    token = unsigned[source:source + 4]
    if image.count(exact) != 1 or exact[ctor:ctor + 4] != exact[setter:setter + 4] or token == exact[ctor:ctor + 4]:
        raise ValueError("Expected distinct signed and unsigned vector identities")
    for label, site in (("ctor", ctor), ("setter", setter)):
        offset = image.index(exact) + site
        copy = bytearray(image)
        copy[offset:offset + 4] = token
        path = work / f"invalid-{label}.dll"
        path.write_bytes(copy)
        yield path, "HandleRounds", "Exact", DIRECT["Exact"]
    yield dll, "UnsupportedTarget", "WeakStrings", None


def reject(work, host, dll, traced):
    control = case("HandleRounds", "Array", DIRECT["Array"])
    for path, owner, name, mask in variants(work, dll):
        table = work / f"{path.stem}-reject.tsv"
        trace = work / f"{path.stem}-reject.trace.tsv"
        bad = case(owner, name, mask) if mask else "\t".join([owner, name, *["0"] * len(INPUTS)])
        table.write_text(f"{bad}\n{control}\n", encoding="ascii")
        output, errors = run(work, host, path, table, *([trace] if traced else []), code=1)
        if output != ["PASS HandleRounds::Array 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]:
            raise ValueError(f"Missing follow-up after refusal {output}")
        if len(errors) != 2 * len(INPUTS):
            raise ValueError(f"Unexpected refusal count {errors}")
        for x, detail, reason in zip(INPUTS, errors[::2], errors[1::2]):
            value = x ^ mask if mask else 0
            expected = f"{owner}::{name} input={x} expected={value} actual=-2147483648 status=3"
            if detail != expected or not reason.endswith(f"operand type mismatch [HandleRounds.dll!{owner}.{name}]"):
                raise ValueError(f"Unexpected refusal {detail} {reason}")
        if traced:
            entries = {r.split("\t")[4] for r in trace.read_text(encoding="utf-8").splitlines()}
            if entries != {"HandleRounds::Array"}:
                raise ValueError(f"Invalid argument passed verification {entries}")


def audit(trace):
    rows = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    names = {"::".join(row.split("\t")[:2]) for row in expected_cases()}
    if {r[4] for r in rows} != names:
        raise ValueError("Missing audited entry")
    # Match user IL field writes in order, independent of token numbering.
    def writes(owner):
        return [(entry, token) for caller, _, op, token, entry, _ in rows if caller == owner and op == "80"]

    simple = writes("Job::Finalize")
    stamp, calls = dict.fromkeys(token for _, token in simple)
    if simple != [(f"HandleRounds::{name}", t) for name in ("Release", "Next") for t in (stamp, calls)]:
        raise ValueError(f"Unexpected control finalizer order {simple}")
    observed = writes("QueueItem::Finalize")
    stamp, calls, rescue = dict.fromkeys(token for _, token in observed)
    expected = []
    for twice in (True, False, True):
        expected.extend(("MixedRounds::CheckRescue", t) for t in (stamp, calls, rescue))
        if twice:
            expected.extend(("MixedRounds::Complete", t) for t in (stamp, calls))
    cleared = [entry for entry, token in writes("MixedRounds::Release") if token == rescue]
    if observed != expected or cleared != ["MixedRounds::Release"] * 3:
        raise ValueError(f"Unexpected rescue, release or repeat callback {observed} {cleared}")
    print("Verified two control callbacks, three rescues and releases, and two repeat callbacks")


def verify(work, plain, native):
    dll, table = prepare(work)
    if plain is None:
        return
    if plain.samefile(native):
        raise ValueError("Supply separate ordinary and audit hosts")
    trace = work / "dispatch.tsv"
    expected, failures = [], []
    for row in expected_cases():
        owner, name = row.split("\t")[:2]
        if owner == "MixedRounds" and name in THROWS:
            failures.append((name, THROWS[name]))
        else:
            expected.append(f"PASS {owner}::{name} {len(INPUTS)}")
    expected.append("NovaCLR priority methods=27 rows=135 exceptions=9")
    for host, traced in ((plain, False), (native, True)):
        output, errors = run(work, host, dll, table, *([trace] if traced else []), code=1)
        (work / f"{host.stem}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
        if output != expected or len(errors) != 2 * len(failures):
            raise ValueError(f"Unexpected host output {output} {errors}")
        for (name, kind), detail, reason in zip(failures, errors[::2], errors[1::2]):
            if (detail != f"MixedRounds::{name} input=0 expected=0 actual=-2147483648 status=6" or
                    not reason.endswith(f": System.{kind} [HandleRounds.dll!MixedRounds.{name}]")):
                raise ValueError(f"Unexpected exception or published output {detail} {reason}")
        reject(work, host, dll, traced)
        print(host.name, "matched 126 returns, 9 exceptions, 15 refusals and 15 follow-up rows")
    audit(trace)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.reference_only:
        if options.plain or options.native:
            parser.error("--reference-only excludes all host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-handle-rounds-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True))
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
