"""Verify that the two pinned dependency sets are independent of assembly load order."""
import argparse
from itertools import permutations
from pathlib import Path
import subprocess

from decimal_cases import digest
from migration import require
from predicate_bits import ORACLE
from scalar_cases import framework
from wrapped_predicates import INTEROP


def verify(work, runtime, out):
    out.mkdir(parents=True)
    fixed = tuple(framework(runtime))
    interop = runtime / "System.Runtime.InteropServices.dll"
    dll, masks = work / "PredicateBits.dll", work / "PredicateBits.out"
    require(digest(interop) == INTEROP and digest(masks) == ORACLE, "wrong inputs")
    manifest = (work / "sample/inputs.sha256").read_text(encoding="utf8").splitlines()
    verified = {Path(row.split("  ", 1)[1]): row.split("  ", 1)[0] for row in manifest}
    require(len(verified) == len(manifest) and all(digest(p) == h for p, h in verified.items()),
            "changed direct sample images")
    total = 0
    for kind, images in (("fixed", fixed), ("facade", (*fixed, interop))):
        for i, order in enumerate(permutations(images)):
            if i == 0:
                # This order was run already. It supplies the reference output.
                continue
            for stage, folder in (("old", "old"), ("new", "removed")):
                for suffix in ("", "_audit"):
                    exe = work / folder / ("predicate_bits" + suffix + ".exe")
                    name = f"{stage}-{kind}{suffix}"
                    files = (exe, dll, masks, *order)
                    require(all(p in verified for p in files), "unverified runtime image")
                    result = subprocess.run([exe, "sample", stage, dll, masks, *order],
                                            capture_output=True, timeout=240)
                    (out / f"{name}-{i}.log").write_bytes(result.stdout + result.stderr)
                    expected = (work / "sample" / (name + ".log")).read_bytes()
                    require(result.returncode == 0 and not result.stderr and result.stdout == expected and
                            b"PASS HalfFlags rows=114" in result.stdout and b"PASS NativeFlags rows=242" in result.stdout,
                            f"changed dispatch or results for {name} order {i}")
                    total += 1
            print("PASS", kind, "both stages and hosts", *(path.name for path in order), flush=True)
    require(total == 24 and all(digest(p) == h for p, h in verified.items()), "incomplete or changed matrix")
    print("PASS", total, "additional orders across both builds and both hosts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("work", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(**vars(parser.parse_args()))
