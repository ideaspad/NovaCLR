"""Reject malformed ClampNative calls and prove that the selected CoreLib IL drives the value."""
from pathlib import Path
import argparse
import struct
import tempfile

from decimal_cases import CORE, INPUTS, digest, invoke
from migration import require
from scalar_cases import framework


FIXTURE = "f1acf1a69b4be9ca66d15b5bdf6248fa737e28607bc26a04a4e6e5e1bbc91f62"
ORACLE = "855af129318a9c5335a0af3781f6ce78b6e3676b4f9d0132bd6d72a0a5a9a7bb"
BODIES = {
    "SingleRange": bytes.fromhex("03 04 36 07 03 04 28 7F01002B 02 03 28 131E0006 04 28 161E0006 2A"),
    "DoubleRangeHi": bytes.fromhex("03 04 36 07 03 04 28 7901002B 02 03 28 8B120006 04 28 8E120006 2A"),
}
SIGS = {"SingleRange": bytes.fromhex("0600030C0C0C0C"), "DoubleRangeHi": bytes.fromhex("0600030D0D0D0D")}


def exercise(hosts, runtime, work, out):
    out.mkdir(parents=True)
    facade, core = framework(runtime)
    dll, oracle = work/"ClampNativeCases.dll", work/"ClampNativeCases.out"
    require((digest(core), digest(dll), digest(oracle)) == (CORE, FIXTURE, ORACLE), "wrong fixture or runtime")
    used = (dll, oracle, facade, core, hosts/"priority_plain.exe", hosts/"bcl_audit_host.exe")
    stamps = {path: digest(path) for path in used}
    (out/"inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in stamps.items()), encoding="utf8")
    answers = {name: list(map(int, row)) for _, name, *row in
               (x.split("\t") for x in oracle.read_text(encoding="utf8").splitlines())}
    caller, implementation = dll.read_bytes(), core.read_bytes()
    for name, other in (("SingleRange", "DoubleRangeHi"), ("DoubleRangeHi", "SingleRange")):
        bits, sig = BODIES[name], SIGS[name]
        require(implementation.count(bits) == caller.count(sig) == 1, "ambiguous IL or signature")
        # Min(min(x, -1/8), 1/4) keeps x when x is below -1/8. All five
        # selected minima are exact in both IEEE formats. Swapping the two
        # calls instead yields max(min(x, -1/8), 1/4), always 1/4.
        fmt, offset = ("<f", 0) if name == "SingleRange" else ("<d", 4)
        alternate = [struct.unpack_from("<i", struct.pack(fmt, min(x, -0.125)), offset)[0] for x in INPUTS]
        programs = (
            ("parameter", bits, sig[:4]+b"\x08"+sig[5:]),
            ("result", bits, sig[:3]+b"\x08"+sig[4:]),
            ("foreign", bits[:14]+BODIES[other][14:18]+bits[18:], sig),
            ("substitute", bits[:14]+bits[20:24]+bits[18:], sig),
            ("swap", bits[:14]+bits[20:24]+bits[18:20]+bits[14:18]+bits[24:], sig),
            ("restore", bits, sig),
        )
        for label, body, signature in programs:
            phase = name+"-"+label
            with tempfile.TemporaryDirectory(dir=out) as directory:
                target, image = core, dll
                if body != bits:
                    target = Path(directory)/core.name
                    target.write_bytes(implementation.replace(bits, body))
                if signature != sig:
                    image = Path(directory)/dll.name
                    image.write_bytes(caller.replace(sig, signature))
                expected = {"substitute": alternate, "swap": [answers[name][1]]*5}.get(label, answers[name])
                actual, dispatch, log = invoke(hosts, out, phase, [facade, target], image, {name:expected})
            if label in ("restore", "substitute", "swap"):
                require(actual == {(name, x):(v, 0) for x, v in zip(INPUTS, expected, strict=True)},
                        "IL result mismatch " + phase)
                rows = [line.split("\t") for line in log.read_text(encoding="ascii").splitlines()]
                methods = [owner for *_, owner, event in rows
                           if event == "enter" and owner.endswith(("::MinNative", "::MaxNative"))]
                owner = "System." + ("Single" if name == "SingleRange" else "Double")
                pair = [owner+("::MaxNative" if label == "restore" else "::MinNative"),
                        owner+("::MaxNative" if label == "swap" else "::MinNative")]
                require(methods == pair*5 and len(dispatch) > 0, "wrong changed helper order")
            else:
                # A correctly resolved MaxNative with the other width is invalid
                # stack IL. A bad external signature is rejected by the binder.
                wrong_type = label == "foreign"
                code = 3 if wrong_type else 5
                reason = "IL_000D: operand type mismatch" if wrong_type else "unbound external method"
                report = (out/(phase+".priority_plain.log")).read_text(encoding="utf8")
                require(set(actual.values()) == {(-2147483648, code)} and not dispatch and not log.read_bytes()
                        and report.count(reason) == 5,
                        "malformed call not rejected " + phase)
            print("PASS", phase, len(actual), "rows", len(dispatch), "dispatches", flush=True)
    require(all(digest(k) == v for k, v in stamps.items()), "changed original image")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "work", "out"):
        parser.add_argument("--"+arg, type=Path, required=True)
    exercise(**vars(parser.parse_args()))
