"""Batch 44. Replay the actual integer conversion graph and roll all 54,602 declarations.

Run at the checkout root with --input PRIOR --runtime FX --index PREVIOUS/declarations.csv
--before CAPTURE1 --after CAPTURE2 --before-hosts HOSTS1 --after-hosts HOSTS2 --out NEW.
--exercise selects the independent Y39-NY2 calibration. --verify DIR checks an archived
result, optionally without its large declaration table, not the original host behavior.
"""
from argparse import ArgumentParser
from contextlib import ExitStack
from pathlib import Path
import tempfile

from priority_joint import (INPUTS, INVENTORY, MANIFESTS, PAIRS, SITE_HASH, CORE_SHA, VB_SHA,
                            Image, Replay, check, check_capture, build_tables, digest, replay_into,
                            verify as verify_joint)
from integer_graph_ledger import project
from joint_report import uncompressed_digest
from priority_replay import TABLES


EXERCISE = "Y39-NY2"
FORMAL = "Y43-Y44"
EVIDENCE = "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a"
PREVIOUS = (
    "e7d5c58474e1bd4bec5ba81dd9ecc9fd72e8558150e03cdd7d877a29254c91e9",
    ("2f9765a4e51ee6072dc21d0b52465a57ff1260871713180955ab529fbbe9d5c4",
     "e249e2b30e5e0244b746f9fa5cc246662acdd2fe146984bd285223c977840eef",
     "faf00e4378e994ebb1ad75cea68ca3d8372b01da8864370665a4cb523c8635af",
     "f9697b4e10c5e4c3abbdd992187d52c39e3045bf189bb681052d2c34a7afc1e1"),
)
CURRENT = (
    "60a25ac69e6654430c170537a1810844d5a8cfcda9a9045623e545ee35ed536d",
    "fd8e911385e37903be29c1cc31f27c6064602fa8b9cf7d9459edfabdbd9edbcc",
    "57447eeb4cf4b14ba5a6eb02b1b61c509bf00326cfc77c3d54da400a7e7f821a",
    "e5dbb83b3f13b1761a4614a6dcbd9c1390babba64b9acd160f936b5f811bdacd",
)
PILOT = {
    "by-task.csv": "5c1d8ac5b4ed7dce1daa3a8effdc521f7b97d41b5dbed9ce9c7a901503135611",
    "changes.csv": "026facc7488c681c8c2dbcb2b34dbbdffe319befcdff35c3e6259833ef0730ca",
    "declarations.csv": "dcc54ed23d2b38047723ae119ad5c64b2af624512d8b9a5e4508601a8adeec96",
    "observed-calls.csv": "e3482f14b88ad00307154e225a59fdb24775d8047e6eba2e25a8df88e186c6e7",
    "joint/contents.sha256": MANIFESTS[EXERCISE],
}
SEALED = {
    "by-task.csv": "9e51bdef9b9f90bc7d56b30871641467051e05fe34138a630a6dcf307ed29596",
    "changes.csv": "026facc7488c681c8c2dbcb2b34dbbdffe319befcdff35c3e6259833ef0730ca",
    "declarations.csv": "4b4b44fa605ebb54eb5c4e0e7ecf1f31daad02d8c201fc991561a3d364bd8695",
    "observed-calls.csv": "e3482f14b88ad00307154e225a59fdb24775d8047e6eba2e25a8df88e186c6e7",
    "joint/contents.sha256": "a494ca89c3dfcac7e8b7ee8d0ecd89bacc5aa377b59ec685027370962711c0cc",
}
PROOF = ("observed-calls.csv", "joint/contents.sha256")
# These three payloads contain the physical frames, edges and native Type
# controls of this graph only. Locations in the full streams vary by pair.
COMMON = {
    "events.tsv.gz": "a0a426e0ecf1d1c842dfbd2e4d4ed9bcfd91d8126ee770503629a11b36bd77c9",
    "edges.csv.gz": "d2c3a8293f16405b3af6d7a95656a3de7e6fea9255e037c045d85e26feb491d1",
    "siblings.csv.gz": "86892211182cf9bae5fd5b3a4245fd0e49b00f1cb8badd7e049d895c6883107e",
}


def envelope(pair, pins):
    index, before, after = pins
    return {**INPUTS, "pair": pair, "index": index, "inventory": SITE_HASH,
            "before": list(before), "after": list(after)}


def manifest(hashes, group):
    return "".join(f"{hashes[name]}  {name}\n" for name in group).encode()


def pin(args, pair, pins):
    index, before, after = pins
    check(args.index.name == "declarations.csv" and digest(args.index) == index, "wrong predecessor")
    files = {name: digest(args.index.with_name(name)) for name in TABLES}
    check(args.index.with_name("outputs.sha256").read_bytes() == manifest(files, TABLES),
          "wrong predecessor manifest")
    check(digest(INVENTORY) == SITE_HASH and digest(INVENTORY.with_name("evidence.csv")) == EVIDENCE,
          "wrong Priority inventory")
    for name, expected in INPUTS.items():
        check(digest(args.input / name) == expected, "wrong Priority " + name)
    for folder, hosts, expected in ((args.before, args.before_hosts, before),
                                    (args.after, args.after_hosts, after)):
        check_capture(folder, expected[:2])
        check((digest(hosts / "priority_plain.exe"), digest(hosts / "bcl_audit_host.exe")) == expected[2:],
              "wrong host pair")
    return envelope(pair, pins)


def check_summary(summary, inputs):
    check(summary["inputs"] == inputs, "mixed capture or ledger")
    pilot = inputs["pair"] == EXERCISE
    counts = summary["records"]
    prior = 1479578 if pilot else 1482359
    check(counts == {"audit_rows": 2912342, "before_rows": prior, "after_rows": prior + 14540,
                     "added_rows": 14540, "added_roots": 320}, "unexpected stream dimensions")
    expected = {
        "added_definitions": 81, "added_entries": 36, "physical_sites": 50, "entry_qualified_sites": 59,
        "mixed_definitions": 2, "direct_signature_witnesses": 10362,
        "renumbered": 50 if pilot else 0, "delegate_invoke_dispatches": 910,
    }
    check(all(summary[name] == value for name, value in expected.items()), "unexpected route totals")
    check(summary["added"] == {"direct": 320, "nested": 6935, "return": 7195, "unwind": 60,
                               "throw": 30, "rethrow": 0, "legacy": 0, "service": 0},
          "invalid event totals")


def verify(folder, pair, pins, hashes):
    check(set(hashes) == set(TABLES + PROOF), "incomplete archive digests")
    for filename, group in (("outputs.sha256", TABLES), ("observations.sha256", PROOF)):
        check((folder / filename).read_bytes() == manifest(hashes, group), "wrong " + filename)
        for name in group:
            path = folder / name
            if name != "declarations.csv" or path.exists():
                check(digest(path) == hashes[name], "wrong " + name)
    report = folder / "joint"
    summary = verify_joint(report, hashes["joint/contents.sha256"])
    check_summary(summary, envelope(pair, pins))
    for name, expected in COMMON.items():
        check(uncompressed_digest(report / name) == expected, "wrong conversion graph " + name)


def replay(args, output, pair, pins):
    inputs = pin(args, pair, pins)
    with ExitStack() as cleanup:
        images = {}
        for path, stamp in ((args.input / "Priority.dll", INPUTS["Priority.dll"]),
                            (args.runtime / "System.Private.CoreLib.dll", CORE_SHA),
                            (args.runtime / "Microsoft.VisualBasic.Core.dll", VB_SHA)):
            image = Image(path, stamp)
            cleanup.callback(image.close)
            images[stamp] = image
        app = images[INPUTS["Priority.dll"]]
        report = output / "joint"
        report.mkdir()
        data = Replay(app, images)
        replay_into(report, data, args.before, args.after)
        build_tables(report, data, inputs, args.index, INVENTORY, args.before, args.after)
        check_summary(verify_joint(report), inputs)
        totals = project(args, app, images, INVENTORY, report, output)
    check(pin(args, pair, pins) == inputs, "input changed")
    hashes = {name: digest(output / name) for name in TABLES + PROOF}
    (output / "outputs.sha256").write_bytes(manifest(hashes, TABLES))
    (output / "observations.sha256").write_bytes(manifest(hashes, PROOF))
    print("TOTAL", *list(totals.values())[1:], flush=True)
    return hashes


def produce(args, pair, pins, hashes):
    check(not args.out.exists(), "use a fresh output path")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        output = Path(tmp) / "result"
        output.mkdir()
        check(replay(args, output, pair, pins) == hashes, "wrong replay digests")
        verify(output, pair, pins, hashes)
        output.rename(args.out)


def main():
    parser = ArgumentParser(description=__doc__)
    fields = ("input", "runtime", "index", "before", "after", "before-hosts", "after-hosts", "out")
    for name in (*fields, "verify"):
        parser.add_argument("--" + name, type=Path)
    parser.add_argument("--exercise", action="store_true")
    args = parser.parse_args()
    pair, pins, hashes = ((EXERCISE, PAIRS[EXERCISE], PILOT) if args.exercise else
                          (FORMAL, (*PREVIOUS, CURRENT), SEALED))
    check(pins[-1] and hashes, "unsealed batch")
    present = [getattr(args, name.replace("-", "_")) is not None for name in fields]
    if args.verify:
        if any(present):
            parser.error("choose complete replay or --verify")
        verify(args.verify, pair, pins, hashes)
        print("PASS compact", pair)
    else:
        if not all(present):
            parser.error("all inputs, both hosts, both captures and a fresh output directory are required")
        produce(args, pair, pins, hashes)
        print("PASS full", pair, "320 roots, 6935 nested, 125 unchanged creators, 10362 Type controls")
    print("declarations.csv", hashes["declarations.csv"])


if __name__ == "__main__":
    try:
        main()
    except (OSError, EOFError, ValueError, IndexError, KeyError) as error:
        raise SystemExit(str(error))
