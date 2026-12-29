"""Exercise Decimal instance recovery with a C11 host and separate audited calls.

Link decimal_receiver_recovery.c with the same novaclr.lib as both priority
hosts. Use --hosts HOSTS --runtime FX --recovery EXE --out NEW. An optional
--capture DIR reuses the reviewed SDK 10.0.403 decimal_receiver.py fixture.
"""
import argparse
import json
from pathlib import Path
import subprocess

from decimal_cases import IMAGES, digest
from decimal_compare import metadata, operands
from decimal_receiver import OPS, prepare
from decimal_relations import check_phase, inputs
from decimal_scale import table
from migration import ROOT, require
import scale_proof as proof


def reuse(folder, out):
    # Only the independent oracle, sites and raw PE data are reused. Run both
    # NovaCLR hosts on the original DLLs again; never replay a prior verdict.
    caller = folder / "caller/bin/Release/net10.0/DecimalReceiver.dll"
    bridge = folder / "bridge/bin/Release/net10.0/ReceiverBridge.dll"
    require(digest(caller) == "1b9f586c471329a57700098f7251d9345c4e0382e735a36efeb4c7399fd3b57d",
            "unexpected receiver caller")
    require(digest(bridge) == "9ecdb51046d1dcf79e449aed8b82843b0c32610c68fef19757941d78f8cde90e",
            "unexpected receiver bridge")
    for file, expected in (
        ("oracle.tsv", "1c02501d73a005e749d60e7f4033a4851b15ba7b0c1bba6b14527385e624204c"),
        ("sites.tsv", "52ac0e4cf4c921cc2c9368e8668286adf90dd8eb2da5d8e872200a8c9bfa0b7d"),
        ("metadata.jsonl", "bd58d03a292f53983831f602a624919326dd68e83151df0d16991fce5d458d97"),
    ):
        (out / file).write_bytes((folder / file).read_bytes())
        require(digest(out / file) == expected, file + " drift")
    raw = (out / "metadata.jsonl").read_bytes()
    core = {r["token"]: r for r in map(json.loads, raw.splitlines()) if r["kind"] == "core"}
    groups = {n[4:]: pairs for n, (_, pairs) in operands().items() if n.startswith("Less")}
    cases = {prefix + op + label: (op, pairs) for op in OPS for label, pairs in groups.items()
             for prefix in ("Direct", "Foreign")}
    return caller, bridge, cases, {"core": core}


def verify(hosts, runtime, recovery, out, capture):
    require(not out.is_relative_to(runtime), "do not write to runtime")
    require(all(digest(runtime / name) == h for name, h in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    if capture:
        caller, bridge, cases, meta = reuse(capture, out)
    else:
        caller, bridge, cases = prepare(out)
        meta = metadata(out, caller, runtime / "System.Private.CoreLib.dll")
    sites, rows = inputs(out, cases, OPS)
    files = [Path(__file__), recovery, caller, bridge, out / "metadata.jsonl", out / "oracle.tsv",
             out / "sites.tsv", *(runtime / name for name in IMAGES)]
    hashes = {p: digest(p) for p in files}
    (out / "recovery.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")

    summary = check_phase(out, hosts, runtime, "removed", caller, bridge, cases, sites, rows,
                          meta, OPS, "IL_0003", Path(__file__))
    table(out / "relations.tsv", "phase label route rows_per_host managed_events", summary)

    records = []
    for prefix in ("Direct", "Foreign"):
        for name, (op, _) in cases.items():
            if not name.startswith(prefix):
                continue
            valid = (-1, 0, 1) if op == "CompareTo" else (0, 1)
            require(all(x in valid for x in rows[name]), "unexpected result " + name)
            digits = "".join("-" if x == -1 else str(x) for x in rows[name])
            records.extend((name, *sites[name][:2], digits))
    proc = subprocess.run([recovery, caller, *(runtime / name for name in IMAGES), bridge, *records],
                          cwd=out, capture_output=True, timeout=480)
    (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
    # 9 successful and 14 rejected groups of 60 methods; five single calls
    # and a five-row in-place batch per method, plus two context transitions.
    expected = b"PASS receiver accepted_calls=3240 rejected_calls=5040 stale_handles=240"
    require(proc.returncode == 0 and proc.stdout.splitlines()[-1:] == [expected],
            "receiver recovery failed, see recovery.log")
    require(all(digest(path) == sha for path, sha in hashes.items()), "inputs changed")
    print(expected.decode("ascii"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "recovery", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--capture", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.recovery.resolve(), args.out.resolve(),
           args.capture.resolve() if args.capture else None)
