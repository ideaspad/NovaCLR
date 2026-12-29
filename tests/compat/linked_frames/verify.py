"""Compare three linked C# 14 images with a standalone ABI v1 consumer."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
CASES = ["Caught", "Uncaught", "Signed", "Unsigned", "Wide", "WideUnsigned", "Direct", "Nested",
         "Swapped", "Owner", "OwnerRelay", "OwnerEcho", "Local", "LocalOwner", "Widths"]
FX = "10.0.14"


def run(work, log, *args):
    env = {k: v for k, v in os.environ.items() if k.casefold() != "platform"}
    env["DOTNET_CLI_UI_LANGUAGE"] = "en"
    result = subprocess.run(args, cwd=work, env=env, timeout=180, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    (work / log).write_text(result.stdout, encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"{log} exited {result.returncode}\n{result.stdout}")
    return result.stdout.strip().splitlines()


def build(work, project, *properties, label=None):
    artifacts = work / (label or project)
    run(work, f"{artifacts.name}.log", "dotnet", "build", HERE / f"{project}.csproj", "--nologo", "-c", "Release",
        "--artifacts-path", artifacts, "-m:1", "-p:NuGetAudit=false", *properties)
    return artifacts / "bin" / project / "release"


def enum_variant(work, good, command, version):
    # The C# compiler folds sizeof(Enum) to ldc.i4. Exercise the CLI form
    # by retargeting just the two native-width operands in a private copy.
    header, body, tokens = run(work, "stride.txt", *command, good / "FramesOracle.dll", "stride")
    il = bytes.fromhex(body)
    narrow, wide = (int(token, 16) for token in tokens.split())
    if header != version or narrow == wide or narrow >> 24 != 2 or wide >> 24 != 2:
        raise ValueError("unexpected enum definitions")
    if (len(il) != 30 or il[:3] != b"\x02\xfe\x1c" or il[6:10] != b"\x1b\x5a\xfe\x1c" or
            il[13:17] != b"\x01\x58\xfe\x1c" or il[20:23] != b"\x1b\xfe\x1c" or
            il[26:] != b"\x01\x5a\x58\x2a"):
        raise ValueError(f"unexpected Stride IL {body}")
    original = (good / "FrameLeaf.dll").read_bytes()
    if original.count(il) != 1:
        raise ValueError("expected a unique Stride method body")
    copy = work / "enums"
    shutil.copytree(good, copy)
    leaf = copy / "FrameLeaf.dll"
    variant = bytearray(il)
    struct.pack_into("<I", variant, 10, narrow)
    struct.pack_into("<I", variant, 23, wide)
    leaf.write_bytes(original.replace(il, bytes(variant)))
    print(leaf.relative_to(work), "SHA256", hashlib.sha256(leaf.read_bytes()).hexdigest())
    return copy


def reject_enum_field(work, native, images, expected):
    # Preserve the TypeDef tokens, widths and method signatures. Breaking
    # only value__ must prevent the closed enum from becoming an integer.
    leaf = images[2].read_bytes()
    if leaf.count(b"value__\0") != 1:
        raise ValueError("expected one shared enum field name")
    altered = work / "bad-enum.dll"
    altered.write_bytes(leaf.replace(b"value__\0", b"vAlue__\0"))
    proc = subprocess.run([native.resolve(strict=True), *images[:2], altered, *images[3:]], cwd=work,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180, encoding="utf-8")
    (work / "bad-enum.txt").write_text(proc.stdout, encoding="utf-8")
    rows = list(expected)
    rows[1 + CASES.index("Widths")] = (
        "Widths input=7 status=5 invoke: 0x06000007 IL_0019: expected a local enum "
        "[FrameMiddle.dll!Linked.Middle.SizesFor]")
    if proc.returncode != 1 or proc.stdout.splitlines() != rows:
        raise ValueError(f"wrong enum rejection or recovery: {proc.stdout}")


def check_twins(work, native, command, good, images, version):
    regular = run(work, "twins.txt", *command, good / "FramesOracle.dll", "twins")
    changed = run(work, "twins-mismatch.txt", *command, work / "mismatch/FramesOracle.dll", "twins")
    header, tokens, same, mixed, recovery = regular
    left, right = (int(token, 16) for token in tokens.split())
    if (header != version or left == right or left >> 24 != 2 or right >> 24 != 2 or
            same != recovery or not same.startswith("Same ") or not mixed.startswith("Mixed ") or
            len(same.split()) != 11 or len(mixed.split()) != 11 or
            changed != [header, tokens, same, "Mixed VerificationException", same]):
        raise ValueError(f"unexpected equal-width enum cases {regular!r} {changed!r}")
    if native:
        actual = run(work, "twins-native.txt", native.resolve(strict=True), *images[:4])
        if actual != [same, mixed, same, same, "Mixed rejected", same]:
            raise ValueError(f"unexpected enum identity or constraint result {actual!r}")
        print("Enum identity matched", tokens, "single=50 batch=5 rejected=2")


def check_wide_pairs(work, native, command, version):
    controls = []
    for label in ("via-base", "via-strict"):
        rows = run(work, label + "-wide.txt", *command, work / label / "FrameBridge.dll", "wide-pairs")
        if len(rows) != 7 or rows[0] != version:
            raise ValueError(f"unexpected wide pair control {rows!r}")
        controls.append(rows[1:])
    regular, strict = controls
    if strict != [*regular[:4], "Ordered VerificationException", regular[5]]:
        raise ValueError(f"unexpected strict pair results {strict!r}")
    for name, row in zip(("LongKey", "LongValue", "LongBoth", "Ordered", "WrittenLong"), regular[1:], strict=True):
        if len(row.split()) != 11 or not row.startswith(name + " "):
            raise ValueError(f"missing {name} records {row!r}")
    if native:
        core = Path(regular[0]).resolve(strict=True)
        runtime = core.with_name("System.Runtime.dll").resolve(strict=True)
        images = (work / "via-base" / f"Frame{name}.dll" for name in ("Bridge", "Relay", "Leaf", "Mirror"))
        actual = run(work, "wide-native.txt", native.resolve(strict=True), "--wide-pairs", *images,
                     runtime, core, work / "via-strict/FrameLeaf.dll")
        if actual != [*regular[1:], regular[1], *strict[1:4], "Ordered rejected", strict[5], strict[1]]:
            raise ValueError(f"unexpected wide pair transfers {actual!r}")
        print("Wide pair values matched single=110 batch=11 rejected=10")


def check_inherited_transfers(work, native, command, good, version, frames, direct):
    # Keep the compiled MemberRefs and MethodSpecs in FrameRelay intact.
    # Only replace the two assemblies providing the Turn<T> declaration.
    mirror = build(work, "FrameMirror", "-p:DefineConstants=VIA_BASE%3BMIRROR", label="via-mirror")
    groups = []
    for label, suffix in (("via-base", ""), ("via-strict", "%3BMISMATCH")):
        target = work / label
        shutil.copytree(good, target)
        leaf = build(work, "FrameLeaf", "-p:DefineConstants=VIA_BASE" + suffix, label=label + "-build")
        for assembly, source in (("FrameLeaf.dll", leaf), ("FrameMirror.dll", mirror)):
            path = target / assembly
            shutil.copyfile(source / assembly, path)
            print(path.relative_to(work), "SHA256", hashlib.sha256(path.read_bytes()).hexdigest())
        rows = run(work, label + ".txt", *command, target / "FrameBridge.dll", "hierarchy")
        if len(rows) != 13 or rows[0] != version:
            raise ValueError(f"unexpected inherited transfer control {rows!r}")
        groups.append(rows[1:6])
    check_wide_pairs(work, native, command, version)
    regular, strict = groups
    if (regular[0] != regular[-1] or regular == direct or
            strict != [regular[0], "RoundTrip VerificationException", "MixedPair VerificationException",
                       "PairAlias VerificationException", regular[0]]):
        raise ValueError(f"unexpected inherited transfers {groups!r}")
    for name, row in zip(("PairSame", "RoundTrip", "MixedPair", "PairAlias", "PairSame"), regular, strict=True):
        if not row.startswith(name + " ") or len(row.split()) != 11:
            raise ValueError(f"missing {name} inherited transfer values {row!r}")
    if native:
        images = [work / "via-base" / f"Frame{name}.dll" for name in ("Gate", "Leaf", "Mirror", "Bridge", "Relay")]
        actual = run(work, "via-native.txt", native.resolve(strict=True), "--transfer",
                     images[3], images[4], images[1], images[2], work / "via-strict/FrameLeaf.dll")
        if actual != [*regular, regular[0], "RoundTrip rejected", "MixedPair rejected",
                      "PairAlias rejected", regular[0]]:
            raise ValueError(f"unexpected inherited native transfers {actual!r}")
        print("Inherited transfers matched single=70 batch=7 rejected=6")
        if frames:
            probe = run(work, "via-frames.txt", frames.resolve(strict=True), *images, "--inherited-transfer")
            if probe != ["inherited_transfers=13 frames_per_graph=3"]:
                raise ValueError(f"unexpected inherited transfer frame checks {probe!r}")
            print("Inherited transfers", *probe)


def check_hierarchy(work, native, command, good, alternate, version, frames):
    replacement = build(work, "FrameRelay", "-p:DefineConstants=REBASED") / "FrameRelay.dll"
    restored = work / "inherited"
    strict = work / "inherited-strict"
    for target in (restored, strict):
        shutil.copytree(good, target)
        shutil.copyfile(replacement, target / replacement.name)
    shutil.copyfile(alternate, strict / alternate.name)

    pairs = []
    transfers = []

    def reference(label, path):
        rows = run(work, f"{label}.txt", *command, path / "FrameBridge.dll", "hierarchy")
        transfers.append(rows[1:6])
        rows = rows[:1] + rows[6:]
        pairs.append(rows[1:4])
        rows = rows[:1] + rows[4:]
        if len(rows) != 5 or rows[0] != version or rows[1] != rows[-1]:
            raise ValueError(f"unexpected hierarchy control {rows!r}")
        return rows[1:4]

    original = reference("inherited-contract", good)
    positive, different, dropped = reference("inherited", restored)
    mismatch = reference("inherited-strict", strict)
    direct, forwarded, rejected = transfers
    check_inherited_transfers(work, native, command, restored, version, frames, direct)
    names = ("PairSame", "RoundTrip", "MixedPair", "PairAlias", "PairSame")
    if (direct != forwarded or forwarded[0] != forwarded[-1] or
            rejected != [forwarded[0], "RoundTrip VerificationException", "MixedPair VerificationException",
                         "PairAlias VerificationException", forwarded[0]]):
        raise ValueError(f"unexpected pair transfers {transfers!r}")
    for name, row in zip(names, forwarded, strict=True):
        if not row.startswith(name + " ") or len(row.split()) != 11:
            raise ValueError(f"missing {name} transfer values {row!r}")
    direct_pair, inherited_pair, strict_pair = pairs
    for group in (direct_pair, inherited_pair):
        for name, row in zip(("PairValue", "WrongPair", "WrongImage"), group, strict=True):
            if not row.startswith(name + " ") or len(row.split()) != 11:
                raise ValueError(f"missing {name} reference values {row!r}")
    if (direct_pair[0] == inherited_pair[0] or
            strict_pair != ["PairValue TypeLoadException", "WrongPair TypeLoadException",
                            "WrongImage TypeLoadException"]):
        raise ValueError(f"unexpected pair references {pairs!r}")
    for name, row in zip(("Inherited", "Different", "Dropped", "Inherited", "Different"),
                         [*original, positive, different], strict=True):
        if len(row.split()) != 11 or not row.startswith(name + " "):
            raise ValueError(f"missing {name} reference values {row!r}")
    if (positive == original[0] or different == original[1] or dropped != "Dropped TypeLoadException" or
            mismatch != [positive, "Different VerificationException", dropped]):
        raise ValueError(f"unexpected inherited binding {positive!r} {different!r} {dropped!r} {mismatch!r}")
    if native:
        images = [restored / f"Frame{name}.dll" for name in ("Gate", "Leaf", "Mirror", "Bridge", "Relay")]
        rows = run(work, "inherited-native.txt", native.resolve(strict=True), "--hierarchy", *images, alternate)
        if rows != [positive, different, "Dropped rejected", positive,
                    positive, "Different rejected", "Dropped rejected", positive]:
            raise ValueError(f"unexpected inherited enum results {rows!r}")
        print("Inherited enum values matched single=50 batch=5 rejected=6")
        pair_rows = run(work, "pairs-native.txt", native.resolve(strict=True), "--pair",
                        images[3], images[4], images[1], images[2], alternate, good / "FrameRelay.dll")
        if pair_rows != [direct_pair[0], inherited_pair[0], "WrongPair rejected",
                        "WrongImage rejected", inherited_pair[0], "PairValue rejected"]:
            raise ValueError(f"unexpected pair frame results {pair_rows!r}")
        print("Pair values matched single=30 batch=3 rejected=6")
        actual = run(work, "pair-transfer.txt", native.resolve(strict=True), "--transfer",
                     images[3], images[4], images[1], images[2], alternate)
        if actual != [*forwarded, forwarded[0], "RoundTrip rejected", "MixedPair rejected",
                      "PairAlias rejected", forwarded[0]]:
            raise ValueError(f"unexpected transferred pairs {actual!r}")
        print("Pair transfers matched single=70 batch=7 rejected=6")
        if frames:
            probe = run(work, "inherited-frames.txt", frames.resolve(strict=True), *images, "--hierarchy")
            if probe != ["inherited=2 rejected_maps=2 rejected_edges=2 pair_frames=2 transfers=13"]:
                raise ValueError(f"unexpected inherited frame checks {probe!r}")
            print("Inherited enum identity", *probe)


def check_written_records(work, native, command, good, version, frames):
    header, location, values = run(work, "records.txt", *command, good / "FrameBridge.dll", "records")
    if header != version or not values.startswith("WrittenPair ") or len(values.split()) != 11:
        raise ValueError(f"unexpected explicit pair control {header!r} {values!r}")
    core = Path(location).resolve(strict=True)
    runtime = core.with_name("System.Runtime.dll")
    if core.name != "System.Private.CoreLib.dll" or not runtime.is_file():
        raise ValueError("expected both implementation images from the reference runtime")
    for path in (runtime, core):
        print(path.name, "SHA256", hashlib.sha256(path.read_bytes()).hexdigest())
    if native:
        args = ("--records", good / "FrameBridge.dll", good / "FrameLeaf.dll", runtime, core)
        actual = run(work, "records-native.txt", native.resolve(strict=True), *args)
        if actual != [values, values]:
            raise ValueError(f"unexpected explicit pair values {actual!r}")
        print("Explicit pair values matched single=20 batch=2 rejected=8")
        if frames:
            probe = run(work, "records-frames.txt", frames.resolve(strict=True), *args)
            if probe != ["explicit_records=5 frames=9 rejected=4"]:
                raise ValueError(f"unexpected explicit pair frames {probe!r}")
            print("Explicit pair identity", *probe)


def check_leaves(work, native, command, alternate, version, frames):
    good = build(work, "FrameGate")
    check_written_records(work, native, command, good, version, frames)
    check_hierarchy(work, native, command, good, alternate, version, frames)
    swap = work / "leaves-mismatch"
    shutil.copytree(good, swap)
    shutil.copyfile(alternate, swap / "FrameLeaf.dll")
    regular = run(work, "leaves.txt", *command, good / "FrameBridge.dll")
    changed = run(work, "leaves-mismatch.txt", *command, swap / "FrameBridge.dll")
    header, tokens, across, returned, foreign, same, mixed, alias, recovery = regular
    if (header != version or tokens != "FrameLeaf FrameMirror 02000005" or
            across != recovery or not across.startswith("Across ") or len(across.split()) != 11 or
            not foreign.startswith("Foreign 18 ") or len(foreign.split()) != 11 or
            not returned.startswith("ReturnPath ") or len(returned.split()) != 11 or
            not same.startswith("ForwardSame ") or len(same.split()) != 11 or
            not mixed.startswith("ForwardMixed ") or len(mixed.split()) != 11 or
            not alias.startswith("ForwardAlias ") or len(alias.split()) != 11 or
            changed != [header, tokens, across, returned, "Foreign VerificationException",
                        same, "ForwardMixed VerificationException", "ForwardAlias VerificationException", across]):
        raise ValueError(f"unexpected two-leaf enum results {regular!r} {changed!r}")
    images = [swap / f"Frame{name}.dll" for name in ("Gate", "Leaf", "Mirror", "Bridge", "Relay")]
    for path in images:
        print(path.relative_to(work), "SHA256", hashlib.sha256(path.read_bytes()).hexdigest())
    if native:
        ordinary = [good / path.name for path in images]
        normal = run(work, "leaves-regular-native.txt", native.resolve(strict=True), "--regular-leaves", *ordinary)
        if normal != [across, returned, foreign, same, mixed, alias, same, across] * 2:
            raise ValueError(f"unexpected unconstrained two-leaf results {normal!r}")
        actual = run(work, "leaves-native.txt", native.resolve(strict=True), "--leaves", *images)
        if actual != [across, returned, "Foreign rejected", same, "ForwardMixed rejected",
                      "ForwardAlias rejected", same, across] * 2:
            raise ValueError(f"unexpected two-leaf enum identity results {actual!r}")
        print("Two-leaf enum values matched", tokens, "single=260 batch=26 rejected=12")
        if frames:
            probe = run(work, "leaves-frames.txt", frames.resolve(strict=True), *ordinary)
            if probe != ["closures=10 rejected_maps=10 rejected_edges=10"]:
                raise ValueError(f"unexpected closed frame checks {probe!r}")
            print("Two-leaf frame identity", *probe)


def verify(work, native, frames=None):
    sdk, = run(work, "sdk.txt", "dotnet", "--version")
    if not sdk.startswith("10."):
        raise ValueError(f"requires .NET 10 SDK, got {sdk}")
    good = build(work, "FramesOracle")
    alternate = build(work, "FrameLeaf", "-p:DefineConstants=MISMATCH") / "FrameLeaf.dll"
    lower = build(work, "FrameLeaf", "-p:AssemblyVersion=0.9.0.0", label="lower_build") / "FrameLeaf.dll"
    for label, leaf in (("mismatch", alternate), ("lower", lower), ("missing", None)):
        destination = work / label
        shutil.copytree(good, destination, ignore=shutil.ignore_patterns("FrameLeaf.dll"))
        if leaf:
            shutil.copyfile(leaf, destination / leaf.name)
    images = [good / f"Frame{name}.dll" for name in ("Entry", "Middle", "Leaf")]
    images.extend(work / label / "FrameLeaf.dll" for label in ("mismatch", "lower"))
    digests = [hashlib.sha256(path.read_bytes()).hexdigest() for path in images]
    if len(set(digests[2:])) != 3:
        raise ValueError("leaf definitions must be distinct")
    for path, digest in zip(images, digests, strict=True):
        print(path.relative_to(work), "SHA256", digest)

    command = ("dotnet", "--fx-version", FX)
    version = f"{FX} width={struct.calcsize('P')}"
    oracle = run(work, "reference.txt", *command, good / "FramesOracle.dll")
    check_twins(work, native, command, good, images, version)
    check_leaves(work, native, command, alternate, version, frames)
    enums = enum_variant(work, good, command, version)
    enum_oracle = run(work, "enum-reference.txt", *command, enums / "FramesOracle.dll")
    if (enum_oracle[:-1] != oracle[:-1] or enum_oracle[-1] == oracle[-1] or
            enum_oracle[-1].split()[0] != "Widths" or len(enum_oracle[-1].split()) != 11):
        raise ValueError("enum variant must change only Widths")
    sites = run(work, "sites.txt", *command, good / "FramesOracle.dll", "sites")
    other = run(work, "mismatch.txt", *command, work / "mismatch/FramesOracle.dll", "mismatch")
    expected_missing = [f"{method} FileNotFoundException"
                        for method in ("Uncaught", "Direct", "Local", "LocalOwner", "Widths")]
    for label in ("missing", "lower"):
        binding = run(work, f"{label}.txt", *command, work / label / "FramesOracle.dll", label)
        if binding != [version, *expected_missing]:
            raise ValueError(f"unexpected {label} controls {binding!r}")
    expected_sites = ["Relay 0x0600000D IL_0004", "Forward 0x06000011 IL_0004",
                      "Uncaught 0x06000002 IL_0001", "Guard 0x06000001 IL_0002"]
    if len(sites) != 11 or sites[0] != version or sites[-4:] != expected_sites:
        raise ValueError(f"unexpected linked sites {sites!r}")
    if oracle[0] != version or [line.split()[0] for line in oracle[1:]] != ["Inputs", *CASES]:
        raise ValueError(f"unexpected oracle header or methods {oracle!r}")
    for row in oracle[1:]:
        name, *values = row.split()
        errors = [i for i, v in enumerate(values) if v == "OverflowException"]
        if len(values) != 10 or errors != ([4] if name == "Uncaught" else []):
            raise ValueError(f"unexpected oracle values {row!r}")
    neighbor = "WideUnsigned " + oracle[2 + CASES.index("WideUnsigned")].split()[2]
    if other != [version, "Uncaught MissingMethodException", "Wide MissingMethodException",
                 "Direct VerificationException", "Nested VerificationException", "Local VerificationException",
                 "Widths MissingMethodException", neighbor]:
        raise ValueError(f"unexpected mismatch controls {other!r}")
    print(f"Microsoft .NET SDK {sdk}", *oracle, *other, *sites[1:], sep="\n", flush=True)
    if native:
        actual = run(work, "native.txt", native.resolve(strict=True), *images)
        expected = [*oracle[1:], neighbor]
        if actual != expected:
            raise ValueError(f"expected {expected!r}, got {actual!r}")
        enum_images = [*images[:2], enums / "FrameLeaf.dll", *images[3:]]
        enum_actual = run(work, "enum-native.txt", native.resolve(strict=True), *enum_images)
        if enum_actual != [*enum_oracle[1:], neighbor]:
            raise ValueError(f"unexpected enum variant {enum_actual!r}")
        reject_enum_field(work, native, images, expected)
        print("Enum variant matched", enum_oracle[-1])
        count = len(CASES)
        print(f"NovaCLR ABI v1 methods={count} single={count * 10} batch={count + 1} "
              f"rejected={2 * (4 * count + 6)} mismatch_recovery=1")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--reference-only", action="store_true")
    mode.add_argument("--native", type=Path)
    parser.add_argument("--output", type=Path, help="retain inputs and outputs in a new directory")
    parser.add_argument("--frames", type=Path, help="also check enum frame identities with the internal probe")
    args = parser.parse_args()
    if args.frames and not args.native:
        parser.error("--frames requires --native")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.frames)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-linked-frames-") as directory:
            verify(Path(directory).resolve(), args.native, args.frames)
