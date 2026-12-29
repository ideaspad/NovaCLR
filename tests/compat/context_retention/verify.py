"""Compare managed roots after collectible context unload with Microsoft .NET 10."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
EVENTS = ("UnloadOnce", "Resubscribe", "AfterUnload", "GlobalDelegate", "LocalDelegate")
CASES = (
    "BaseOwner", "DerivedOwner", "DeferredQuery", "Snapshot", "MixedOwners", "SelfSubscription",
    "PeerSubscriptions", "DuplicateSubscriptions", "MulticastSubscriptions", "ResolveSnapshot",
    "DomainSnapshot", "LoadSnapshot", "NestedLoadSnapshot", "LoadFailure", "NestedLoadFailure",
    "FlaggedLoadFailure", "FlaggedNestedLoadFailure", "OwnerFlags",
    "OwnerAddress", "OwnerAddressPair", "OwnerDirected",
    "NestedFlags", "ArrayFlagRoot", "NestedFlagLifetime", "ReplaceFlags",
    "PackedFlags", "ClassFlagConstructor", "StructFlagConstructor",
    "ResolveFailure", *EVENTS,
    "HeldAssembly", "Manifest", "CrossStreams", "CrossWrappedStreams",
    "CrossSets", "CrossManagers", "ClosedSet", "ClosedReader", "ClosedBinary", "ClosedText",
    "Deflate", "DeflateSync", "GZipStreamOnly", "GZipSync", "ZLibStreamOnly", "ZLibSync",
    "BufferedSync", "ClosedAlias", "LeaveOpen",
)


def run(work, label, *cmd, tiered=None, expected_exit=0):
    ignored = {"platform", "dotnet_cli_ui_language", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignored}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(cmd, cwd=work, env=env, capture_output=True, timeout=180,
                            encoding="utf-8", errors="replace")
    (work / f"{label}.out").write_text(result.stdout, encoding="utf-8")
    (work / f"{label}.err").write_text(result.stderr, encoding="utf-8")
    if result.returncode != expected_exit:
        raise RuntimeError(f"{label} exited {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout.splitlines()


def build(work, label, project, *properties):
    output = work / label
    run(work, f"build-{label}", "dotnet", "build", HERE / f"{project}.csproj",
        "--nologo", "--artifacts-path", output, "-m:1", "-c", "Release", *properties)
    return output / "bin" / project / "release" / f"{project}.dll"


def fingerprint(path):
    print(path, "SHA256", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)


def constructor_boundaries(work, caller, native):
    # Preserve the constructor signature and all branch targets. Probe a store
    # through the in parameter and a normal return without assigning the out.
    raw = caller.read_bytes()
    for method, target, source, output in (("ClassFlagConstructor", 3, 4, 5),
                                            ("StructFlagConstructor", 5, 3, 4)):
        pattern = (re.escape(bytes([target, source, 0x47, 0x52, output, 2, 0x7b])) +
                   rb"...\x04\x52\x2a")
        matches = list(re.finditer(pattern, raw, re.DOTALL))
        if len(matches) != 1:
            raise ValueError(f"expected one {method} reference assignment")
        start = matches[0].start()
        for mode, reason in (("readonly", "write through readonly Boolean address"),
                             ("unassigned", "unassigned out parameter")):
            image = bytearray(raw)
            if mode == "readonly":
                image[start] = source
            else:
                image[start + 4:start + 12] = bytes(8)
            folder = work / f"{method}-{mode}"
            folder.mkdir()
            variant = folder / caller.name
            variant.write_bytes(image)
            values = [x ^ 15 for x in INPUTS]
            rows = folder / "expected.tsv"
            rows.write_text("\t".join(["Retention", method, *map(str, values)]) + "\n",
                            encoding="utf-8", newline="\n")
            actual = run(folder, "native", native, variant, rows, expected_exit=1)
            errors = (folder / "native.err").read_text(encoding="utf-8").splitlines()
            refused = [f"Retention::{method} input={x} expected={v} actual=-2147483648 status=3"
                       for x, v in zip(INPUTS, values)]
            if (actual != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or errors[::2] != refused or
                    len(errors) != 2 * len(INPUTS) or any(reason not in e for e in errors[1::2])):
                raise ValueError(f"unexpected {method} {mode} rejection")
            print(f"{method} {mode} rejected for five inputs (status 3)")


def field_boundaries(work, caller, native):
    # Match OwnerFlags from its input comparison through the null receiver
    # probe. Require the same FieldDef at each access before editing a copy.
    raw = caller.read_bytes()
    pattern = (rb"\x02\x16\xfe\x04\x0d\x06\x09\x7d(?P<flag>...\x04)"
               rb"\x07\x09\x16\xfe\x01\x7d(?P=flag).{0,96}?"
               rb"(?P<clear>\x06\x14\x7d(?P<next>...\x04))\x06\x7b(?P=next)"
               rb"(?P<read>\x7b)(?P=flag)\x26\xde")
    matches = list(re.finditer(pattern, raw, re.DOTALL))
    if len(matches) != 1:
        raise ValueError("expected one OwnerFlags field sequence in the Release caller")
    match = matches[0]
    field = match["flag"]
    length = match.start("clear") - match.start()
    for mode in ("byte", "address", "indirect", "wide-load", "wide-store"):
        invalid = mode.startswith("wide-")
        if invalid and not native:
            continue
        folder = work / mode
        folder.mkdir()
        image = bytearray(raw)
        if mode == "address":
            # ldflda; pop also null-checks the receiver on Microsoft .NET.
            image[match.start("read")] = 0x7c
            values = [x ^ 15 for x in INPUTS]
        else:
            # Both direct and indirect paths store a raw I4 and reload a byte.
            # Keep the original catch that sets bit 3 and the final XOR.
            if mode == "byte":
                code = b"\x06\x02\x7d" + field + b"\x06\x7b" + field + b"\x0c"
            else:
                address = b"\x06\x7c" + field
                store = b"\x54" if mode == "wide-store" else b"\x52"
                load = b"\x4a" if mode == "wide-load" else b"\x47"
                code = address + b"\x02" + store + address + load + b"\x0c"
            if length < len(code):
                raise ValueError("not enough room for field probe")
            image[match.start():match.start("clear")] = code.ljust(length, b"\0")
            values = [x ^ ((x & 255) | 8) for x in INPUTS]
        for suffix in (".runtimeconfig.json", ".deps.json"):
            shutil.copyfile(caller.with_suffix(suffix), folder / caller.with_suffix(suffix).name)
        variant = folder / caller.name
        variant.write_bytes(image)
        fingerprint(variant)
        expected = "\t".join(["Retention", "OwnerFlags", *map(str, values)])
        rows = folder / "expected.tsv"
        rows.write_text(expected + "\n", encoding="utf-8", newline="\n")
        summary = "NovaCLR priority methods=1 rows=5 exceptions=0"
        if invalid:
            # Never run a mismatched-width memory operation on the reference VM.
            # The row carries only a sentinel for the expected verification error.
            actual = run(folder, "native", native, variant, rows, expected_exit=1)
            errors = (folder / "native.err").read_text(encoding="utf-8").splitlines()
            refused = [f"Retention::OwnerFlags input={x} expected={v} actual=-2147483648 status=3"
                       for x, v in zip(INPUTS, values)]
            if (actual != [summary] or errors[::2] != refused or len(errors) != 2 * len(INPUTS) or
                    any("operand type mismatch" not in e for e in errors[1::2])):
                raise ValueError(f"expected five {mode} rejections with intact sentinels")
            print(f"OwnerFlags {mode} rejected for five inputs (status 3)")
            continue
        for tiered in (0, 1):
            reference = run(folder, f"reference-{tiered}", "dotnet", "--fx-version", FX, variant,
                            tiered=tiered)
            if reference[0] != FX or [r for r in reference if r.startswith("Retention\tOwnerFlags\t")] != [expected]:
                raise ValueError(f"unexpected Microsoft .NET {mode} field observation")
        if native:
            if run(folder, "native", native, variant, rows) != ["PASS Retention::OwnerFlags 5", summary]:
                raise ValueError(f"unexpected Boolean field result for {mode}")
            print(f"OwnerFlags {mode} matched Microsoft .NET for five inputs")


def verify(work, native, check_fields=False):
    for name, window in (("Raw", -15), ("GZip", 31), ("ZLib", 15)):
        encoder = zlib.compressobj(wbits=window)
        (work / f"{name}.bin").write_bytes(encoder.compress(b"Ox") + encoder.flush())
    original, alternate = [
        build(work, flavor, "Catalog", f"-p:Flavor={flavor}", f"-p:Payload={work}")
        for flavor in ("original", "alternate")
    ]
    caller = build(work, "caller", "Retention", f"-p:Original={original}", f"-p:Alternate={alternate}")
    if (caller.parent / "Catalog.dll").exists() or original.read_bytes() == alternate.read_bytes():
        raise ValueError("expected distinct embedded catalogs and no adjacent Catalog.dll")
    for image in (original, alternate, caller):
        fingerprint(image)

    expected = []
    for name in CASES:
        mask = 7 if name in EVENTS else 15
        expected.append("\t".join(["Retention", name, *(str(x ^ mask) for x in INPUTS)]))
    for tiered in (0, 1):
        reference = run(work, f"reference-{tiered}", "dotnet", "--fx-version", FX, caller, tiered=tiered)
        print(f"Microsoft .NET TieredCompilation={tiered}", *reference, sep="\n", flush=True)
        if reference != [FX, *expected]:
            raise ValueError(f"unexpected .NET retention behavior with TieredCompilation={tiered}")

    rows = work / "expected.tsv"
    rows.write_text("\n".join(reference[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(rows)
    if native:
        host = native.resolve(strict=True)
        fingerprint(host)
        actual = run(work, "native", host, caller, rows)
        passes = [f"PASS Retention::{method} {len(INPUTS)}" for method in CASES]
        passes.append(f"NovaCLR priority methods={len(CASES)} rows={len(CASES) * len(INPUTS)} exceptions=0")
        if actual != passes:
            raise ValueError(f"unexpected priority_plain result {actual}")
        print(*actual, sep="\n")
    if check_fields:
        field_boundaries(work, caller, host if native else None)
        if native:
            constructor_boundaries(work, caller, host)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    parser.add_argument("--output", type=Path, help="retain inputs and outputs in a fresh directory")
    parser.add_argument("--field-boundaries", action="store_true",
                        help="also check Boolean field addresses, byte stores and width rejections")
    args = parser.parse_args()
    if args.output:
        directory = args.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-context-retention-")).resolve()
    try:
        verify(directory, args.native, args.field_boundaries)
    except BaseException:
        print("Retained inputs and results", directory, flush=True)
        raise
    if not args.output:
        shutil.rmtree(directory)
