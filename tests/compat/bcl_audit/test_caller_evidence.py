"""Verify rejection of edited WORK copies without running either host.

python -B test_caller_evidence.py --capture WORK --hosts BUILD/tests/compat/priority --out NEW
Uses only Python 3.11+, copies the four probe folders once and restores the
changed file after each case. Exit 0 requires clean initial and final replays.
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
from shutil import copyfile, copytree
from tempfile import TemporaryDirectory

from verify_callers import BATCHES, HOSTS, check, original_source, verify


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("--capture", "--hosts", "--out"):
        parser.add_argument(flag, type=Path, required=True)
    args = parser.parse_args()
    root = args.out.resolve()
    check(not root.is_relative_to(args.capture.resolve()), "use a separate output location")
    verify(args.capture, args.hosts)
    root.mkdir(parents=True)
    for name in ("list", "argument-null", "gettype", "sum"):
        copytree(args.capture / name, root / name)
    verify(root, args.hosts)
    count = 0

    def reject_edits(key, edits, expect, hosts=args.hosts):
        nonlocal count
        before = {p: p.read_bytes() for p in edits}
        try:
            for dest, edited in edits.items():
                check(edited != before[dest], "missing mutation input " + key)
                dest.write_bytes(edited)
            try:
                verify(root, hosts)
            except ValueError as exc:
                check(expect in str(exc), f"{key}: wrong failure {exc}")
                print("REJECT", key, str(exc))
                count += 1
            else:
                raise ValueError("accepted mutation " + key)
        finally:
            for dest, content in before.items():
                dest.write_bytes(content)

    def reject(key, path, old, new, expect):
        paths = [path] if isinstance(path, str) else path
        edits = {root / p: (root / p).read_bytes().replace(old.encode(), new.encode(), 1) for p in paths}
        reject_edits(key, edits, expect)

    def logs(label):
        return [label + "." + stem + ".log" for stem in ("priority_plain", "bcl_audit_host")]

    reject("host-split", "list/without.priority_plain.log", "status=5", "status=0", "host disagreement")
    reject("wrong-il", logs("list/without"), "IL_0012", "IL_0011", "first error")
    reject("wrong-caller", logs("list/without"), "06000002", "06000003", "first error")
    reject("repeat-input", logs("list/without"), "input=1 ", "input=0 ", "first error")
    reject("flipped-sentinel", logs("list/without"), "actual=2147483647", "actual=-2147483648", "first error")
    reject("second-deletion", "list/without.cpp", "Op::AddRange", "Op::Add", "source ablation")
    reject("wrong-obj", "list/compile.log", " without.obj ", " other.obj ", "link record")
    reject("collateral-removal", "list/without.dispatch.tsv", "Entry::Existing", "Entry::Other", "List controls")
    reject("forged-execution", "list/without.dispatch.tsv", "Entry::Existing", "Entry::Resize", "before refusal")
    reject("control-chain", "list/without.managed.tsv", "06000632", "0600A450", "List control")
    reject("wrong-target", "list/baseline.dispatch.tsv", "0000000B", "0000000C", "target mismatch")
    reject("incomplete-restore", "list/restore.dispatch.tsv", "Entry::Existing", "Entry::Other", "List restore")
    reject("oracle-drift", "list/oracle.tsv", "202", "12", "list/oracle.tsv")
    reject("wrong-callsite", "gettype/sites.tsv", "IL_0005", "IL_0004", "gettype/sites.tsv")
    reject("call-vs-validation", logs("gettype/loaded"), "IL_000B", "IL_0006", "first error")
    reject("other-type-control", logs("gettype/loaded"), "Entry.RuntimeId", "Entry.Bytes", "first error")
    reject("same-status", logs("gettype/isolated"), "status=3", "status=5", "first error")
    reject("null-visit", "gettype/isolated.dispatch.tsv", "Entry::Null", "Entry::Other", "GetType null")
    replay_file = root / "gettype/replay.json"
    replay = json.loads(replay_file.read_bytes())
    reject("stale-group", "gettype/replay.json", replay["capture"], "bcl-scale", "historical batch")
    reject("altered-history", "gettype/replay.tsv", "0A000105", "0A000102", "historical batch")
    reject("wrong-core", "gettype/inputs.json", "69d56e12", "69d56e13", "identity")
    reject("wrong-pointer", "argument-null/oracle.log", "06000C9B", "06000C99", "argument-null/oracle.log")
    reject("inner-as-outer", logs("argument-null/foreign"), "06000006", "06000001", "first error")
    reject("lost-diagnostic", logs("argument-null/foreign"), "unsupported nested call", "unbound", "first error")
    reject("escaped-as-refusal", logs("argument-null/escape"), "status=6", "status=5", "first error")
    reject("lost-recovery", "argument-null/escape.results.tsv", "2147483647\t0", "2147483647\t6", "results")
    reject("service-drift", "argument-null/direct.dispatch.tsv", "10075", "10074", "target mismatch")
    reject("wrong-isa", "sum/default.out", "Width\t8", "Width\t4", "sum/default.out")
    reject("sum-disagree", "sum/default.audit.err", "status=0", "status=5", "Sum host")
    reject("sum-site", "sum/portable.dispatch.tsv", "IL_0015", "IL_0016", "unpaired service")
    reject("wrong-handler", "sum/default.dispatch.tsv", "1002F", "1002E", "target mismatch")
    reject("masked-overflow", "sum/comparison.tsv", "-2146233066", "123", "Sum comparison")
    reject("managed-claim", "sum/summary.json", '"managed": 0', '"managed": 60', "hardware comparison")
    # Substitute UInt32 in the caller's List<Int32> TypeSpec and update local claims.
    base = root / "list"
    caller = base / "caller/bin/Release/net10.0/ListResize.dll"
    original = caller.read_bytes()
    signature = bytes.fromhex("051512390108")
    check(original.count(signature) == 1, "unexpected List TypeSpec")
    changed = original.replace(signature, bytes.fromhex("051512390109"))
    old, new = (sha256(data).hexdigest().encode() for data in (original, changed))
    edits = {p: p.read_bytes().replace(old, new) for p in [base / "inputs.sha256", *base.glob("*.managed.tsv")]}
    reject_edits("list-type", {caller: changed, **edits}, "caller DLL drift")

    # Paired runs can agree on the same extra operation. It need not use the target handler.
    for folder, labels, token in (
        ("list", "baseline restore", b"100B8\t00000009"),
        ("argument-null", "direct absent", b"10089\t0000000A"),
        ("gettype", "loaded isolated", b"10052\t00000000"),
        ("sum", "default portable", b"1004A\t00000000"),
    ):
        paths = [root / folder / (label + ".dispatch.tsv") for label in labels.split()]
        data = paths[0].read_bytes()
        rows = data.splitlines(keepends=True)
        index = next(i for i, row in enumerate(rows) if token in row)
        pc = rows[index].split(b"\t")[1]
        pair = rows[index-1] + rows[index]
        forged = pair.replace(pc, b"IL_07FF")
        reject_edits(folder + "-extra", {p: data + forged for p in paths}, "dispatch drift")
        reject_edits(folder + "-offset", {p: data.replace(pair, forged, 1) for p in paths},
                     "dispatch drift")
    # Coordinated edits to both the ablation source and its original hash.
    without, manifest = base / "without.cpp", base / "inputs.sha256"
    data = without.read_bytes()
    old, new = (sha256(original_source(src)).hexdigest().encode() for src in (data, data + b" "))
    reject_edits("source-and-input", {without: data + b" ", manifest: manifest.read_bytes().replace(old, new)},
                 "List source ablation")

    # A matching local summary does not authenticate the SumProbe binary.
    caller = root / "sum/caller/bin/Release/net10.0/SumProbe.dll"
    summary = root / "sum/summary.json"
    data = caller.read_bytes()
    old, new = (sha256(src).hexdigest().encode() for src in (data, data + b" "))
    reject_edits("sum-dll-and-input", {caller: data + b" ", summary: summary.read_bytes().replace(old, new)},
                 "caller DLL drift SumProbe.dll")

    # The GetType site list is identical across captures. The six inputs,
    # host pair and List ablation executables must still have the same origin.
    inputs = replay["inputs"]
    for label, token in inputs.items():
        reject("hash-" + label, "gettype/replay.json", token, "0" * 64, "historical batch inputs")

    def reject_replay(label, expected="historical batch inputs", **updates):
        data = json.dumps({**replay, **updates}).encode()
        reject_edits(label, {replay_file: data}, expected)

    partial = dict(inputs)
    del partial["priority/managed.tsv"]
    reject_replay("missing-managed", inputs=partial)
    reject_replay("unreviewed-input", inputs={**inputs, "extra.tsv": "0" * 64})
    reject_replay("unreviewed-field", "historical batch", extra=True)
    reject("duplicate-input", "gettype/replay.json", '"priority/managed.tsv"',
           '"priority/managed.tsv": "other", "priority/managed.tsv"', "duplicate JSON key")
    for name, batch in BATCHES.items():
        if name != replay["capture"]:
            other = {key: batch.get(key, value) for key, value in inputs.items()}
            reject_replay("other-capture", "historical host pair", capture=name, inputs=other)

    plain, audit = HOSTS
    reject_edits("swapped-ablation", {root / "list" / plain: (root / "list" / audit).read_bytes(),
                                      root / "list" / audit: (root / "list" / plain).read_bytes()},
                 "ablation host pair")
    with TemporaryDirectory(dir=root) as tmp:
        swapped = Path(tmp)
        copyfile(args.hosts / plain, swapped / audit)
        copyfile(args.hosts / audit, swapped / plain)
        a, b = (value.encode() for value in BATCHES[replay["capture"]]["hosts"])
        edits = {}
        for relative in ("list/inputs.sha256", "argument-null/inputs.sha256",
                         "gettype/inputs.json", "sum/summary.json"):
            file = root / relative
            data = file.read_bytes()
            check(data.count(a) == data.count(b) == 1, "host digest multiplicity")
            edits[file] = data.replace(a, b"HOST_A").replace(b, a).replace(b"HOST_A", b)
        reject_edits("swapped-hosts-and-inputs", edits, "historical host pair", swapped)
    verify(root, args.hosts)
    verify(args.capture, args.hosts)
    print("PASS", count, "mutations rejected, edited copy restored, original still valid")


if __name__ == "__main__":
    main()
