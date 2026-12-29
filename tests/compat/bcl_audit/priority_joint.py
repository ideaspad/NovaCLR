"""Audit added Priority IL calls in two frozen joint builds, without rewriting a batch ledger.

From the checkout root, Python 3.11+:
python -B tests/compat/bcl_audit/priority_joint.py --pair Y39-NY2 --index OLD/declarations.csv
    --input PRIOR --runtime FX --before CAPTURE39 --after CAPTURE2 --before-hosts HOSTS39
    --after-hosts HOSTS2 --out FRESH
python -B tests/compat/bcl_audit/priority_joint.py --pair Y39-NY2 --verify FRESH

PRIOR contains Priority.dll, cases.tsv and trace.tsv. FX contains the actual .NET
10.0.14 win-x64 implementation images. Each capture contains plain/audit logs and
errors plus audit.tsv and managed.tsv. Each HOSTS folder contains both original
executables. No host is run. Compact verification does not re-read the raw streams.
"""
from argparse import ArgumentParser
from contextlib import ExitStack
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
sys.path.insert(0, str(Path.cwd() / "tests/compat/bcl_audit"))

from joint_pe import Image, check
from joint_report import build_tables, replay_into, verify
from joint_stream import Replay
from observed_targets_metadata import CORE_SHA, VB_SHA
from priority_extrema import check_capture
from priority_replay import SITE_HASH
from priority_signed import INPUTS, digest


# Use all four stream digests with their exact host binaries and the old index.
# This table selects observations, never a MethodDef, expected migration or route.
PAIRS = {
    "Y35-NY1": (
        "796fbf4d17f3e884a41f47b92b368dd33e56899384f7664bfe3f0f923adf3906",
        ("ccc2b1e5e00a054a04d1951690cf5c9f6f27f076330b1aec6f05bb6f70c75afa",
         "d38f9f692b489c38209030158d5e8bda7eedc92028160bd41090456b93ae38a0",
         "c7c8bc084b8dedb595b227944293acd056e8ac8c855ecc0de01872e4181d387e",
         "77341fc450a76aa01a66af55bb8b5f92eb96009b0910c376e77a0e35f6a1fc9f"),
        ("971020846af90dc0d3f9828d8331247a82c9cfc3281b0d4ece87c6fd83750372",
         "2066c8f3ad898c68651a3dc5619e55f0c9554cd0cfc4ea338b34c3b52b7d42fc",
         "90d9d3fb13515e1682d0213b1be3d3bd6b0e0321af331cb99d1d611ab4437536",
         "5261375b0a700902197d85cdc5e48aa3274c6140d29f449eaec631ea61e34a45")),
    "Y39-NY2": (
        "486198191742cbb02cdc0d3ac95656591ed22883d5c09c6ab8dd7cac958bb112",
        ("28d0c4b472fd5977d3461d6b98f3cff684ead4845fb61a59b9722c67320e9d14",
         "fe3960afcf5256c8f966fb582fd1fdaef871fb80f8ece4940891ff3a5a82c1f4",
         "bc9401dcf6213bb78bb5a76faa7a84a45be60ef42da13176ab3ad57234bd715b",
         "eff4058adeeb263521473655493aeaafbc06a1cdcbbaf548ab2dd1e3f885b18e"),
        ("6d21cc10f053df83a93064e6e9fa197034c0efb285efa6cb199cb6494c1e6ebc",
         "2c268521f5399f501c8fa01a37ccb6edb202daf36788d5807b036f657da05657",
         "4fac9f231a0af8753b886866209d9f89f59924a49e12eb968864e12e8f5999cd",
         "ee2bfe11709c80b81cfa0694c85f54a81e974d2758ffea6e669b050daabc8203")),
}
MANIFESTS = {
    "Y35-NY1": "beb80dfb940049fdcca8eb1ea2ac16b2093eefe35a72b12d8d824f99836fa480",
    "Y39-NY2": "6da670711652b0fe2eb4ece6c78e89715d37f02881db2d88eeeea42f4a67a7fe",
}
INVENTORY = Path("tests/compat/coverage/priority-sites.csv")


def pinned(args):
    index, old, new = PAIRS[args.pair]
    check(digest(args.index) == index, "wrong prior declaration ledger for pair")
    check(digest(INVENTORY) == SITE_HASH, "wrong Priority site inventory")
    for file, stamp in INPUTS.items():
        check(digest(args.input / file) == stamp, "wrong Priority input " + file)
    for folder, hosts, expected in (
            (args.before, args.before_hosts, old), (args.after, args.after_hosts, new)):
        check_capture(folder, expected[:2])
        check((digest(hosts / "priority_plain.exe"), digest(hosts / "bcl_audit_host.exe")) == expected[2:],
              "mismatched Priority host pair")
    return {**INPUTS, "pair": args.pair, "index": index, "inventory": SITE_HASH,
            "before": old, "after": new}


def produce(args):
    check(not args.out.exists(), "refuse to overwrite an existing output")
    inputs = pinned(args)
    args.out.parent.mkdir(exist_ok=True, parents=True)
    with ExitStack() as cleanup, tempfile.TemporaryDirectory(dir=args.out.parent) as work:
        images = {}
        for path, stamp in ((args.input / "Priority.dll", INPUTS["Priority.dll"]),
                            (args.runtime / "System.Private.CoreLib.dll", CORE_SHA),
                            (args.runtime / "Microsoft.VisualBasic.Core.dll", VB_SHA)):
            image = Image(path, stamp)
            cleanup.callback(image.close)
            images[stamp] = image
        out = Path(work) / "projection"
        out.mkdir()
        result = Replay(images[INPUTS["Priority.dll"]], images)
        replay_into(out, result, args.before, args.after)
        build_tables(out, result, inputs, args.index, INVENTORY, args.before, args.after)
        summary = verify(out, MANIFESTS[args.pair])
        out.rename(args.out)
    return summary


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--pair", choices=sorted(PAIRS), required=True)
    parser.add_argument("--verify", type=Path)
    fields = ("index", "input", "runtime", "before", "after", "before-hosts", "after-hosts", "out")
    for name in fields:
        parser.add_argument("--" + name, type=Path)
    args = parser.parse_args()
    present = [getattr(args, key.replace("-", "_")) is not None for key in fields]
    if args.verify:
        if any(present):
            parser.error("choose either complete replay or compact verification")
        summary = verify(args.verify, MANIFESTS[args.pair])
        check(summary["inputs"]["pair"] == args.pair, "wrong compact pair")
    else:
        if not all(present):
            parser.error("all inputs and a fresh output path are required")
        summary = produce(args)
    calls = summary["added"]
    print("PASS", args.pair, "compact" if args.verify else "complete replay",
          "added definitions", summary["added_definitions"], "roots", calls["direct"],
          "nested", calls["nested"], "services", calls["service"], "mixed", summary["mixed_definitions"])
    print("contents.sha256", digest((args.verify or args.out) / "contents.sha256"))


if __name__ == "__main__":
    try:
        main()
    except (OSError, EOFError, ValueError, KeyError, IndexError) as error:
        raise SystemExit(str(error))
