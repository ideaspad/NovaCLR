"""Use the integer_bits_cases.py fixture to check owner and dependency identity.

python -B tests/compat/bcl_audit/integer_bits_identity.py --hosts REMOVED --runtime FX
    --fixture CASES --out NEW
Only NovaCLR receives the modified caller copies.
"""
import argparse
from pathlib import Path

from integer_bits_cases import TARGETS, check_group, declaration
from decimal_cases import digest
from migration import require
from scalar_cases import framework


def run(hosts, runtime, fixture, out):
    out.mkdir(parents=True)
    fx = framework(runtime)
    caller = fixture / "caller/bin/Release/net10.0/IntegerBits.dll"
    source = caller.read_bytes()
    oracle = fixture / "oracle.tsv"
    metadata = fixture / "sites.tsv"
    pins = {Path(p).resolve(): h for h, p in
            (line.split("  ", 1) for line in (fixture / "inputs.sha256").read_text("utf8").splitlines())}
    files = [caller, oracle, metadata, *fx]
    require(all(digest(p) == pins[p.resolve()] for p in files), "fixture drift")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata.read_text().splitlines())}
    rows = {name: list(map(int, values)) for _, name, *values in
            (line.split("\t") for line in oracle.read_text().splitlines())}
    specs = {prefix + "RawLow": (*declaration(prefix, spec), False) for prefix, spec in TARGETS.items()}
    require(len(specs) == 21 and all(tuple(sites[n][3:6]) == spec[:3] for n, spec in specs.items()),
            "wrong original definition")
    # The CLI string heap shares suffixes. UIntPtr -> UInt128 also retargets
    # the embedded IntPtr name. No width, signature or IL offset changes.
    native = [key for key, (owner, *_) in TARGETS.items() if owner.endswith("Ptr") and not key.startswith("Bits")]
    require(len(native) == 12 and source.count(b"IntPtr\x00") == 1, "unexpected native heap layout")
    report = ["phase\tcase\troute\tmatched\trejected5\tmanaged_events"]
    for label, before, after, keys in (
            ("wrong-native-owner", b"UIntPtr", b"UInt128", native),
            ("wrong-width", b"UInt32", b"UInt64", ["UInt32"]),
            ("wrong-namespace", b"System.Numerics", b"System.Numerixs", ["Bits64", "BitsNative"]),
            ("wrong-assembly", b"System.Runtime", b"System.RunXime", TARGETS),
            ("restored", None, None, TARGETS)):
        route = "managed" if before is None else "reject"
        image = caller
        if before is not None:
            a, b = (b"\x00" + word + b"\x00" for word in (before, after))
            require(len(a) == len(b) and source.count(a) == 1, "unexpected string layout " + label)
            image = out / label / caller.name
            image.parent.mkdir()
            image.write_bytes(source.replace(a, b))
        selected = {key + "RawLow": rows[key + "RawLow"] for key in keys}
        report.append(check_group(hosts, out, image, sites, specs, selected, label, fx, route))
    require(all(digest(p) == pins[p.resolve()] for p in files), "fixture changed during execution")
    (out / "summary.tsv").write_text("\n".join(report) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "fixture", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    args = parser.parse_args()
    run(args.hosts.resolve(), args.runtime.resolve(), args.fixture.resolve(), args.out.resolve())
