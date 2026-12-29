"""Use private copies of the two images for negative signature and field provenance checks."""
import argparse
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from decimal_cases import CORE, INPUTS, digest, invoke
from migration import require
from predicate_bits import ORACLE
from scalar_cases import framework
from wrapped_predicates import INTEROP

BODIES = {
    "HalfFlags": bytes.fromhex("02 7B 3A050004 66 20 007C0000 5F 16 FE03 2A"),
    "NativeFlags": bytes.fromhex("02 7B D8130004 28 0B120006 2A"),
}
# The fixture TypeRefs are Half and NFloat, respectively.
SIGNATURES = {"HalfFlags": bytes.fromhex("05 00 01 02 11 1D"), "NativeFlags": bytes.fromhex("05 00 01 02 11 21")}


def check(hosts, runtime, work, out):
    out.mkdir(parents=True)
    fx, core = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    dll = work / "PredicateBits.dll"
    reference = work / "PredicateBits.out"
    require(digest(interop) == INTEROP and digest(core) == CORE and digest(reference) == ORACLE,
            "unexpected fixture or runtime")
    paths = [fx, core, interop, dll, reference, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {path: digest(path) for path in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    masks = reference.read_bytes()
    # Raw NativeFlags maps the first four Int32 inputs by their low UInt16, while
    # Int32.MaxValue uses a masked shift of 63, producing negative zero.
    indices = {"HalfFlags": [x & 0xFFFF for x in INPUTS],
               "NativeFlags": [0x10000 + i for i in (0, 1, 65535, 0, 32768)]}
    data = core.read_bytes()
    caller = dll.read_bytes()
    # BitConverter.HalfToUInt16Bits reaches the assembly-visible Half field
    # from a different declaring type. Never accept the NFloat field or an address.
    bits = bytes.fromhex("02 7B 3A050004 2A")
    require(data.count(bits) == 1, "ambiguous HalfToUInt16Bits body")
    selected = {"HalfFlags": [struct.unpack_from("<i", masks, 4 * index)[0] for index in indices["HalfFlags"]]}
    for label, replacement in (("foreign", bits[:2] + bytes.fromhex("D8130004") + bits[6:]),
                               ("address", bits[:1] + b"\x7c" + bits[2:])):
        with TemporaryDirectory(dir=out) as folder:
            dependency = Path(folder) / core.name
            dependency.write_bytes(data.replace(bits, replacement))
            result, routes, log = invoke(hosts, out, "payload-" + label, [interop, fx, dependency], dll, selected)
        require(set(result.values()) == {(-(1 << 31), 5)} and not routes and not log.read_bytes(),
                label + " invalid cross-type read")
        print("PASS payload", label, len(result), "rows", len(routes), "dispatches", flush=True)
    for method, other in (("HalfFlags", "NativeFlags"), ("NativeFlags", "HalfFlags")):
        body, foreign = BODIES[method], BODIES[other]
        sig = SIGNATURES[method]
        answers = [struct.unpack_from("<i", masks, 4 * index)[0] for index in indices[method]]
        require(data.count(body) == 1 and caller.count(sig) == 1, "ambiguous method or fixture signature")
        for label, new_body, new_signature in (
            ("owner", body[:2] + foreign[2:6] + body[6:], sig),
            ("address", body[:1] + b"\x7c" + body[2:], sig),
            ("parameter", body, SIGNATURES[other]),
            ("result", body, sig[:3] + b"\x08" + sig[4:]),
            ("restore", body, sig),
        ):
            phase = method + "-" + label
            with TemporaryDirectory(dir=out) as folder:
                dependency, fixture = core, dll
                if new_body != body:
                    dependency = Path(folder) / core.name
                    dependency.write_bytes(data.replace(body, new_body))
                if new_signature != sig:
                    fixture = Path(folder) / dll.name
                    fixture.write_bytes(caller.replace(sig, new_signature))
                result, routes, log = invoke(hosts, out, phase, [interop, fx, dependency], fixture, {method: answers})
            if label == "restore":
                require(result == {(method, x): (v, 0) for x, v in zip(INPUTS, answers, strict=True)},
                        phase + " wrong restored values")
                target = "System.Half" if method == "HalfFlags" else "System.Runtime.InteropServices.NFloat"
                calls = 11
                require(sum(r[0].startswith(target + "::Is") and r[2] == "20000" for r in routes) ==
                        calls * len(INPUTS) and log.stat().st_size, phase + " lost restored IL")
            else:
                require(set(result.values()) == {(-(1 << 31), 5)} and not routes and not log.read_bytes(),
                        phase + " malformed body reached dispatch")
            print("PASS", phase, len(result), "rows", len(routes), "dispatches", flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "modified input")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for key in ("hosts", "runtime", "work", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    check(**vars(parser.parse_args()))
