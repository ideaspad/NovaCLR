"""Replay public constant reflection evidence offline, without launching the DLLs."""
import argparse
import hashlib
import json
import tempfile
from pathlib import Path

from verify import INVENTORY, SURFACE, digest, vectors


def require(condition, what):
    if not condition:
        raise ValueError(f"invalid literal evidence: {what}")


def replay(folder, inline, hosts):
    report = json.loads((folder / "summary.json").read_bytes())
    for field, key in (("sdk", "SDK"), ("reference_runtime", "VERSION"), ("pack_sha256", "PACK_HASH")):
        require(report[field] == SURFACE[key], field)
    require(report["hosts"] == hosts and len(set(hosts.values())) == 2, "host identities")
    data = (folder / "inventory.tsv").read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == INVENTORY == report["inventory_sha256_lf"], "inventory")
    rows = [row.split("\t") for row in data.decode("utf-8").splitlines()]
    reflected = {(a.split(",", 1)[0], t, n) for a, t, n, *_ in rows}
    compiled = [row.split("\t") for row in inline.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 4 and row[0] == f"F{i:05}" for i, row in enumerate(compiled)), "inline ids")
    require(reflected == {tuple(row[1:]) for row in compiled}, "inline intersection")
    require(len(rows) == len(compiled) == len(reflected) == 5577, "unique member counts")
    require(report["verified_fields"] == report["fields"] == len(rows), "field totals")
    require(report["direct_credits_added"] == 0 and not (folder / "missing.tsv").read_bytes(), "credits")
    require(report["invocations_per_host"] == 5 * len(rows), "inputs")
    require(len(report["batches"]) == (len(rows) + 95) // 96, "batches")
    count = 0
    for i, start in enumerate(range(0, len(rows), 96)):
        batch = f"Fields{i:03}"
        subset = rows[start:start + 96]
        stats = report["batches"][batch]
        for suffix, key in ((".dll", "dll"), (".raw.tsv", "trace"), (".oracle.tsv", "oracle")):
            require(digest(folder / (batch + suffix)) == stats[key], batch + suffix)
        oracle = (folder / (batch + ".oracle.tsv")).read_text(encoding="ascii").splitlines()
        inputs, traces = vectors(batch, subset, oracle)
        require((folder / (batch + ".tsv")).read_bytes() == inputs, batch + " vectors")
        actual = (folder / (batch + ".raw.tsv")).read_text(encoding="ascii").splitlines()
        require(actual == [line for lines in traces.values() for line in lines], batch + " trace")
        require(stats["trace_rows"] == stats["verified_trace_rows"] == len(actual), batch + " trace count")
        count += len(actual)
        expected = [f"PASS {entry} 5" for entry in traces]
        expected.append(f"NovaCLR priority methods={len(subset)} rows={5 * len(subset)} exceptions=0")
        for host in ("native", "plain"):
            stem = f"{batch}.{host}"
            require(stats[host] == len(subset), stem + " count")
            require(not (folder / (stem + ".err")).read_bytes(), stem + " stderr")
            require((folder / (stem + ".out")).read_text(encoding="ascii").splitlines() == expected, stem)
    require(report["verified_trace_rows"] == count, "trace total")
    print(f"Matched {len(rows)} public constants and {count} reflection trace rows.")


def negative_controls(folder, inline, hosts):
    """Change one fact at a time without modifying input files or launching a host."""
    with tempfile.TemporaryDirectory(prefix="literal-replay-") as tmp:
        work = Path(tmp)
        original = json.loads((folder / "summary.json").read_bytes())
        first = "Fields000"
        names = ["inventory.tsv", "missing.tsv", first + ".dll", first + ".tsv",
                 first + ".oracle.tsv", first + ".raw.tsv"]
        for host in ("native", "plain"):
            names.extend([f"{first}.{host}.out", f"{first}.{host}.err"])
        base = {name: (folder / name).read_bytes() for name in names}
        base["inline.tsv"] = inline.read_bytes()
        for name, data in base.items():
            (work / name).write_bytes(data)

        def reject(label, report, reason):
            (work / "summary.json").write_text(json.dumps(report), encoding="ascii")
            try:
                replay(work, work / "inline.tsv", hosts)
            except ValueError as exc:
                if str(exc) == "invalid literal evidence: " + reason:
                    return
                raise
            raise ValueError(f"accepted {label}")

        altered = dict(original, hosts=dict(hosts))
        altered["hosts"]["plain"] = hosts["native"]
        reject("host substitution", altered, "host identities")
        reject("extra credit", dict(original, direct_credits_added=1), "credits")
        reject("wrong pack", dict(original, pack_sha256="0" * 64), "pack_sha256")
        for name, reason in (("missing.tsv", "credits"), ("inventory.tsv", "inventory"),
                             ("inline.tsv", "inline intersection"), (first + ".tsv", first + " vectors"),
                             (first + ".native.out", first + ".native"),
                             (first + ".plain.err", first + ".plain stderr")):
            (work / name).write_bytes(base[name].rstrip(b"\r\n") + b"x\n")
            reject(name, original, reason)
            (work / name).write_bytes(base[name])
        raw = work / (first + ".raw.tsv")
        lines = raw.read_bytes().splitlines(keepends=True)
        lines[0], lines[1] = lines[1], lines[0]
        raw.write_bytes(b"".join(lines))
        changed = json.loads(json.dumps(original))
        changed["batches"][first]["trace"] = digest(raw)
        reject("reordered calls with updated digest", changed, first + " trace")
    print("Rejected ten changes to the host, inventory, credits, inputs, results and trace.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=Path, required=True)
    parser.add_argument("--inline", type=Path, required=True, help="output of literals/verify.py")
    parser.add_argument("--mutations", action="store_true", help="also check ten corrupted inputs")
    args = parser.parse_args()
    paired = json.loads((args.inline / "summary.json").read_bytes())["hosts"]
    replay(args.run, args.inline / "fields.tsv", paired)
    if args.mutations:
        negative_controls(args.run, args.inline / "fields.tsv", paired)
