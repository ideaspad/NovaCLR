"""Replay failures between publishing and invoking a delegate in the same context."""
import argparse
from pathlib import Path
import re
import shutil
import tempfile

from verify import Fixture, INPUTS, require, run_host


def verify(work, source, hosts):
    for name in ("East.dll", "West.dll", "Client.dll", "cases.tsv", "definitions.tsv", "calls.tsv"):
        shutil.copyfile(source / name, work / name)
    fixture = Fixture(work)
    count = 0
    for image, entry, reason, status in fixture.variants():
        if entry not in ("Instance", "Pair"):
            continue
        count += 1
        case_file = work / f"{image.stem}.tsv"
        # Both failures run after the assignment, before the first read in a
        # different entry. The second saved listener captures an actual object.
        entries = ("Save", entry, "Load", "Keep", entry, "Recall")
        case_file.write_text("".join(fixture.cases[name] + "\n" for name in entries), encoding="utf8")
        for mode, executable in hosts.items():
            for reverse in (False, True):
                tag = image.stem + ("-west" if reverse else "-east")
                text, _, _ = run_host(fixture, executable, mode, reverse, image, case_file, tag, True)
                failures = re.findall(
                    rf"^Client::{entry} input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status={status}$",
                    text, re.MULTILINE)
                require(tuple(int(row[0]) for row in failures) == INPUTS * 2, text)
                require(all(int(row[2]) == (2147483647 if int(row[1]) == -2147483648 else -2147483648)
                            for row in failures), text)
                require(text.count(reason) == 10 and "methods=6 rows=30 exceptions=0" in text, text)
                require([line for line in text.splitlines() if line.startswith("PASS ")] ==
                        [f"PASS Client::{name} 5" for name in entries if name != entry], text)
    require(count == 2, "Both an invalid method binding and an invalid receiver are required")
    print(f"{len(hosts)} hosts each passed 80 retained-target comparisons and 40 rejections")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, required=True, help="evidence directory from verify.py --output")
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path, help="priority trace host")
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path, help="new directory in which to keep evidence")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(), "trace": args.native.resolve()}
    if args.audit:
        hosts["audit"] = args.audit.resolve()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
        verify(work, args.input.resolve(strict=True), hosts)
    else:
        with tempfile.TemporaryDirectory(prefix="delegate-retained-") as folder:
            verify(Path(folder), args.input.resolve(strict=True), hosts)


if __name__ == "__main__":
    main()
