"""Compare finalizer registration, resurrection and closed owner identity with .NET 10."""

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

# Each decimal digit names one callback or its generation. A failed
# constructor and the two constant payloads have separate field stamps.
CALLBACKS = {
    "During": (1, 1), "After": (1, 1), "DoubleRegister": (11, 12),
    "DoubleSuppress": (1, 1), "BothInside": (1, 1), "Reverse": (1, 1),
    "ChildSuppress": (21, 11), "Derived": (21, 11), "BaseRearm": (2121, 1122),
    "Repeated": (11, 11), "Cloned": (1, 1), "Empty": (3, 1),
    "Simple": (4, 1), "Long": (4, 1), "GenericField": (5, 1),
    "GenericStatic": (6, 1), "Inside": (44, 12), "Outside": (44, 12),
    "SuppressRestart": (4, 1), "SkipThenRearm": (1, 1), "TwoCancellations": (1, 1),
    "Promoted": (44, 22), "Tenured": (4, 2), "TenuredAgain": (44, 22),
    "Throwing": (8, 1),
}
STAMPS = {"Empty": 39, "GenericField": 41, "Throwing": 31}
# Initial registrations, then one row per post-resurrection operation.
# The nine digits are total callbacks for none, S, R, SS, RR, SR, RS, SRS, RSR
# inside the first callback. S suppresses finalization and R re-registers.
MATRIX = {
    "OneRegistration": ("112131112", "111121111", "213142213", "112131212", "112131112"),
    "TwoRegistrations": ("213142213", "212132112", "324253324", "213142213", "213142213"),
    "ThreeRegistrations": ("324253324", "323243223", "435364435", "324253324", "324253324"),
}


def expected_values():
    masks = {name: (order << 16) ^ (age << 4) ^ len(str(order)) ^ STAMPS.get(name, 0)
             for name, (order, age) in CALLBACKS.items()}
    masks.update(Suppressed=47, Values=63, Publish=53, Resume=59)
    expected = {key: [x ^ value for x in INPUTS] for key, value in masks.items()}
    for key, totals in MATRIX.items():
        expected[key] = [sum(int(ch) << (3 * i) for i, ch in enumerate(row)) for row in totals]
    return expected


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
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
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq")
    dll = work / "RegistrationCases.dll"
    run(work, "dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
        "-optimize+", "-debug-", "-warnaserror+", "-target:exe", f"-out:{dll}",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libraries), SOURCE / "Cases.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll)
    expected = expected_values()
    wanted = {f"LifetimeCases\t{name}\t" + "\t".join(map(str, values)) for name, values in expected.items()}
    if len(rows) != len(wanted) or set(rows) != wanted or errors:
        raise ValueError(f"Unexpected .NET observations {wanted ^ set(rows)} {errors}")
    names = [row.split("\t")[1] for row in rows]
    if names[-2:] != ["Publish", "Resume"]:
        raise ValueError("The retained owner needs two consecutive entry plans")
    cases = work / "cases.tsv"
    cases.write_text("\n".join(rows) + "\n", encoding="ascii")
    print(dll.name, "SHA256", hashlib.sha256(dll.read_bytes()).hexdigest(), flush=True)
    print(f".NET {RUNTIME} matched {len(rows) * len(INPUTS)} reference observations", flush=True)
    return dll, cases, names


def reject(work, host, dll, audit):
    public = "requires a public closed class constructor"
    methods = {
        "HiddenCtor": ("MakeHidden", "0000", public),
        "GenericDerived": ("MakeMixed", "0001", public),
        "ClosedParent": ("MakeLeaf", "0001", "unsupported TypeDef layout or hierarchy"),
    }
    cases = work / "reject.tsv"
    cases.write_text("".join(f"RejectedRegistration\t{name}" + "\t0" * len(INPUTS) + "\n" for name in methods),
                     encoding="ascii")
    trace = work / "reject_dispatch.tsv"
    output, errors = run(work, host, dll, cases, *([trace] if audit else []), code=1)
    if output != ["NovaCLR priority methods=3 rows=15 exceptions=0"] or len(errors) != 30:
        raise ValueError(f"Unexpected rejection output {output} {errors}")
    pairs = iter(zip(errors[::2], errors[1::2]))
    for name, (site, offset, error) in methods.items():
        suffix = f" IL_{offset}: {error} [RegistrationCases.dll!RejectedRegistration.{site}]"
        for value in INPUTS:
            diagnostic, reason = next(pairs)
            expected = (f"RejectedRegistration::{name} input={value} expected=0 "
                        "actual=-2147483648 status=5")
            if diagnostic != expected or not reason.endswith(suffix):
                raise ValueError(f"Expected clean rejection {expected}, got {diagnostic} {reason}")
    if audit and trace.stat().st_size:
        raise ValueError("Rejected entry executed before validation")


def audit_trace(trace):
    rows = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    if {row[4] for row in rows} != {f"LifetimeCases::{key}" for key in expected_values()}:
        raise ValueError("Missing or unexpected audited entry")
    # Resolve field and method tokens from this DLL. Do not infer identities
    # from a fixed metadata row or from the order of unrelated finalizers.
    def tokens(owner, opcode):
        return list(dict.fromkeys(row[3] for row in rows if row[0] == owner and row[2] == opcode))

    record, = [item for item in tokens("Parent::Finalize", "28") if item.startswith("06")]
    saved, = tokens("LifetimeCases::Release", "80")
    last, count = tokens("Record`1::Finalize", "80")
    calls, phases, held = tokens("MatrixItem::Finalize", "80")
    if tokens("LifetimeCases::DropMatrix", "80") != [held] or held == saved:
        raise ValueError("Unexpected resurrection field identity")
    tags = {"Parent": "1", "Child": "2", "Loose`1": "3", "Sample`1": "4",
            "Tagged`1": "5", "Boxed`1": "6", "Failing`1": "8"}
    owners = {owner + "::Finalize": tag for owner, tag in tags.items()}
    events = {name: [] for name in expected_values()}
    for caller, _, opcode, token, entry, _ in rows:
        current = events[entry.split("::")[1]]
        if caller in owners and opcode == "28" and token == record:
            current.append(owners[caller])
        elif caller in ("Journal::Record", "LifetimeCases::Release") and opcode == "80" and token == saved:
            current.append("S" if caller == "Journal::Record" else "R")
        elif caller == "Record`1::Finalize" and opcode == "80":
            current.append({last: "V", count: "N"}[token])
        elif caller == "LifetimeCases::MakeMatrix" and opcode == "73":
            current.append("M")
        elif caller == "MatrixItem::Finalize" and opcode == "80":
            current.append({calls: "C", phases: "P", held: "S"}[token])
        elif caller == "LifetimeCases::DropMatrix" and opcode == "80":
            current.append("R")

    resurrected = {
        "During", "After", "DoubleRegister", "DoubleSuppress", "BothInside", "Reverse",
        "ChildSuppress", "BaseRearm", "Inside", "Outside", "SuppressRestart", "SkipThenRearm",
        "TwoCancellations", "Promoted", "Tenured", "TenuredAgain",
    }
    expected = {}
    for name, (order, _) in CALLBACKS.items():
        digits = str(order)
        if name in resurrected:
            boundary = 2 if digits.startswith("21") else 1
            digits = digits[0] + "S" + digits[1:boundary] + "R" + digits[boundary:]
        expected[name] = digits * len(INPUTS)
    expected.update(Values="VN" * 6 * len(INPUTS), Suppressed="", Publish="", Resume="4SR4")
    # For each resurrected object, the first callback saves a reference.
    # Separate calls in the original queue from calls after clearing it.
    for name, early in zip(MATRIX, ("111111111", "212122112", "323233223")):
        parts = []
        for total in MATRIX[name]:
            for first, final in zip(map(int, early), map(int, total)):
                parts.append("MCPS" + "CP" * (first - 1) + "R" + "CP" * (final - first))
        expected[name] = "".join(parts)
    for name, sequence in events.items():
        if "".join(sequence) != expected[name]:
            raise ValueError(f"Unexpected finalization order {name} {''.join(sequence)} vs {expected[name]}")
    print("Verified 182 recorded callbacks, 81 releases, 30 value copies and 314 matrix callbacks")


def verify(work, plain, audit, storage):
    dll, cases, names = prepare(work)
    if plain is None:
        return
    if plain.samefile(audit):
        raise ValueError("Supply separate ordinary and trace hosts")
    expected = [f"PASS LifetimeCases::{name} {len(INPUTS)}" for name in names]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(INPUTS) * len(names)} exceptions=0")
    trace = work / "dispatch.tsv"
    for host, traced in ((plain, False), (audit, True)):
        output, errors = run(work, host, dll, cases, *([trace] if traced else []))
        if output != expected or errors:
            raise ValueError(f"Unexpected output from {host} {output} {errors}")
        reject(work, host, dll, traced)
        print(host.name, "matched 160 observations and preserved all 15 rejection sentinels")
    audit_trace(trace)
    if storage:
        output, errors = run(work, storage.resolve(strict=True), dll)
        if output != ["Registration counts, generation boundaries, closure identity and recovery passed"] or errors:
            raise ValueError(f"Registration storage check failed {output} {errors}")
        print(output[0])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--storage", type=Path, help="matching registration_store_test executable")
    options = parser.parse_args()
    if options.reference_only:
        if options.plain or options.native or options.storage:
            parser.error("--reference-only excludes all host paths")
    elif not options.plain or not options.native:
        parser.error("provide --plain and --native or choose --reference-only")
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-finalizer-registration-")).resolve()
    try:
        verify(directory, options.plain and options.plain.resolve(strict=True),
               options.native and options.native.resolve(strict=True), options.storage)
    except Exception:
        print("Retained evidence in", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
