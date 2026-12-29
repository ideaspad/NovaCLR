"""Check malformed Math.Sign edges and recovery with two NovaCLR hosts.

Run after float_signs.py with --hosts REMOVED --runtime FX --fixture SIGN_CASES
--out FRESH. Use a private temporary image for each invalid edge. Only the two
NovaCLR hosts receive modified assemblies. Failures exit nonzero.
"""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, digest, invoke
from float_signs import expected, read_fixture
from migration import require
from scalar_cases import framework


# Final comparison block followed by get_Arithmetic_NaN, newobj and throw.
FINAL = {
    "Single": bytes.fromhex("0222000000003302162A"),
    "Double": bytes.fromhex("022300000000000000003302162A"),
}
TAIL = bytes.fromhex("288221000673BA0C00067A")


def controls(kind):
    tail = FINAL[kind] + TAIL
    # Try the zero-argument overload, which cannot consume the resource string.
    yield "ctor", tail.replace(b"\x73\xBA", b"\x73\xB9"), 5, "unsupported foreign constructor"
    # An actual GetResourceString call at this point would lack an argument.
    where = "0x06000690 IL_001E" if kind == "Single" else "0x0600068A IL_002A"
    yield "lookup", tail.replace(b"\x28\x82\x21", b"\x28\x56\x1F"), 3, where + ": stack underflow"
    yield "restored", tail, 0, ""


def verify(hosts, runtime, fixture, out):
    facade, core = framework(runtime)
    original = core.read_bytes()
    require(digest(core) == CORE, "wrong CoreLib")
    dlls, rows, sites = read_fixture(fixture)
    images = [digest(p) for p in dlls]
    out.mkdir(parents=True)
    for kind in FINAL:
        needle = FINAL[kind] + TAIL
        require(original.count(needle) == 1, "unrecognized Math.Sign body")
        name = f"Direct_{kind}_5"
        selected = {name: rows[name]}
        for mode, replacement, status, diagnostic in controls(kind):
            label = kind + "-" + mode
            with TemporaryDirectory(dir=out) as private:
                module = core
                if status:
                    module = Path(private) / core.name
                    module.write_bytes(original.replace(needle, replacement))
                actual, dispatch, log = invoke(hosts, out, label, [facade, module], dlls[0], selected)
            if status:
                wanted = [(-(1 << 31), status)] * len(INPUTS)
                text = (out / (label + ".priority_plain.log")).read_text(encoding="utf8")
                require(text.count(diagnostic) == len(INPUTS), label + " wrong first error")
            else:
                wanted = [(value, 0) for value in rows[name]]
            require([actual[name, x] for x in INPUTS] == wanted, label + " wrong result")
            routes, events = expected(selected, sites, images, "reject" if status else "managed")
            require(dispatch == routes and [row.split("\t") for row in log.read_text().splitlines()] == events,
                    label + " unexpected execution")
            print("PASS", label, len(actual), "rows", status, "status", len(events), "events", flush=True)
    require(digest(core) == CORE and [digest(p) for p in dlls] == images, "changed Sign input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "fixture", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.fixture, args.out)
