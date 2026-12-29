"""Replay managed context generations and explicitly registered cross-image calls."""

import argparse
from pathlib import Path
import re
import shutil
import sys
import tempfile
import zlib

from verify import FX, INPUTS, build, fingerprint, run

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from string_framework import framework
sys.path.pop(0)

GENERATIONS = (
    "PlainImplicit", "PlainExplicit", "NamedImplicit", "NamedExplicit", "FinalImplicit", "FinalExplicit",
    "DerivedName", "DerivedContains", "SharedToken", "Permanent", "ReloadImplicit", "ReloadExplicit",
    "NamedReloadImplicit", "NamedReloadExplicit",
)
REGISTERED = ("ExplicitFirst", "ImplicitFirst")
OVERRIDES = ("Inherited", "Fallback", "ThrowRetry", "WrongName", "MissRetry", "AmbientName",
             "AmbientText", "Nearest", "HiddenSlot", "SaveOwner", "ProbeSaved", "ReleaseSaved",
             "BeforeDefault")


def reference(directory, caller, methods, mask):
    # Both JIT modes must meet the independent bit checks. Write the rows
    # actually returned by the reference, including the host-selected payload.
    expected = ["\t".join([caller.stem, method, *(str(x ^ mask) for x in INPUTS)]) for method in methods]
    for tier in (0, 1):
        rows = run(directory, f"reference-{tier}", "dotnet", "--fx-version", FX, caller, tiered=tier)
        print(f"Microsoft .NET TieredCompilation={tier}", *rows, sep="\n", flush=True)
        if rows != [FX, *expected]:
            raise ValueError(f"unexpected reference observations with tier={tier}")
    cases = directory / "expected.tsv"
    cases.write_text("\n".join(rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(cases)
    return cases


def compare(directory, label, native, caller, cases, methods, *dependencies):
    args = [arg for image in dependencies for arg in ("--load", image)]
    actual = run(directory, label, native, *args, caller, cases)
    wanted = [f"PASS {caller.stem}::{method} {len(INPUTS)}" for method in methods]
    wanted.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
    if actual != wanted:
        raise ValueError(f"unexpected native result {actual}")
    print(label, *actual, sep="\n", flush=True)


def reject_constructors(work, native, caller, cases):
    # Preserve all tokens. The first two sites must refer to the same overload.
    raw = caller.read_bytes()
    direct = rb"\x72...\x70\x17\x73(?P<ctor>...\x0a)"
    virtual = rb"\x02\x03\x04\x28(?P<ctor>...\x0a)\x2a"
    contains = rb"\x28...\x0a\x06\x28...\x2b\x16\xfe\x03\x0b"
    ctor = None
    for label, method, pattern, offset, opcode, status, reason in (
            ("direct", "SharedToken", direct, 6, 0x28, 3, "assembly loader requires direct subclass access"),
            ("virtual", "NamedImplicit", virtual, 3, 0x6F, 5, "constructor requires newobj"),
            ("wrong-type", "DerivedContains", contains, 5, 0x17, 3, "operand type mismatch")):
        matches = list(re.finditer(pattern, raw, re.DOTALL))
        if len(matches) != 1:
            raise ValueError(f"expected one {label} location in the Release fixture")
        match = matches[0]
        if label == "direct":
            ctor = match["ctor"]
        elif label == "virtual" and match["ctor"] != ctor:
            raise ValueError("base call and newobj did not share the same MemberRef")
        changed = bytearray(raw)
        changed[match.start() + offset] = opcode
        folder = work / label
        folder.mkdir()
        variant = folder / caller.name
        variant.write_bytes(changed)
        rows = [row for row in cases.read_text(encoding="utf-8").splitlines() if row.split("\t")[1] == method]
        if len(rows) != 1:
            raise ValueError(f"missing comparison for {method}")
        one = folder / "expected.tsv"
        one.write_text(rows[0] + "\n", encoding="utf-8", newline="\n")
        actual = run(folder, "native", native, variant, one, expected_exit=1)
        errors = (folder / "native.err").read_text(encoding="utf-8").splitlines()
        refused = [f"Generations::{method} input={x} expected={x ^ 15} actual=-2147483648 status={status}"
                   for x in INPUTS]
        if (actual != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or errors[::2] != refused or
                len(errors) != 2 * len(INPUTS) or any(reason not in line for line in errors[1::2])):
            raise ValueError(f"unexpected {label} rejection")
        print(f"{label} rejected for five inputs (status {status})")


def missing_dependencies(folder, native, caller, cases, client):
    # Both dependencies exist adjacent to the caller. The host may bind
    # only the registered ones and must report the failing module.
    for label, args, reason in (
            ("absent", (), "unbound external method [Registered.dll!Registered.Probe]"),
            ("partial", ("--load", client), "assembly: missing identity [Referenced.dll!Loaded.Referenced.Invoke]")):
        actual = run(folder, label, native, *args, caller, cases, expected_exit=1)
        errors = (folder / f"{label}.err").read_text(encoding="utf-8").splitlines()
        refused = [f"Registered::{method} input={x} expected={x ^ 19 ^ 15} actual=-2147483648 status=5"
                   for method in REGISTERED for x in INPUTS]
        if (actual != ["NovaCLR priority methods=2 rows=10 exceptions=0"] or errors[::2] != refused or
                len(errors) != 2 * len(refused) or any(reason not in line for line in errors[1::2])):
            raise ValueError(f"unexpected {label} dependency rejection")
        print(f"{label} rejected for all ten inputs (status 5)")


def wrong_listener(work, native, caller, cases):
    # Both instance methods have one managed parameter and return void.
    # A direct call to Inspect(Assembly) cannot authorize it as the target
    # of Action<AssemblyLoadContext> even though both use a projected ID.
    raw = caller.read_bytes()
    pattern = (rb"\x02\x06\x6f(?P<inspect>...\x06)"
               rb"\x02\x02\xfe\x06(?P<retire>...\x06)\x73...\x0a")
    sites = list(re.finditer(pattern, raw, re.DOTALL))
    if len(sites) != 1 or sites[0]["inspect"] == sites[0]["retire"]:
        raise ValueError("expected one Inspect and Retire pair")
    match = sites[0]
    changed = bytearray(raw)
    changed[match.start("retire"):match.end("retire")] = match["inspect"]
    folder = work / "wrong-listener"
    folder.mkdir()
    variant = folder / caller.name
    variant.write_bytes(changed)
    one = folder / "expected.tsv"
    first = cases.read_text(encoding="utf-8").splitlines()[0]
    one.write_text(first + "\n", encoding="utf-8", newline="\n")
    actual = run(folder, "native", native, variant, one, expected_exit=1)
    errors = (folder / "native.err").read_text(encoding="utf-8").splitlines()
    refused = [f"Overrides::Inherited input={x} expected={x ^ 15} actual=-2147483648 status=3"
               for x in INPUTS]
    if (actual != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or errors[::2] != refused or
            len(errors) != len(INPUTS) * 2 or any("delegate target signature mismatch" not in e for e in errors[1::2])):
        raise ValueError("unexpected load context listener rejection")
    print("incorrect listener rejected for five inputs (status 3)")


def verify(work, native, recovery=None):
    for name, window in (("Raw", -15), ("GZip", 31), ("ZLib", 15)):
        encoder = zlib.compressobj(wbits=window)
        (work / f"{name}.bin").write_bytes(encoder.compress(b"Ox") + encoder.flush())
    original = build(work, "original", "Catalog", "-p:Flavor=original", f"-p:Payload={work}")
    replacement = build(work, "replacement", "Catalog", "-p:Flavor=alternate", "-p:DefineConstants=ALTERNATE",
                        f"-p:Payload={work}")
    client = build(work, "client", "Referenced", f"-p:Original={original}")
    props = (f"-p:Original={original}", f"-p:Replacement={replacement}", f"-p:Referenced={client}")
    caller = build(work, "caller", "Generations", *props)
    overrides = build(work, "overrides", "Overrides", *props)
    registered = build(work, "registered", "Registered", *props)
    for file in (original, replacement, client, caller, overrides, registered):
        fingerprint(file)
    for entry in (caller, overrides):
        if (entry.parent / "Catalog.dll").exists() or (entry.parent / "Referenced.dll").exists():
            raise ValueError("private contexts must have no adjacent payloads")
    cases = reference(work, caller, GENERATIONS, 15)
    if native:
        fingerprint(native)
        compare(work, "native", native, caller, cases, GENERATIONS, *framework())
        reject_constructors(work, native, caller, cases)

    folder = work / "overrides"
    rows = reference(folder, overrides, OVERRIDES, 15)
    if native:
        compare(folder, "native", native, overrides, rows, OVERRIDES)
        wrong_listener(folder, native, overrides, rows)

    # Reference and native runs receive identical dependency bytes. The
    # native host gets only explicitly listed images in both load orders.
    for variant, catalog, mask in (("original", original, 19), ("replacement", replacement, 73)):
        folder = work / f"host-{variant}"
        shutil.copytree(registered.parent, folder)
        shutil.copyfile(catalog, folder / "Catalog.dll")
        if (folder / "Referenced.dll").read_bytes() != client.read_bytes():
            raise ValueError("unexpected reference dependency")
        rows = reference(folder, folder / registered.name, REGISTERED, mask ^ 15)
        if native:
            if variant == "original":
                missing_dependencies(folder, native, registered, rows, client)
            compare(folder, "native", native, registered, rows, REGISTERED, catalog, client)
            compare(folder, "reverse", native, registered, rows, REGISTERED, client, catalog)

    if recovery:
        fingerprint(recovery)
        actual = run(work, "recovery", recovery, registered, client, original, replacement)
        if actual != ["Registered recovery generations=3 payloads=original,replacement,original entries=2"]:
            raise ValueError(f"unexpected registration recovery result {actual}")
        print(*actual, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--recovery", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.recovery and not args.native:
        parser.error("--recovery requires --native")
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-generations-"))
    try:
        verify(work, args.native.resolve(strict=True) if args.native else None,
               args.recovery.resolve(strict=True) if args.recovery else None)
    except BaseException:
        print("Retained inputs:", work)
        raise
    if not args.output:
        shutil.rmtree(work)
