"""Check earlier Sign routes, integer predicates and retained generic adapters with both host pairs."""
import argparse
from pathlib import Path

from decimal_cases import INPUTS, digest, invoke
from migration import require
from priority_float_signs import capture
from priority_replay import signed
from scalar_cases import framework
from verify_wrapped_signs import adjacent
from wrapped_predicates import BASIC, INTEROP
import wrapped_signs


def verify(baseline, removed, runtime, fixtures, inputs, out):
    out.mkdir(parents=True)
    dll, masks, sites = wrapped_signs.read_fixture(fixtures / "wrapped2")
    expected = {(key, x): (v, 0) for key, values in masks.items() for x, v in zip(INPUTS, values, strict=True)}
    interop = runtime / "System.Runtime.InteropServices.dll"
    vb = runtime / "Microsoft.VisualBasic.Core.dll"
    files = framework(runtime)
    require(digest(interop) == INTEROP and digest(vb) == BASIC, "wrong framework")
    for name, h in signed.INPUTS.items():
        require(digest(inputs / name) == h, "wrong Priority inputs")
    entries = (b"Math24Cases\tIntegers\t", b"NativeFloat25Cases\tIntegers\t",
               b"Math24Cases\tInvalidOperations\t", b"NativeFloat25Cases\tInvalidInputs\t")
    selected = [row for row in (inputs / "cases.tsv").read_bytes().splitlines(keepends=True) if row.startswith(entries)]
    require(len(selected) == 4, "wrong integer and sign controls")
    cases = out / "cases.tsv"
    cases.write_bytes(b"".join(selected))
    images = [dll, *files, vb, interop, inputs / "Priority.dll", cases,
              *(f / name for f in (baseline, removed) for name in ("priority_plain.exe", "bcl_audit_host.exe"))]
    hashes = {path: digest(path) for path in images}
    (out / "inputs.sha256").write_text("".join(f"{h}  {path}\n" for path, h in hashes.items()), encoding="utf8")
    for mode, extra in (("fixed", []), ("facade", [interop])):
        first = None
        for label, pair in (("prior", baseline), ("new", removed)):
            name = mode + "-" + label
            actual, dispatch, log = invoke(pair, out, name, extra + files, dll, masks)
            require(actual == expected, "wrong Sign results")
            n, thrown = wrapped_signs.check(masks, sites, hashes[dll], dispatch, log, mode)
            deps = [arg for ref in [*extra, vb, *files] for arg in ("--load", ref)]
            whole = capture(pair, out / ("controls-" + name), deps, inputs / "Priority.dll", cases, 4)
            combined = actual, dispatch, log.read_bytes(), whole
            if first is None:
                first = combined
            require(combined == first, "adjacent route changed")
            print("PASS", name, len(actual), "Sign rows", n, "events", thrown, "throws",
                  len(whole[0]), "control dispatches", len(whole[1]), "control events", flush=True)
    adjacent(baseline, removed, runtime, fixtures / "sign-controls1", out)
    require(all(digest(path) == h for path, h in hashes.items()), "changed input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("baseline", "removed", "runtime", "fixtures", "inputs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    verify(**vars(parser.parse_args()))
