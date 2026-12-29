"""Compare collectible reference cycles with two explicit NovaCLR host generations."""

import argparse
import os
from pathlib import Path
import shutil
import tempfile

from verify import build, digest, require, run

HERE = Path(__file__).resolve().parent
SIDES = ("Left", "Right")
SALTS = ((17, 37), (43, 71))
INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
DEPTHS = (0, 1, 2, 7, 63)
FX = "10.0.14"


def i32(x):
    return (x + (1 << 31)) % (1 << 32) - (1 << 31)


def expected():
    rows = [[FX], ["closed", "Direct", "Ring.Right", str(3 ^ 75)],
            ["closed", "Inherited", "Ring.Owner", str(3 ^ 93)],
            ["closed", "Return", "Ring.Owner", str(3 ^ 58)]]
    for group, salt in (("forward", 13), ("alternate", 31)):
        for method in ("ByDef", "ByRef", "BaseDef", "BaseRef"):
            base = method.startswith("Base")
            rows.append([group, method, "Ring.Owner" if base else "Ring.Right", str(3 ^ salt ^ (93 if base else 75))])
    for generation, salts in enumerate(SALTS):
        for side, name in enumerate(SIDES):
            local, peer = salts[side], salts[1 - side]
            for member, values in (
                ("Run", [i32((x ^ local ^ peer) + local) for x in INPUTS]),
                ("Relay", [x ^ local ^ peer for x in INPUTS]),
                ("Leaf", [x ^ local for x in INPUTS]),
                ("Bounce", [local * (d // 2 + 1) + peer * ((d + 1) // 2) for d in DEPTHS]),
                ("Advance", [3, 3, 8, 6, 6]),
            ):
                rows.append([str(generation), name, member, *map(str, values)])
        rows.append(["collected", str(generation)])
    return rows


def compare(work, oracle, native):
    require(oracle.is_file(), "missing CycleOracle.dll")
    print("oracle", digest(oracle))
    results = expected()
    images = {}
    for tier in ("0", "1"):
        for key in list(os.environ):
            if key.lower() in ("dotnet_tieredcompilation", "complus_tieredcompilation"):
                del os.environ[key]
        os.environ["DOTNET_TieredCompilation"] = tier
        output = work / ("pair-" + tier)
        actual = run(["dotnet", "--fx-version", FX, oracle, output], work, "reference-" + tier)
        require(actual == results, f"unexpected .NET {FX} observations for tier {tier}: {actual}")
        groups = {"0": SIDES, "1": SIDES, "decoy": SIDES, "closed": (*SIDES, "Owner"),
                  "forward": ("Left", "Head", "Middle"), "alternate": ("Left",)}
        for group, sides in groups.items():
            for side in sides:
                name = f"{group}/Cycle{side}.dll"
                file = output / name
                if tier == "0":
                    images[name] = digest(file)
                    print(name, images[name])
                else:
                    require(images[name] == digest(file), f"changed image between reference runs: {name}")
        print(f"Microsoft .NET {FX} tier={tier} rows=100 collected=2 closed=3 forwarded=8")
    require(len(set(images.values())) == 13, "expected thirteen distinct images")
    # Preserve each closed target's observed declaring type with its result.
    table = work / "expected.tsv"
    table.write_text("".join("\t".join(row) + "\n" for row in actual if len(row) in (4, 8)),
                     encoding="utf-8", newline="\n")
    print("expected.tsv", digest(table))
    if native:
        print("native", digest(native))
        rows = run([native, work / "pair-0", table], work, "native")
        require(rows == [["Registered cycles generations=2 directions=4 rows=100"],
                         ["LoadContext cycles owners=2 loads=3 rows=20 stale=6"],
                         ["Closed calls targets=3 senders=2"],
                         ["Forwarded calls hops=2 rows=8"]], f"native output: {rows}")
        print(*(row[0] for row in rows), sep="\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    work = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-cycles-"))
    if args.output:
        work.mkdir(parents=True)
    try:
        oracle = build(work, "CycleOracle", (HERE / "CycleOracle.cs").read_text(encoding="utf-8"), True)
        compare(work, oracle, args.native.resolve(strict=True) if args.native else None)
    except BaseException:
        print("Retained inputs", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
