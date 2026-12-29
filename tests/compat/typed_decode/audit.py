"""Compare static inventory, a typed decoder probe and C# 14 execution visits."""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess


HERE = Path(__file__).resolve().parent
SUITE = HERE.parent / "csharp14"
PATCHES = ("10.0.10", "10.0.14")


def inventory(patch, names):
    path = HERE.parent / "il" / f"win-x64-{patch}.json"
    snapshot = json.loads(path.read_text(encoding="utf-8"))
    il = snapshot["scan"]["il"]
    counts = {}
    for name, entry in il["opCodes"].items():
        code = int(entry["encoding"], 16)
        if names.setdefault(code, name) != name or code in counts:
            raise ValueError(f"inconsistent opcode {code:02X} in {path}")
        counts[code] = entry["count"]
    if snapshot["patch"] != patch or sum(counts.values()) != il["instructions"]:
        raise ValueError(f"inconsistent snapshot {path}")
    return counts


def observe(driver, dll, names, decode_only):
    reference = json.loads((SUITE / "reference.json").read_text(encoding="utf-8"))
    if hashlib.sha256(dll.read_bytes()).hexdigest().upper() != reference["sha256"].upper():
        raise ValueError("CSharp14.dll does not match reference.json")
    process = subprocess.run(
        [driver.resolve(), dll, SUITE / "expected.tsv"],
        input="".join(f"{code}\n" for code in sorted(names)),
        text=True, stdout=subprocess.PIPE, check=True,
    )
    rows = {"probe": {}, "entry": {}, "body": {}, "visit": {}}
    for line in process.stdout.splitlines():
        kind, key, value = line.split()
        if kind != "entry":
            key = int(key)
        if key in rows[kind]:
            raise ValueError(f"duplicate {kind} {key}")
        rows[kind][key] = int(value)
    probe = rows["probe"]
    if probe.keys() != names.keys() or set(probe.values()) - {0, 5}:
        raise ValueError("incomplete or invalid decoder probe")
    body, visit = rows["body"], rows["visit"]
    if not body or not visit.keys() <= body.keys() or any(probe[op] for op in body):
        raise ValueError("inconsistent decoded and visited opcodes")
    if decode_only:
        if rows["entry"] or visit:
            raise ValueError("expected a decoder-only driver")
    elif not visit or rows["entry"] != reference["results"]:
        raise ValueError("missing typed visits or results differ from reference.json")
    return probe, body, visit, len(rows["entry"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--decode-only", action="store_true",
                        help="use NOVACLR_DECODE_ONLY driver and omit execution evidence")
    parser.add_argument("driver", type=Path)
    parser.add_argument("dll", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    names = {}
    snapshots = {patch: inventory(patch, names) for patch in PATCHES}
    probe, body, visit, methods = observe(args.driver, args.dll, names, args.decode_only)
    header = "encoding\topcode\t10.0.10_static\t10.0.14_static\tdecode_status\tCSharp14_static"
    lines = [header if args.decode_only else header + "\tCSharp14_visits"]
    for code, name in sorted(names.items()):
        occurrences = [snapshot.get(code, 0) for snapshot in snapshots.values()]
        row = [f"{code:02X}", name, *occurrences, probe[code], body.get(code, 0)]
        if not args.decode_only:
            row.append(visit.get(code, 0))
        lines.append("\t".join(map(str, row)))
    args.output.write_text("\n".join(lines) + "\n", encoding="utf-8")
    for patch, counts in snapshots.items():
        accepted = [count for code, count in counts.items() if probe[code] == 0]
        print(f"{patch} decoder {len(accepted)}/{len(counts)} encodings, "
              f"{sum(accepted)}/{sum(counts.values())} static occurrences")
    print(f"CSharp14 decoded {len(body)} encodings in {sum(body.values())} instructions")
    if not args.decode_only:
        print(f"visited {len(visit)} encodings in {sum(visit.values())} steps, "
              f"{methods} typed entry results matched")


if __name__ == "__main__":
    main()
