"""Negative companions to the Opaque/Cleanup positives in sum_public.py.

Use a freshly built sum_public.exe, the matching SumPublic.dll and the
Microsoft.NETCore.App runtime directory. Only write mutated copies to --out.
A rejection for these malformed inputs alone cannot prove callback support.
"""

import argparse
from pathlib import Path
import subprocess

from sum_trace import checked_images


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True)
    parser.add_argument("--caller", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    original = args.caller.read_bytes()
    images = checked_images(args.runtime)
    for slot in ("GetEnumerator", "MoveNext", "get_Current", "Dispose"):
        # The C# fixture has one NUL-terminated metadata spelling per slot.
        # The CLI string heap can share suffixes with explicit bridge names.
        old = slot.encode("ascii") + b"\0"
        require(original.count(old) == 1, f"ambiguous slot spelling {slot}")
        changed = original.replace(old, old[:-2] + b"X\0")
        require(len(changed) == len(original) and changed != original, slot)
        path = args.out / f"missing-{slot}.dll"
        path.write_bytes(changed)
        result = subprocess.run([args.host, "full", path, *images], input=b"Opaque\nCleanup\n",
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=90, check=True)
        (args.out / f"{slot}.out").write_bytes(result.stdout)
        (args.out / f"{slot}.err").write_bytes(result.stderr)
        require(not result.stderr, result.stderr)
        rows = result.stdout.decode("utf-8").splitlines()
        require(len(rows) == 16, rows)
        for index, line in enumerate(rows):
            phase, name, action, row, status, _, diagnostic = line.split("\t", 6)
            expected = "Opaque" if index < 8 else "Cleanup"
            actions = [("single", str(i)) for i in range(6)] + [("batch", "-1"), ("retry", "0")]
            require(phase == "full" and name == expected and (action, row) == actions[index % 8], line)
            require(status == "3" and "operand type mismatch" in diagnostic, line)
        print(f"{slot}: rejected {len(rows)} rows before enumeration")


if __name__ == "__main__":
    main()
