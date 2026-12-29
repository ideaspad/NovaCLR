"""Negative controls for verify.py --native HOST or --reference-only (.NET 10 SDK).

Only the valid SkipLocalsInit and branch controls run under .NET. Invalid bodies
exercise NovaCLR's verifier policy. A failed check aborts the parent run.
"""

from dataclasses import dataclass
from pathlib import Path
import shutil
import struct
import subprocess


FX = "10.0.14"
ORACLE = "ByrefOracle.dll"
OWNERS = ("Entry", "Middle", "Leaf")

# Pin each instruction stream before patching it. A new compiler can move a
# call or change its MemberRef token. Review the new IL before accepting it.
ORIGINAL = {
    "Leaf.Edit": "03 02 4a 54 02 02 4a 1d 5a 04 4a 58 54 2a",
    "Leaf.Observe": "02 02 4a 1f 0b 59 54 03 4a 2a",
    "Leaf.Location": "02 02 4a 1f 17 58 54 03 4a 2a",
    "Leaf.Unsigned": "03 02 4b 54 02 02 4b 1f 1f 58 54 04 4b 17 64 2a",
    "Middle.Unsigned": "02 03 04 28 16 00 00 0a 2a",
    "Leaf.WideInt64": "03 02 4c 55 02 02 4c 21 01 00 00 00 01 00 00 00 58 55 04 4c 1f 25 63 2a",
    "Leaf.WideUInt64": "03 02 4c 55 02 02 4c 21 01 00 00 00 03 00 00 00 59 55 04 4c 1f 25 64 2a",
    "Middle.WideInt64": "02 03 04 28 17 00 00 0a 2a",
    "Middle.WideUInt64": "02 03 04 28 18 00 00 0a 2a",
    "Entry.WideSigned": ("02 6a 1f 20 62 21 78 56 34 12 10 32 54 76 61 0a 12 00 12 01 12 00 "
                         "28 1b 00 00 0a 06 1f 20 63 61 07 1f 13 63 61 69 2a"),
    "Entry.WideUnsigned": ("02 6e 1f 20 62 21 78 56 34 12 10 32 54 f6 61 0a 12 00 12 01 12 00 "
                           "28 1c 00 00 0a 06 1f 20 64 61 07 1f 13 64 61 69 2a"),
    "Entry.UnsignedAlias": "02 20 03 00 00 80 61 0a 12 00 12 01 12 00 28 1a 00 00 0a 06 19 64 61 07 61 2a",
    "Middle.Edit": "02 03 04 28 0f 00 00 0a 2a",
    "Middle.Observe": "02 03 28 11 00 00 0a 2a",
    "Middle.Location": "02 03 28 15 00 00 0a 2a",
    "Middle.Owned": "02 1f 0b 61 0a 12 00 12 01 0f 00 28 0f 00 00 0a 06 07 1f 0d 5a 58 2a",
    "Entry.Local": "02 1f 11 58 0a 02 1f 57 61 0b 12 00 12 02 12 01 28 0e 00 00 0a 06 08 19 62 58 07 59 2a",
}

# Leaf.Edit reads slot and compares it to zero. The taken arm writes 2 to
# old, the other arm writes 1. Both reach the same ret at IL_000D. The
# fallthrough reaches it one instruction later, even with its store removed.
BRANCH = bytes.fromhex("02 4a 16 30 05 03 17 54 2b 03 03 18 54 2a")


@dataclass(frozen=True)
class Case:
    label: str
    method: str
    offset: int
    replacement: str
    fault: int
    entry: str = "Local"
    status: int = 3
    branched: bool = False


CASES = (
    # Observe(ref int, in int). Never grant write access by forwarding.
    Case("write-in", "Leaf.Observe", 0, "03", 6, "ReadOnlyAlias"),
    Case("in-to-ref", "Middle.Observe", 0, "03 02", 2, "ReadOnlyAlias"),
    Case("write-location", "Leaf.Location", 0, "03", 6, "LocationAlias"),
    Case("location-to-ref", "Middle.Location", 0, "03 02", 2, "LocationAlias"),
    Case("u4-read-out", "Leaf.Unsigned", 1, "03", 2, "UnsignedAlias"),
    Case("u4-missing-out", "Leaf.Unsigned", 0, "02", 15, "UnsignedAlias"),
    Case("u4-write-in", "Leaf.Unsigned", 4, "04", 10, "UnsignedAlias"),
    Case("u4-in-to-ref", "Middle.Unsigned", 0, "04", 3, "UnsignedAlias"),
    Case("u4-load-i4", "Leaf.Unsigned", 2, "4a", 2, "UnsignedAlias"),
    # Replace ldloca.s (uint cell) with ldarga.s (int x) at the same call.
    Case("u4-signed-source", "Entry.UnsignedAlias", 8, "0f", 14, "UnsignedAlias"),
    Case("wide-read-out", "Leaf.WideInt64", 1, "03", 2, "WideSigned"),
    Case("wide-missing-out", "Leaf.WideUInt64", 0, "02", 23, "WideUnsigned"),
    Case("wide-write-in", "Leaf.WideInt64", 4, "04", 17, "WideSigned"),
    Case("wide-in-to-ref", "Middle.WideUInt64", 0, "04", 3, "WideUnsigned"),
    Case("wide-out-to-in", "Middle.WideInt64", 2, "03", 3, "WideSigned"),
    Case("wide-load-i4", "Leaf.WideUInt64", 2, "4a", 2, "WideUnsigned"),
    Case("wide-store-i4", "Leaf.WideInt64", 3, "54", 3, "WideSigned"),
    # Preserve evaluation widths while swapping the actual target overload.
    Case("wide-wrong-forward", "Middle.WideInt64", 4, "18", 3, "WideSigned"),
    Case("wide-wrong-unsigned", "Entry.WideUnsigned", 23, "1b", 22, "WideUnsigned"),
    Case("wide-wrong-signed", "Entry.WideSigned", 23, "1c", 22, "WideSigned"),
    Case("in-to-out", "Middle.Edit", 1, "04", 3),
    # Edit(ref int, out int, in int). The first store must initialize old.
    Case("read-out", "Leaf.Edit", 1, "03", 2),
    Case("missing-out", "Leaf.Edit", 0, "02", 13),
    Case("partial-out", "Leaf.Edit", 5, "00 00 00", 13, branched=True),
    # All operands must be readable *before* applying the effects of out.
    Case("out-to-ref", "Middle.Edit", 0, "03 02", 3),
    Case("out-to-in", "Middle.Edit", 2, "03", 3),
    Case("alias-out-ref", "Middle.Edit", 0, "03", 3),
    Case("rebind-argument", "Leaf.Edit", 0, "02 10 01 03 17 54 02 02 4a 17 58 54 00", 1),
    Case("load-scalar", "Leaf.Edit", 1, "17", 2),
    Case("store-address", "Leaf.Edit", 0, "03 02 54 00", 2),
    Case("load-u4", "Leaf.Edit", 2, "4b", 2, status=5),
    Case("store-i8", "Leaf.Edit", 3, "55", 3, status=5),
    # Both local-bearing methods run without InitLocals, as in the control.
    Case("local-to-ref", "Entry.Local", 11, "02 12 00", 16),
    Case("local-to-in", "Entry.Local", 15, "02", 16),
    Case("alias-local-ref", "Entry.Local", 11, "02", 16),
    Case("unassigned-local", "Entry.Local", 13, "00", 22),
    Case("nested-to-ref", "Middle.Owned", 6, "01 12 00", 11, "Nested"),
    Case("nested-to-in", "Middle.Owned", 9, "12 01", 11, "Nested"),
    Case("alias-nested-ref", "Middle.Owned", 6, "01", 11, "Nested"),
    Case("unassigned-nested", "Middle.Owned", 8, "00", 17, "Nested"),
)


def run(folder, log, *args):
    with (folder / log).open("wb") as output:
        result = subprocess.run(args, cwd=folder, stdout=output, stderr=subprocess.STDOUT, timeout=60)
    text = (folder / log).read_text(encoding="utf-8")
    if result.returncode:
        raise RuntimeError(f"{folder.name}/{log} exited {result.returncode}\n{text}")
    return text.splitlines()


def locate(work, source, originals):
    rows = run(work, "bodies.txt", "dotnet", "--fx-version", FX, source / ORACLE, "bodies")
    if not rows or rows[0] != f"{FX} width={struct.calcsize('P')}":
        raise ValueError(f"unexpected method body reader {rows[:1]}")
    sites = {}
    for row in rows[1:]:
        method, token, hex_code = row.split()
        if method not in ORIGINAL:
            continue
        owner = method.split(".")[0]
        code = bytes.fromhex(hex_code)
        image = originals[owner]
        if (method in sites or int(token, 16) >> 24 != 6 or
                code != bytes.fromhex(ORIGINAL[method]) or image.count(code) != 1):
            raise ValueError(f"review the original {method} IL and token: {row}")
        sites[method] = token, image.index(code)
    if sites.keys() != ORIGINAL.keys():
        raise ValueError(f"missing method bodies: {ORIGINAL.keys() - sites.keys()}")
    return sites


def without_init(image, start, method):
    # The two methods with locals use a 3-DWORD fat header, no EH section.
    if start < 12 or start % 4:
        raise ValueError(f"unaligned fat header for {method}")
    flags, _, size, signature = struct.unpack_from("<HHII", image, start - 12)
    if flags != 0x3013 or size != len(bytes.fromhex(ORIGINAL[method])) or signature >> 24 != 0x11:
        raise ValueError(f"unexpected method header for {method}")
    result = bytearray(image)
    result[start - 12] &= ~0x10
    return bytes(result)


def write_images(folder, data):
    folder.mkdir()
    files = []
    for owner in OWNERS:
        path = folder / f"Byref{owner}.dll"
        path.write_bytes(data[owner])
        files.append(path)
    return files


def control(folder, native, source, data):
    images = write_images(folder, data)
    for name in (ORACLE, "ByrefOracle.runtimeconfig.json", "ByrefOracle.deps.json"):
        shutil.copyfile(source / name, folder / name)
    reference = run(folder, "reference.txt", "dotnet", "--fx-version", FX, folder / ORACLE)
    expected = [line for line in reference if line.startswith(("Local ", "Nested "))]
    if (len(reference) < 2 or reference[0] != f"{FX} width={struct.calcsize('P')}" or
            [row.split()[0] for row in expected] != ["Local", "Nested"] or
            any(len(row.split()) != 11 for row in expected)):
        raise ValueError(f"unexpected assigned control: {reference}")
    if native and run(folder, "native.txt", native, "--control", *images) != expected:
        raise ValueError(f"assigned control differs from .NET in {folder}")
    direct, = [line.split() for line in reference if line.startswith("Direct ")]
    if len(direct) != 11 or reference[1].split()[:3] != ["Inputs", "7", "-3"]:
        raise ValueError("unexpected Direct recovery input or result count")
    return f"Direct {int(direct[2])}"


def check_rejection(case, token, rows, recovery):
    owner = case.method.split(".")[0]
    site = f"{token} IL_{case.fault:04X}"
    # The oracle appends the result type to distinguish the two Wide bodies.
    method = case.method.replace(".WideInt64", ".Wide").replace(".WideUInt64", ".Wide")
    target = f"[Byref{owner}.dll!Borrow.{method}]"
    if len(rows) != 3 or rows[2] != recovery:
        raise ValueError(f"{case.label}: missing diagnostic or recovery {rows!r}")
    prefix, suffix = f"single=invoke: {site}: ", f" {target}"
    if (not rows[0].startswith(prefix) or not rows[0].endswith(suffix) or
            not rows[0][len(prefix):-len(suffix)].strip()):
        raise ValueError(f"{case.label}: expected {site} at {target}, got {rows[0]!r}")
    if rows[1] != rows[0].replace("single=invoke: ", "batch=invoke: row=0 ", 1):
        raise ValueError(f"{case.label}: single and batch disagree")


def verify_mutations(work: Path, native: Path | None, images: list[Path]):
    """Use fresh subdirectories. Never write into the compiler output directory."""
    work = work.resolve()
    source = images[0].parent
    if list(images) != [source / f"Byref{name}.dll" for name in OWNERS]:
        raise ValueError("expected Entry, Middle and Leaf in the oracle directory")
    originals = {owner: path.read_bytes() for owner, path in zip(OWNERS, images, strict=True)}
    sites = locate(work, source, originals)
    data = dict(originals)
    for method in ("Entry.Local", "Middle.Owned"):
        owner = method.split(".")[0]
        data[owner] = without_init(data[owner], sites[method][1], method)
    recovery = control(work / "assigned", native, source, data)
    if len(BRANCH) != len(bytes.fromhex(ORIGINAL["Leaf.Edit"])):
        raise ValueError("branch control must preserve the code size")
    leaf = bytearray(data["Leaf"])
    start = sites["Leaf.Edit"][1]
    leaf[start:start + len(BRANCH)] = BRANCH
    branches = data | {"Leaf": bytes(leaf)}
    if control(work / "assigned-branches", native, source, branches) != recovery:
        raise ValueError("independent recovery control changed")
    for case in CASES:
        token, start = sites[case.method]
        owner = case.method.split(".")[0]
        baseline = branches if case.branched else data
        code = baseline[owner][start:start + len(bytes.fromhex(ORIGINAL[case.method]))]
        replacement = bytes.fromhex(case.replacement)
        end = case.offset + len(replacement)
        if end > len(code) or case.fault >= len(code) or code[case.offset:end] == replacement:
            raise ValueError(f"invalid IL patch for {case.label}")
        patched = bytearray(baseline[owner])
        patched[start + case.offset:start + end] = replacement
        folder = work / case.label
        paths = write_images(folder, baseline | {owner: patched})
        expected = (f"{case.entry} status={case.status} {case.method} {token} IL_{case.fault:04X}\n"
                    f"IL={patched[start:start + len(code)].hex(' ')}\n")
        (folder / "expected.txt").write_text(expected, encoding="utf-8")
        if native:
            rows = run(folder, "native.txt", native, "--reject", *paths, case.entry, str(case.status))
            check_rejection(case, token, rows, recovery)
    if any(path.read_bytes() != originals[owner] for owner, path in zip(OWNERS, images, strict=True)):
        raise ValueError("original images changed during verifier controls")
    result = "verified single, batch and recovery" if native else "generated only"
    print(f"Byref IL controls assigned=20 assigned_branches=20 mutations={len(CASES)} ({result})")
