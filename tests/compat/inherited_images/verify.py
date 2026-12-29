"""Differential and negative tests for instance fields in three managed images."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
ENTRIES = ("CollectBefore", "Chain", "External", "Hidden", "Alias", "Interior",
           "Store", "CollectAfter", "Recall", "Recovery", "Casts", "UnnamedBase", "BooleanAddress")
LIBS = ("FieldBase", "FieldTwin")
CLIENT = "FieldClient"


def run(work, name, *args, tier=None, expected=0):
    ignored = {"platform", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignored}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    proc = subprocess.run(args, cwd=work, env=env, capture_output=True, timeout=360,
                          encoding="utf-8", errors="replace")
    for suffix, text in (("out", proc.stdout), ("err", proc.stderr)):
        (work / f"{name}.{suffix}").write_text(text, encoding="utf-8")
    if proc.returncode != expected:
        raise RuntimeError(f"{name} exited {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def row(name):
    return "\t".join([CLIENT, name, *(str(x ^ 15) for x in INPUTS)])


def arguments(folder, libraries):
    return [arg for name in libraries for arg in ("--load", folder / f"{name}.dll")]


def compare(work, folder, host):
    dll = folder / f"{CLIENT}.dll"
    for name in (*LIBS, CLIENT):
        digest = hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest()
        print(work.name, name, digest, flush=True)
    for tier in (0, 1):
        reference, _ = run(work, f"reference-{tier}", "dotnet", "--fx-version", FX, dll, tier=tier)
        if reference != [FX, *map(row, ENTRIES)]:
            raise ValueError(f"unexpected .NET output with tiering={tier}: {reference}")
    rows = work / "expected.tsv"
    rows.write_text("\n".join(reference[1:]) + "\n", encoding="utf-8", newline="\n")
    if not host:
        return
    for name, libraries in (("native", LIBS), ("reverse", LIBS[::-1])):
        actual, errors = run(work, name, host, *arguments(folder, libraries), dll, rows)
        expected = [f"PASS {CLIENT}::{entry} 5" for entry in ENTRIES]
        expected.append(f"NovaCLR priority methods={len(ENTRIES)} rows={5 * len(ENTRIES)} exceptions=0")
        if actual != expected or errors:
            raise ValueError(f"unexpected {name} result {actual} {errors}")
        print(name, actual[-1], flush=True)


def only(pattern, image):
    matches = list(re.finditer(pattern, image, re.DOTALL))
    if len(matches) != 1:
        raise ValueError(f"expected one occurrence of {pattern!r}, got {len(matches)}")
    return matches[0]


def raw_copy(work, folder):
    # Remove only the I1/U1/I2 conversions feeding the six field stores.
    # Both the library and its consumer then write full I4 stack values.
    variant = work / "raw"
    variant.mkdir()
    for name in (f"{CLIENT}.deps.json", f"{CLIENT}.runtimeconfig.json", "FieldTwin.dll"):
        shutil.copyfile(folder / name, variant / name)
    for unit, opcodes in ((CLIENT, "67 68 d2"), ("FieldBase", "68 68 d2")):
        raw = bytearray((folder / f"{unit}.dll").read_bytes())
        stores = list(re.finditer(rb"([\x67\x68\xd1\xd2])\x7d(...[\x04\x0a])", raw, re.DOTALL))
        if b"".join(m[1] for m in stores) != bytes.fromhex(opcodes):
            raise ValueError(f"unexpected narrow stores in {unit}")
        for match in stores:
            raw[match.start(1)] = 0
        (variant / f"{unit}.dll").write_bytes(raw)
    return variant


def invalid_copies(work, folder):
    app = (folder / "FieldClient.dll").read_bytes()
    base = (folder / "FieldBase.dll").read_bytes()
    twin = (folder / "FieldTwin.dll").read_bytes()
    if b"Prefix\0" in app or b"Prefix\0" not in twin:
        raise ValueError("expected a base TypeDef with no corresponding TypeRef in the caller")
    # Exact Release IL contexts identify the MemberRefs independently of RIDs.
    pair = only(rb"\x7b(...\x0a)\x02\x1b\x58\x33.\x08\x7b(...\x0a)\x02\x1c\x58", app)
    flag = only(rb"\x7b(...\x0a)\x02\x1b\x58\x16\xfe\x04", app)
    readonly = pair[1]
    value = pair[2]
    hidden = only(rb"\x02\x1f\x09\x58\x7d(...\x0a)", app)
    derived = only(rb"\x02\x03\x18\x58\x7d(...\x04)", app)
    alias = only(rb"\x02\x1b\x58\x7d(...\x0a)\x06\x02\x1e\x58\x7d(...\x0a)", app)
    addresses = only(rb"\x7c(...\x0a)\x06\x7c(...\x0a)\x07\x7c(...\x0a)\x28", app)
    code = only(rb"\x02\x1f\x7b\x58\x68\x7d(...\x0a)", app)
    if hidden[1] != value or alias[2] != value or addresses[1] != value or len(
            {readonly, value, alias[1], addresses[2], addresses[3], code[1]}) != 6:
        raise ValueError("unexpected imported field identities")
    # In Root.Write and Branch..ctor, replace ordinary FieldDef stores with
    # the readonly Root.Seed store from the declaring constructor.
    seed = only(rb"\x02\x03\x7d(...\x04)\x02\x03\x16\xfe\x04", base)
    method = only(rb"\x02\x03\x19\x58\x7d(...\x04)", base)
    subclass = only(rb"\x02\x03\x04\x59\x7d(...\x04)", base)

    # Only this fixture uses small metadata heaps. Check the emitted shape
    # before mutating the signedness, access or assembly version in a copy.
    metadata = base.index(b"BSJB")

    def stream_offset(key):
        at = base.index(key + b"\0", metadata)
        return metadata + int.from_bytes(base[at-8:at-4], "little")

    strings = stream_offset(b"#Strings")
    blob = stream_offset(b"#Blob")
    ctor = (base.index(b".ctor\0", strings) - strings).to_bytes(2, "little")
    shape = (base.index(bytes.fromhex("05 20 02 01 08 08"), blob) - blob).to_bytes(2, "little")
    protected = only(re.escape(bytes.fromhex("00 00 84 18") + ctor + shape), base[:strings])
    root = (base.index(b"Root\0", strings) - strings).to_bytes(2, "little")
    scope = (base.index(b"Models\0", strings) - strings).to_bytes(2, "little")
    auto = only(re.escape(bytes.fromhex("01 00 10 00") + root + scope) + rb"..\x01\x00\x01\x00",
                base[:strings])
    signed = only(rb"\x02\x06\x06", base[blob:]).start() + blob
    field_name = (base.index(b"Value\0", strings) - strings).to_bytes(2, "little")
    field_type = (base.index(bytes.fromhex("02 06 08"), blob) - blob).to_bytes(2, "little")
    public = list(re.finditer(re.escape(b"\x06\x00" + field_name + field_type), base[:strings]))
    if len(public) != 2 or public[1].start() - public[0].start() != 48:
        raise ValueError("expected two public Value fields in separate declaring classes")
    version = only(re.escape(bytes.fromhex("04 80 00 00 01 00") + bytes(12)), base[:strings])

    def create(name, entry, target=None, at=0, replacement=b"", libraries=LIBS):
        directory = work / name
        directory.mkdir()
        for key, original in ((CLIENT, app), ("FieldBase", base), ("FieldTwin", twin)):
            data = bytearray(original)
            if key == target:
                data[at:at+len(replacement)] = replacement
            (directory / f"{key}.dll").write_bytes(data)
        rows = directory / "expected.tsv"
        rows.write_text(row(entry) + "\n", encoding="utf-8", newline="\n")
        return directory, entry, libraries

    return [
        create("readonly", "Hidden", CLIENT, hidden.start(1), readonly),
        create("derived", "Chain", CLIENT, derived.start(1), readonly),
        create("receiver", "Alias", CLIENT, alias.start(1), value),
        create("bool-address", "Interior", CLIENT, addresses.start(1), flag[1]),
        create("private-constructor", "Chain", "FieldBase", protected.start() + 2, b"\x81"),
        create("private-foreign", "External", "FieldBase", public[0].start(), b"\x01"),
        create("sequential", "Chain", "FieldBase", auto.start(), b"\x09"),
        create("wide-address", "Interior", CLIENT, addresses.start(3), value),
        create("narrow-address", "Interior", CLIENT, addresses.start(1), code[1]),
        create("foreign-readonly", "External", "FieldBase", method.start(1), seed[1]),
        create("foreign-derived", "Chain", "FieldBase", subclass.start(1), seed[1]),
        create("wrong-kind", "Chain", "FieldBase", signed + 2, b"\x07"),
        create("private", "Hidden", "FieldBase", public[0].start(), b"\x01"),
        create("wrong-version", "Chain", "FieldBase", version.start() + 4, b"\x02"),
        create("missing", "Chain", libraries=("FieldTwin",)),
    ]


DIAGNOSTICS = {
    "readonly": (3, "store to readonly field", "FieldClient.dll!FieldClient.Hidden"),
    "derived": (3, "store to readonly field", "FieldClient.dll!Leaf..ctor"),
    "receiver": (3, "invalid field receiver", "FieldClient.dll!FieldClient.Alias"),
    "bool-address": (3, "operand type mismatch", "FieldClient.dll!FieldClient.Interior"),
    "private-constructor": (3, "inaccessible imported method", "FieldClient.dll!Leaf..ctor"),
    "private-foreign": (3, "inaccessible foreign field", "FieldBase.dll!Models.Branch.Sum"),
    "sequential": (5, "unsupported", "FieldClient.dll!FieldClient.Chain"),
    "wide-address": (3, "operand type mismatch", "FieldClient.dll!FieldClient.Interior"),
    "narrow-address": (5, "unsupported imported narrow field address", "FieldClient.dll!FieldClient.Interior"),
    "foreign-readonly": (3, "store to readonly field", "FieldBase.dll!Models.Root.Write"),
    "foreign-derived": (3, "store to readonly field", "FieldBase.dll!Models.Branch..ctor"),
    "wrong-kind": (4, "missing imported field", "FieldClient.dll!FieldClient.Chain"),
    "private": (3, "inaccessible imported field", "FieldClient.dll!FieldClient.Hidden"),
    "wrong-version": (5, "unsupported", "FieldClient.dll!FieldClient.Chain"),
    "missing": (5, "unsupported", "FieldClient.dll!FieldClient.Chain"),
}


def rejection(host, folder, entry, libraries):
    # No invalid input is executed by the reference runtime.
    status, reason, method = DIAGNOSTICS[folder.name]
    actual, errors = run(folder, "native", host, *arguments(folder, libraries),
                         folder / "FieldClient.dll", folder / "expected.tsv", expected=1)
    expected = [f"{CLIENT}::{entry} input={x} expected={x ^ 15} actual=-2147483648 status={status}"
                for x in INPUTS]
    if (actual != ["NovaCLR priority methods=1 rows=5 exceptions=0"] or errors[::2] != expected or
            len(errors) != len(INPUTS) * 2 or
            any(reason not in line or method not in line or "IL_" not in line for line in errors[1::2])):
        raise ValueError(f"unexpected {folder.name} rejection {errors}")
    print(folder.name, f"5 rejected with status {status}", flush=True)


def verify(work, host):
    sdk, _ = run(work, "version", "dotnet", "--version")
    if sdk != ["10.0.403"]:
        raise RuntimeError(f"Recheck Release IL against SDK 10.0.403 before changing the baseline, got {sdk}")
    run(work, "build", "dotnet", "build", HERE / "FieldClient.csproj", "--nologo", "-m:1",
        "-c", "Release", "--artifacts-path", work, "-p:NuGetAudit=false")
    folder = work / "bin/FieldClient/release"
    compare(work, folder, host)
    raw = raw_copy(work, folder)
    compare(raw, raw, host)
    if host:
        for case in invalid_copies(work, folder):
            rejection(host, *case)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path, help="path to priority_plain")
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path, help="keep inputs and logs in a fresh directory")
    args = parser.parse_args()
    if args.output:
        out = args.output.resolve()
        out.mkdir(parents=True)
    else:
        out = Path(tempfile.mkdtemp(prefix="novaclr-inherited-images-")).resolve()
    try:
        verify(out, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs and results", out)
        raise
    if not args.output:
        shutil.rmtree(out)
