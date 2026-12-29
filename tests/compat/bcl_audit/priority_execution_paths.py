"""Audit NY4 -> NY5 Priority execution and compare the corrected hosts, without updating a ledger.

From the checkout root with Python 3.11+:
python -B tests/compat/bcl_audit/priority_execution_paths.py --verify ARCHIVE
For a full replay replace --verify ARCHIVE with --input PRIOR --runtime FX
--index Y45/declarations.csv --previous NY3_NY4_ARCHIVE --before CAPTURE4
--before-hosts HOSTS4 --after CAPTURE5 --after-hosts HOSTS5 --revision CAPTURE5R
--revision-hosts HOSTS5R --out FRESH. The previous archive is the output of
priority_interpolation.py. No host or assembly is executed. Compact verification
checks the pinned projection and added events, not the absent historical streams.
"""
from argparse import ArgumentParser
from collections import Counter
from contextlib import ExitStack
from hashlib import sha256
from pathlib import Path
import tempfile

from priority_joint import (CORE_SHA, INPUTS, INVENTORY, VB_SHA, Image, Replay, build_tables, check,
                            check_capture, digest, replay_into, verify as verify_joint)
from priority_integer_graph import envelope, manifest, pin
from priority_signed import RESULT
from priority_interpolation import HISTORY, NY4, OUTPUTS, PROOF as PREVIOUS, migration, verify as previous
from priority_path_controls import witnesses
from priority_path_report import COLUMNS, VIRTUAL, controls, definitions, report, subtrees
from priority_virtual_calls import policy, verified_sites
from joint_report import records, uncompressed_digest, write_table


PAIR = "NY4-NY5"
NY5 = (
    "fcf1508f41fcd675b1b65037dfbd9c0cfb540d7cce847446a5e6f36ff35e7543",
    "c748663eed23519217899e9712a79d2cdc20794c04d3445c3b4715c521374767",
    "2425a5855a82d4aa45397094336fbf553afc97354c489023f9c1e4e493826a70",
    "c190e44c0ea836ba6d7f9a32e2c0898f47d208851ad12130b4eea4818a325ede",
)
PINS = OUTPUTS["declarations.csv"], NY4, NY5
REVISION = {
    "NY5r/priority_plain.exe": "320b826a20cfa1a3c4c42735c4da5ba503a66ffef9e8e91c5b1e5cebb09512d2",
    "NY5r/bcl_audit_host.exe": "cbc631c95de743158d072eacaed36915bcf82a44127b22a46fd9ce110c5c7f5b",
    "NY5r/audit.tsv": NY5[0],
    "NY5r/managed.tsv": NY5[1],
    **{build + "/" + program + suffix: value
       for build in ("NY4", "NY5", "NY5r") for program in ("plain", "audit")
       for suffix, value in ((".log", RESULT), (".err", sha256(b"").hexdigest()))},
    "System.Runtime.dll": HISTORY["System.Runtime.dll"],
    **{"NY3-NY4/" + name: stamp for name, stamp in PREVIOUS.items()},
}
PROOF = {
    "joint/contents.sha256": "847c8c52291a853ff6d4fca950742c648829a72a63c5b5914db8bfdaf31ea6af",
    "controls.csv.gz": "4ca58c53fa35885077a16b8f7aaf837059aca079dae83ceb21861f0e64eb0878",
    "sources.csv": "a60c11dbf5eb188670dd24abb388485979e9d248e1ed06fbc3a1aeb09c4e9b44",
    "subtrees.csv.gz": "76ad92567701bb2bdb46ed87e60c54dd6b6da5b0b08cd072eb17ae3c6972d9d9",
    "virtual.csv": "c324fe9caf5d3e7c203ceb27ad8c222ebb8a968a3eb40ec663c01d76fce10ada",
}


def prerequisite(args):
    migration.verify(args.index.parent, OUTPUTS)
    previous(args.previous)
    check(digest(args.runtime / "System.Runtime.dll") == REVISION["System.Runtime.dll"], "wrong System.Runtime")
    check_capture(args.revision, NY5[:2])
    for name in ("priority_plain.exe", "bcl_audit_host.exe"):
        check(digest(args.revision_hosts / name) == REVISION["NY5r/" + name], "wrong corrected hosts")
    return pin(args, PAIR, PINS)


def verify(folder):
    check((folder / "predecessor-and-revision.sha256").read_bytes() == manifest(REVISION, REVISION),
          "wrong predecessor or corrected pair")
    check((folder / "observations.sha256").read_bytes() == manifest(PROOF, PROOF), "wrong observation manifest")
    for name, stamp in PROOF.items():
        check(uncompressed_digest(folder / name) == stamp, "wrong evidence " + name)
    rules = policy({row["target"]: row["name"] for row in records(folder / "virtual.csv")})
    summary = verify_joint(folder / "joint", PROOF["joint/contents.sha256"], **rules)
    check(summary["inputs"] == envelope(PAIR, PINS), "wrong capture or index")
    check(summary["records"] == {"added_roots": 85, "added_rows": 11508, "after_rows": 1509972,
          "audit_rows": 2912342, "before_rows": 1498464}, "wrong stream dimensions")
    check(summary["added"] == {"direct": 85, "nested": 5164, "return": 5234, "service": 1010,
          "throw": 0, "rethrow": 0, "unwind": 15, "legacy": 0}, "wrong added event counts")
    check(summary["added_definitions"] == 127 and summary["added_entries"] == 7 and
          summary["physical_sites"] == summary["entry_qualified_sites"] == 16 and
          summary["delegate_invoke_dispatches"] == 910 and summary["renumbered"] == 0,
          "wrong MethodDef, site or dispatch count")
    check(summary["mixed_definitions"] == 11 and summary["direct_signature_witnesses"] == 12578,
          "wrong non-generic direct witnesses")
    actual = [tuple(r[k] for k in COLUMNS) for r in records(folder / "subtrees.csv.gz")]
    check(actual == [tuple(map(str, r)) for r in subtrees(folder, rules)], "changed subtree attribution")
    raw = definitions(folder)
    controls(folder, raw)
    check(Counter("SERVICE" if int(r["added_service"]) else "IL" for r in raw.values())
          == {"IL": 127, "SERVICE": 29}, "wrong service classification")
    return summary


def replay(args, folder):
    inputs = prerequisite(args)
    joint = folder / "joint"
    joint.mkdir()
    with ExitStack() as stack:
        images = {}
        for path, expected in ((args.input / "Priority.dll", INPUTS["Priority.dll"]),
                               (args.runtime / "System.Private.CoreLib.dll", CORE_SHA),
                               (args.runtime / "Microsoft.VisualBasic.Core.dll", VB_SHA)):
            image = Image(path, expected)
            stack.callback(image.close)
            images[expected] = image
        app, core = images[INPUTS["Priority.dll"]], images[CORE_SHA]
        sites = verified_sites(core)
        write_table(folder, "virtual.csv", VIRTUAL, sites)
        rules = policy({row[5]: row[6] for row in sites})
        result = Replay(app, images, **rules)
        replay_into(joint, result, args.before, args.after)
        build_tables(joint, result, inputs, args.index, INVENTORY, args.before, args.after)
        declarations, skipped = witnesses(args, app, core, folder)
        report(folder, core, declarations, skipped, rules)
    check(prerequisite(args) == inputs, "changed inputs during replay")
    (folder / "predecessor-and-revision.sha256").write_bytes(manifest(REVISION, REVISION))
    (folder / "observations.sha256").write_bytes(manifest(PROOF, PROOF))
    return verify(folder)


def main():
    parser = ArgumentParser(description=__doc__)
    fields = ("input", "runtime", "index", "previous", "before", "before-hosts",
              "after", "after-hosts", "revision", "revision-hosts", "out")
    for key in (*fields, "verify"):
        parser.add_argument("--" + key, type=Path)
    args = parser.parse_args()
    flags = [getattr(args, key.replace("-", "_")) is not None for key in fields]
    if args.verify:
        if any(flags):
            parser.error("choose complete replay or compact verification")
        result = verify(args.verify)
    else:
        if not all(flags):
            parser.error("all inputs and a fresh output directory are required")
        check(not args.out.exists(), "refuse to overwrite output")
        args.out.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=args.out.parent) as work:
            folder = Path(work) / "projection"
            folder.mkdir()
            result = replay(args, folder)
            folder.rename(args.out)
    print("PASS", PAIR, "compact" if args.verify else "complete replay", "roots", result["added"]["direct"],
          "nested", result["added"]["nested"], "services", result["added"]["service"],
          "observed IL MethodDefs", result["added_definitions"], "NY5r same streams")


if __name__ == "__main__":
    try:
        main()
    except (OSError, EOFError, ValueError, KeyError, IndexError) as error:
        raise SystemExit(str(error))
