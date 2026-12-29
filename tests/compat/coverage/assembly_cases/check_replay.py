"""Reject false direct-call witnesses. Optional --hosts reruns both consumers with a bad expected value."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import shutil
import tempfile

import replay_cases as replay
from fixture import invoke
import gaps
from assign import require
from validate import match, outputs


def reject(label, action, reason):
    try:
        action()
    except ValueError as error:
        require(reason in str(error), f"unexpected rejection {label} {error}")
    else:
        raise ValueError("false positive " + label)
    print("PASS reject", label)


def mutations(source):
    incoming = json.loads((source / "inputs.json").read_bytes())
    pending = {gaps.key(item): item for item in incoming["pending"]}
    calls = json.loads((source / "calls.json").read_bytes())
    raw = (source / "raw.tsv").read_text(encoding="utf8")
    reject("metadata only", lambda: match(calls, "", pending), "empty trace")
    genuine = next(i for i in calls if i.get("name") == "get_Version")
    row = next(i for i in calls if i.get("caller") == "AssemblyCases::Unexecuted")
    lines = raw.splitlines()
    i = next(i for i, line in enumerate(lines) if "\t" + genuine["token"] + "\t" in line)
    visit, handler = lines[i:i + 2]
    for label, column, bad in (
            ("wrong assembly", "identity", "Other"),
            ("wrong signature", "signature", row["signature"]),
            ("wrong declaring type", "type", gaps.ASSEMBLY)):
        changed = deepcopy(calls)
        changed[calls.index(genuine)][column] = bad
        reject(label, lambda: match(changed, raw, pending), "no observed call")
    for label, bad, expected in (
            ("missing dispatch", [visit], "external dispatch"),
            ("displaced dispatch", [visit, handler.replace(genuine["site"], "IL_FFFF")], "wrong adjacent"),
            ("changed operation", [visit, handler.replace("1009E", "20000")], "wrong adjacent"),
            ("removed pair", [], "per-entry multiplicity"),
            ("extra pair", [visit, handler, visit, handler], "per-entry multiplicity")):
        altered = lines[:i] + bad + lines[i + 2:]
        if label == "missing dispatch":
            altered = lines[:i] + bad
        reject(label, lambda: match(calls, "\n".join(altered), pending), expected)
    fake = [row["caller"], row["site"], row["op"], row["token"], visit.split("\t")[4], row["method"]]
    route = [*fake[:2], "100E2", "00007210", *fake[4:]]
    reject("unexecuted overload", lambda: match(calls, raw + "\t".join(fake) + "\n" + "\t".join(route),
                                                pending), "unexecuted overload")


def wrong_expectation(source, hosts, scratch):
    replay.host_pair(hosts)
    changed = scratch / "bad.tsv"
    cases = (source / "cases.tsv").read_text(encoding="utf8").splitlines()
    first = cases[0].split("\t")
    old = first[2]
    first[2] = str(int(old) ^ 1)
    changed.write_text("\n".join(["\t".join(first), *cases[1:]]) + "\n", encoding="utf8")
    for exe in replay.HOSTS:
        result = invoke([hosts / exe, source / replay.CANDIDATE, changed], scratch)
        expected = f"AssemblyCases::Definition input=0 expected={first[2]} actual={old} status=0"
        require(result.returncode and result.stderr.decode().strip() == expected, "host comparison was bypassed")
        print("PASS reject modified expected value", exe, "exit", result.returncode, expected)


def check(report, scratch, hosts=None):
    replay.verify(report)
    mutations(report)
    with tempfile.TemporaryDirectory(dir=scratch) as tmp:
        archive = Path(tmp) / "archive"
        shutil.copytree(replay.ARCHIVE, archive)
        (archive / "sites.csv").write_bytes(b"")
        reject("missing site witnesses", lambda: replay.archived(archive), "archive drift")
        folder = Path(tmp) / "damaged"
        shutil.copytree(report, folder)
        (folder / "managed.tsv").write_bytes(b"unexpected\n")
        reject("extra managed events", lambda: outputs(folder), "unexpected BCL IL")
        reject("altered report", lambda: replay.verify(folder), "changed evidence file")
        (folder / "contents.sha256").write_bytes(replay.manifest(folder))
        reject("replacement manifest", lambda: replay.verify(folder), "unknown contents manifest")
        (folder / "audit.log").write_bytes(b"")
        reject("missing audit host result", lambda: outputs(folder), "missing or duplicate")
        if hosts:
            wrong_expectation(report, hosts, Path(tmp))
    replay.verify(report)
    print("PASS original report intact")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--report", type=Path, required=True)
    cli.add_argument("--scratch", type=Path, required=True)
    cli.add_argument("--hosts", type=Path)
    args = cli.parse_args()
    check(args.report.resolve(), args.scratch.resolve(), args.hosts.resolve() if args.hosts else None)
