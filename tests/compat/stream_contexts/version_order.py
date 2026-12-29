"""Compare negative assembly lookups using one .NET and one NovaCLR process per history."""

import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile

from verify import INPUTS, array, build, run
from versions import HIGH, PAYLOAD

HERE = Path(__file__).resolve().parent
TYPE = "StreamVersionOrder"
# Query bits 0..6 are simple, lower case, upper case, full, lower version,
# higher version, then the original simple name again.
HIT = 0b1011111
VIA_FULL = 0b0011000


def cases():
    trials = [
        ("Clean", 0, "Simple"),
        ("OwnSimple", 1, "Simple"),
        ("PeerSimple", 2, "Simple"),
        ("DefaultSimple", 3, "Simple"),
        ("OwnFull", 1, "Exact"),
        ("PeerFull", 2, "Exact"),
        ("DefaultFull", 3, "Exact"),
        ("OwnLower", 1, "Lower"),
        ("OwnUpper", 1, "Upper"),
        ("OwnFolded", 1, "Folded"),
        ("OwnHigher", 1, "High"),
    ]
    for path, prefix in enumerate(("Context", "Text", "Name")):
        for standard, target in ((False, "Private"), (True, "Default")):
            for label, before, key in trials:
                if path and label not in ("Clean", "OwnSimple", "PeerSimple", "OwnFull"):
                    continue
                missed = before and key in ("Simple", "Lower", "Upper")
                # The other contexts can fall back to Default but not to a private image.
                if standard:
                    visible = VIA_FULL if missed else HIT
                    mask = sum(visible << n for n in (0, 7, 14, 21))
                else:
                    mask = VIA_FULL if before == 1 and missed else HIT
                first = 1 if before else 0
                # Subsequent rows still see the Default image from the first row.
                later = 2 if standard and key in ("Exact", "Folded") else first
                name = prefix + target + label
                call = f"Probe({path}, {str(standard).lower()}, {before}, {key})"
                yield name, call, mask | first << 28, mask | later << 28
        for key, mask in (("Simple", 0b110011), ("Lower", 0b010110), ("Upper", 0b011010), ("Folded", 0b111111)):
            yield prefix + "Supply" + key, f"Resolve({path}, {key})", mask, mask


def prepare(work):
    payload = build(work / "high", PAYLOAD, "public static class Marker { }\n", bytes([42]), version=HIGH)
    template = (HERE / "VersionOrder.cs").read_text(encoding="utf-8")
    source = template.replace("/*HIGH_BYTES*/", array(payload.read_bytes()))
    methods, calls, expected = [], [], {}
    for name, expression, first, later in cases():
        methods.append(f"public static int {name}(int x) => x ^ {expression};")
        calls.append(f"case nameof({name}): Write(nameof({name}), {name}); break;")
        masks = [first] + [later] * (len(INPUTS) - 1)
        values = [str(x ^ mask) for x, mask in zip(INPUTS, masks, strict=True)]
        expected[name] = "\t".join([TYPE, name, *values])
    source = source.replace("/*METHODS*/", "\n    ".join(methods)).replace("/*CALLS*/", "\n            ".join(calls))
    dll = build(work / "caller", TYPE, source)
    shutil.copyfile(dll, work / dll.name)
    return dll, expected


def collect(work, dll, expected):
    raw = work / "version-order-reference.tsv"
    different = []
    with raw.open("w", encoding="utf-8", newline="\n") as output:
        for name, wanted in expected.items():
            rows = run(work, "dotnet", "--fx-version", "10.0.14", dll, name)
            if len(rows) != 2 or rows[0] != "10.0.14":
                raise ValueError(f"invalid .NET output for {name}: {rows}")
            print(rows[1], file=output, flush=True)
            if rows[1] != wanted:
                different.append((name, wanted, rows[1]))
    print("Microsoft .NET 10.0.14", len(expected), "processes", hashlib.sha256(raw.read_bytes()).hexdigest(),
          flush=True)
    if different:
        raise ValueError(f"unexpected .NET observations: {different}")
    return raw


def verify(work, native):
    dll, expected = prepare(work)
    raw = collect(work, dll, expected)
    if raw.read_text(encoding="utf-8") != (HERE / raw.name).read_text(encoding="utf-8"):
        raise ValueError("different from recorded .NET reference")
    failures = []
    for row in raw.read_text(encoding="utf-8").splitlines():
        name = row.split("\t")[1]
        case = work / f"{name}.tsv"
        case.write_text(row + "\n", encoding="utf-8", newline="\n")
        if native:
            try:
                result = run(work, native, dll.name, case.name)
                if result != [f"PASS {TYPE}::{name} 5", "NovaCLR priority methods=1 rows=5 exceptions=0"]:
                    raise RuntimeError(f"unexpected native response: {result}")
            except RuntimeError as error:
                (work / f"{name}.err").write_text(str(error), encoding="utf-8")
                failures.append(name)
    if failures:
        first = (work / f"{failures[0]}.err").read_text(encoding="utf-8")
        raise ValueError(f"{len(failures)} failed native histories in {work}: {failures}\n{first}")
    if native:
        print("NovaCLR", len(expected), "processes", len(expected) * len(INPUTS), "rows")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-version-order-")).resolve()
    try:
        verify(directory, options.native.resolve(strict=True) if options.native else None)
    except BaseException:
        print("Retained inputs:", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
