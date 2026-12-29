"""Verify the Y45 -> NY3 prerequisite and the NY3 -> NY4 interpolation observations.

Run from the checkout root using Python 3.11+ and the .NET 10.0.14 win-x64 images.
python -B tests/compat/bcl_audit/priority_interpolation.py --verify ARCHIVE
For full replay replace --verify ARCHIVE with --input PRIOR --runtime FX
--index Y45/declarations.csv --predecessor CAPTURE45 --predecessor-hosts HOSTS45
--before CAPTURE3 --before-hosts HOSTS3 --after CAPTURE4 --after-hosts HOSTS4 --out NEW.
Each capture and both original executables must match. Only a compact verification can
run without them. Exit 0 means the selected checks passed. No declaration is changed.
"""
from argparse import ArgumentParser
from collections import Counter
from contextlib import ExitStack
from pathlib import Path
import tempfile

from priority_joint import (CORE_SHA, INPUTS, INVENTORY, VB_SHA, Image, Replay, build_tables, check,
                            check_capture, digest, replay_into, verify as verify_joint)
from priority_integer_graph import envelope, manifest, pin
from priority_decimal_create import OUTPUTS, migration
from interpolation_routes import collect
from interpolation_observations import attribute, reconcile
from joint_report import records, uncompressed_digest


PAIR = "NY3-NY4"
NY3 = (
    "3baab14f469d91a85a2766dd22ae4a7145601b7448be65208d164c9596911cd8",
    "a5c74222e654ecf4cad315cedc56691a8858022afe5ddaa3cda684972ed12b8c",
    "be38620d75899fada89b42dc90ae078e246a1bb25c31f32b5c13875bdb796b74",
    "ea61baa36c05d4753139438b49ddc8587767edfce0b8d36cbdf73ba34d283669",
)
NY4 = (
    "7f711598eed1ba84c271f62f788bb5c1b721555ef2908080ba368e6eef85478f",
    "0ccaa6baa4673ec501c23238c22018359db0e8974d9c46e795944e414d4f153b",
    "4c6012a443c625ff6e16cee72e7071720e5ea0fe803408c37dc562ad97ac9bb4",
    "02fdd970925bc243b33c86b49da76caaec6e482ea4efcced40c4c7258ea9e89e",
)
PINS = OUTPUTS["declarations.csv"], NY3, NY4
HISTORY = {
    "Y45/audit.tsv": "c859586d413fff3a6be5a5fb64db080233413ab40e770fbde6218203d467c17f",
    "Y45/managed.tsv": NY3[1],
    "Y45/priority_plain.exe": "647f23c51fb91a341a7180757b7e7bf108d4ea62f61cbcf50b72434a27c539a5",
    "Y45/bcl_audit_host.exe": "6fd4774ef24ed650418afbc2018d30e2e5ee2230ec8e472bce7d9ec708c0da8f",
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    **{"Y45/" + key: value for key, value in OUTPUTS.items()},
}
# Digests are calculated over the uncompressed bytes of tables.
PROOF = {
    "joint/contents.sha256": "7ea3b404f216ea044825e86299d561ffdd38430b15589ab40f48c823608b0ccc",
    "observer-diff.csv": "a4fe5b6d66ce1c04093dc2d555c56958b11dc1a60d3cf263981b7d8a61f6759c",
    "calls.csv.gz": "ea80cfa8296af829c083344569df0e817e833bec0ec3b7a53069aa84d93d85e8",
    "attribution.csv": "1e92f27137abf6dce6e06a3bb7bcda505c0f98f23f18eed620e09d999a0cc4e6",
}


def prerequisite(args):
    migration.verify(args.index.parent, OUTPUTS)
    check_capture(args.predecessor, (HISTORY["Y45/audit.tsv"], HISTORY["Y45/managed.tsv"]))
    for name in ("priority_plain.exe", "bcl_audit_host.exe"):
        check(digest(args.predecessor_hosts / name) == HISTORY["Y45/" + name], "wrong Y45 host")
    check(digest(args.runtime / "System.Runtime.dll") == HISTORY["System.Runtime.dll"], "wrong System.Runtime")
    return pin(args, PAIR, PINS)


def verify(folder):
    check((folder / "predecessor.sha256").read_bytes() == manifest(HISTORY, HISTORY), "wrong Y45 inputs")
    check((folder / "observations.sha256").read_bytes() == manifest(PROOF, PROOF), "wrong observation manifest")
    for name, stamp in PROOF.items():
        check(uncompressed_digest(folder / name) == stamp, "wrong evidence " + name)
    joint = folder / "joint"
    summary = verify_joint(joint, PROOF["joint/contents.sha256"])
    check(summary["inputs"] == envelope(PAIR, PINS), "mixed capture or index")
    check(summary["records"] == {"added_roots": 55, "added_rows": 805, "after_rows": 1498464,
          "audit_rows": 2912342, "before_rows": 1497659}, "wrong stream dimensions")
    check(summary["added"] == {"direct": 55, "nested": 300, "return": 355, "service": 95, "throw": 0,
          "rethrow": 0, "unwind": 0, "legacy": 0}, "unexpected tree totals")
    check(summary["delegate_invoke_dispatches"] == 910 and summary["renumbered"] == 0,
          "unexpected callback or native dispatch change")
    observers = Counter(x["handler"] for x in records(folder / "observer-diff.csv"))
    check(observers == {"100DC": 30, "100BA": 20}, "wrong pre-existing dispatch split")
    reconcile(records(folder / "calls.csv.gz"), records(joint / "roots.csv.gz"))
    roles = Counter(x["observed"] for x in records(folder / "attribution.csv"))
    check(roles == {"RETAINED_NATIVE": 43, "CONSTRAINED_NATIVE": 1, "ADDED_IL": 5,
          "RETAINED_AND_ADDED_IL": 3, "MIXED": 1, "SERVICE": 2}, "wrong method roles")


def replay(args, folder):
    envelope_data = prerequisite(args)
    joint = folder / "joint"
    joint.mkdir()
    with ExitStack() as cleanup:
        images = {}
        for path, expected in ((args.input / "Priority.dll", INPUTS["Priority.dll"]),
                               (args.runtime / "System.Private.CoreLib.dll", CORE_SHA),
                               (args.runtime / "Microsoft.VisualBasic.Core.dll", VB_SHA)):
            image = Image(path, expected)
            cleanup.callback(image.close)
            images[expected] = image
        app = images[INPUTS["Priority.dll"]]
        declarations = collect(args, app, folder)
        check(uncompressed_digest(folder / "observer-diff.csv") == PROOF["observer-diff.csv"],
              "wrong Y45 to NY3 predecessor")
        replayed = Replay(app, images)
        replay_into(joint, replayed, args.before, args.after)
        build_tables(joint, replayed, envelope_data, args.index, INVENTORY, args.before, args.after)
        attribute(folder, images[CORE_SHA], declarations)
    check(prerequisite(args) == envelope_data, "input changed during replay")
    (folder / "predecessor.sha256").write_bytes(manifest(HISTORY, HISTORY))
    (folder / "observations.sha256").write_bytes(manifest(PROOF, PROOF))
    verify(folder)


def main():
    parser = ArgumentParser(description=__doc__)
    fields = ("input", "runtime", "index", "predecessor", "predecessor-hosts", "before",
              "before-hosts", "after", "after-hosts", "out")
    for key in (*fields, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    flags = [getattr(args, key.replace("-", "_")) is not None for key in fields]
    if args.verify:
        if any(flags):
            parser.error("choose complete replay or --verify")
        verify(args.verify)
    else:
        if not all(flags):
            parser.error("all three captures, host pairs, input, index, runtime and output are required")
        check(not args.out.exists(), "use a fresh output")
        args.out.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=args.out.parent) as work:
            folder = Path(work) / "observations"
            folder.mkdir()
            replay(args, folder)
            folder.rename(args.out)
    print("PASS", "compact" if args.verify else "full", "Y45 -> NY3 -> NY4")
    print("55 roots, 300 nested, 95 services, 1084 retained interpolation dispatches, 1117 Span controls")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, EOFError, KeyError, IndexError) as exc:
        raise SystemExit(str(exc))
