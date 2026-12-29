"""Check .NET 10 field metadata, 64-bit literals, Decimal and platform operations on both SDK clients."""

import argparse
import hashlib
import json
from pathlib import Path

from check_pair import require
from depth_wasm import decimal_bits, i32, replay_jobs
from priority_wasm import INPUTS
from supplemental_wasm import fixture_pin
from wasm import Toolchain, digest


def fixtures(args):
    files = {}
    for stem, directory in (("LiteralInfo", args.literal), ("DecimalOperatorRefs", args.decimal),
                            ("LiteralAddresses", args.storage / "address"), ("LiteralStores", args.storage / "store"),
                            ("PlatformRefs", args.platform), ("WideAccess", args.wide), ("WideLoads", args.wide)):
        files[stem + ".dll"] = directory / (stem + ".dll")
        files[stem + ".tsv"] = directory / (stem + ".tsv" if stem.startswith("Wide") else "cases.tsv")
    files["reject.tsv"] = args.literal / "reject.tsv"
    files["expected.tsv"] = args.wide / "expected.tsv"
    return files


def decimal_cases():
    # The fixtures use explicit IL conversions before op_Implicit. The uint64 case
    # sign-extends the argument (conv.i8), then reinterprets the bits as unsigned.
    for name, width, signed in (("FromByte", 8, False), ("FromChar", 16, False), ("FromInt16", 16, True),
                                ("FromInt64", 64, True), ("FromSByte", 8, True), ("FromUInt16", 16, False),
                                ("FromUInt32", 32, False), ("FromUInt64", 64, False), ("UnaryPlus", 32, True)):
        values = []
        for x in INPUTS:
            n = x % (1 << width)
            if signed and n >= 1 << (width - 1):
                n -= 1 << width
            words = (abs(n) & 0xffffffff, abs(n) >> 32, 0, 0x80000000 if n < 0 else 0)
            values.append(decimal_bits(x, words))
        yield name, values


def xor_row(name, word):
    return name, [x ^ word for x in INPUTS]


def reference_lines(path, pin):
    data = path.read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == pin, "reviewed reference " + path.name)
    return data.decode("utf-8").splitlines()


def literal_cases(out):
    require(digest(out / "LiteralInfo.dll") ==
            "8a2738c219da0feea93a3ac73b0f197f5b0994f2c977beafd122986260f1c51f", "literal image")
    # Values are pinned with the .NET reference. Check every input and all flags
    # independently, including Public | Static | Literal | HasDefault.
    rows = reference_lines(out / "LiteralInfo.tsv", "03cb646bde3df5226a05185ce350966b630f05dc04af5cf509b82b633f99e604")
    require(len(rows) == 46 * 6, "literal methods")
    for i in range(46):
        value = int(rows[6 * i + 4].split("\t")[2])
        for member, word in (("Literal", 1), ("Static", 1), ("Init", 0), ("Flags", 0x8056),
                             ("Value", value), ("Type", 1)):
            yield xor_row(f"{member}{i:02}", word)


def wide_cases(out):
    rows = reference_lines(out / "expected.tsv", "48e1c95f1696044b00fa618c7407fe5cd21940f6a589fccb2a9b2ede4d8d5afd")
    fields = [row.split("\t") for row in rows]
    require(len(fields) == len({tuple(row[:3]) for row in fields}) == 69, "64-bit literal inventory")
    for i, row in enumerate(fields):
        value = int(row[4])
        require(0 <= value < 2**64, "literal bits")
        yield xor_row(f"L{i:02}", i32(value))
        yield xor_row(f"H{i:02}", i32(value >> 32))
    yield xor_row("LocalRaw", 73)
    yield xor_row("Control", 0)


def job(out, image, entries, negative=False):
    lines, diagnostics, rows = [], [], []
    table = "reject.tsv" if negative else image + ".tsv"
    for method, values in entries:
        rows.append("\t".join((image, method, *map(str, values))))
        if negative and method == "ReadOnlyValue":
            for x, value in zip(INPUTS, values, strict=True):
                sentinel = 2147483647 if value == -2147483648 else -2147483648
                diagnostics.extend([
                    f"LiteralInfo::{method} input={x} expected={value} actual={sentinel} status=5",
                    "  invoke: 0x06000115 IL_0015: GetValue requires a literal field "
                    "[LiteralInfo.dll!LiteralInfo.ReadOnlyValue]",
                ])
        else:
            lines.append(f"PASS {image}::{method} {len(INPUTS)}")
    count = len(rows)
    lines.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
    require((out / table).read_text(encoding="ascii").splitlines() == rows, table + " reference")
    return image + ".dll", table, lines, diagnostics


def oracle(out):
    controls = (xor_row("ReadOnlyValue", 0), xor_row("Control", 65535))
    # Only each caller's MissingFieldException handler stores one. The images
    # use ldsflda, stsfld and ldsfld respectively, with no writable storage.
    def catches(count):
        return (xor_row(f"F{i:02}", 1) for i in range(count))

    return (job(out, "LiteralInfo", literal_cases(out)),
            job(out, "LiteralInfo", controls, negative=True),
            job(out, "LiteralAddresses", catches(46)),
            job(out, "LiteralStores", catches(46)),
            job(out, "WideAccess", wide_cases(out)),
            job(out, "WideLoads", catches(69)),
            job(out, "DecimalOperatorRefs", decimal_cases()),
            job(out, "PlatformRefs", platform_cases()))


def platform_cases():
    for name in ("PlatformText", "PlatformHash", "PlatformEquals", "SystemText",
                 "VersionText", "VersionHash", "VersionEquals", "VersionCompare"):
        yield xor_row(name, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("literal", "wide", "decimal", "platform", "storage"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--print-pin", action="store_true", help="Only fingerprint trusted input files")
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--inputs-sha256")
    args = parser.parse_args()
    files = fixtures(args)
    if args.print_pin:
        print(fixture_pin(files))
        return
    if not all((args.install, args.wasm, args.packs, args.out, args.sha256, args.inputs_sha256)):
        parser.error("provide --install, --wasm, --packs, --out, --sha256 and --inputs-sha256")
    folder = args.out.resolve()
    report = replay_jobs(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
                         args.sha256.lower(), folder, files, args.inputs_sha256.lower(), oracle)
    report.update(literal_rows=1380, read_only_rejections=5, recovery_rows=5,
                  caught_addresses=230, caught_stores=230, wide_rows=700, caught_wide_loads=345,
                  decimal_rows=45, platform_rows=40)
    (folder / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="ascii")
    print("Windows and Node matched 2975 rows and rejected 5 reads of nonliteral storage per host")


if __name__ == "__main__":
    main()
