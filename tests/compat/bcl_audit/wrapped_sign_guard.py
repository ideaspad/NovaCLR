"""Test field provenance, read-only access and failure recovery for wrapped Sign.

Pass --fixture FOLDER from wrapped_signs.py, --hosts REMOVED --runtime FX --out FRESH.
Only NovaCLR receives private modified copies of the pinned runtime assembly.
"""
import argparse
from pathlib import Path
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, digest, invoke
from migration import require
from priority_wrapped_signs import INTEROP
from scalar_cases import framework
from wrapped_signs import check, read_fixture


# Half.IsNegative, NFloat.Sign and the throw branch of Half.Sign respectively.
HALF = bytes.fromhex("02 7B 3A050004 68 16 FE04 2A")
NATIVE = bytes.fromhex("02 7B D8130004 28 90120006 2A")
FAULT = bytes.fromhex("02 28 82140006 2C0B 28 82210006 73 BA0C0006 7A")


def mutations(kind):
    body, other = (HALF, NATIVE) if kind == "Half" else (NATIVE, HALF)
    # The replacement field is a genuine, same-named, init-only CoreLib FieldDef.
    yield "owner", body, body[:2] + other[2:6] + body[6:], "unsupported external value access"
    yield "address", body, body[:1] + b"\x7c" + body[2:], "unsupported external value access"
    if kind == "Half":
        yield "ctor", FAULT, FAULT.replace(b"\x73\xBA", b"\x73\xB9"), "unsupported foreign constructor"
    yield "restore", body, body, ""


def verify(hosts, runtime, fixture, out):
    facade, core = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    dll, rows, sites = read_fixture(fixture)
    sources = [dll, core, facade, interop, hosts / "bcl_audit_host.exe", hosts / "priority_plain.exe"]
    hashes = {path: digest(path) for path in sources}
    require(hashes[core] == CORE and hashes[interop] == INTEROP, "wrong runtime")
    content = core.read_bytes()
    out.mkdir(parents=True)
    client = dll.read_bytes()
    for kind, other in (("Half", "NFloat"), ("NFloat", "Half")):
        # Both signatures use real value types. Swapping the parameter must
        # never let an otherwise valid signature authorize another owner.
        prefix = kind + "-parameter"
        selected = {kind + "_0_1": rows[kind + "_0_1"]}
        original = bytes.fromhex(sites[kind + "_0_1"][-1][5])
        replacement = bytes.fromhex(sites[other + "_0_1"][-1][5])
        require(len(original) == len(replacement) and original != replacement and
                client.count(original) == 1, "ambiguous Sign reference")
        with TemporaryDirectory(dir=out) as temp:
            copy = Path(temp) / dll.name
            copy.write_bytes(client.replace(original, replacement))
            actual, dispatch, log = invoke(hosts, out, prefix, [interop, facade, core], copy, selected)
        require(len(actual) == len(INPUTS) and set(actual.values()) == {(-(1 << 31), 5)} and
                not dispatch and not log.read_bytes(), prefix + " accepted foreign value parameter")
        print("PASS", prefix, len(actual), "rows", len(dispatch), "dispatches", flush=True)
    for kind in ("Half", "NFloat"):
        selected = {name: rows[name] for name in (kind + "_0_1", kind + "_10_1")}
        for label, original, modified, reason in mutations(kind):
            prefix = kind + "-" + label
            require(content.count(original) == 1, "unrecognized source IL for " + prefix)
            with TemporaryDirectory(dir=out) as temp:
                module = core
                if reason:
                    require(modified != original and len(modified) == len(original), "invalid private patch")
                    module = Path(temp) / core.name
                    module.write_bytes(content.replace(original, modified))
                actual, dispatch, log = invoke(hosts, out, prefix, [interop, facade, module], dll, selected)
            expected = {(key, x): (-(1 << 31), 5) if reason else (v, 0)
                        for key, values in selected.items() for x, v in zip(INPUTS, values, strict=True)}
            require(actual == expected, prefix + " wrong result")
            if reason:
                text = (out / (prefix + ".priority_plain.log")).read_text(encoding="utf8")
                require(text.count(reason) == len(actual), prefix + " wrong failure")
                require(not dispatch and not log.read_bytes(), prefix + " executed rejected body")
            else:
                n, throws = check(rows, sites, hashes[dll], dispatch, log, "facade", selected)
                require(n and throws == len(INPUTS), prefix + " missing post-failure recovery")
            print("PASS", prefix, len(actual), "rows", len(dispatch), "dispatches", flush=True)
    require(all(digest(path) == h for path, h in hashes.items()), "changed source image")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "fixture", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.fixture, args.out)
