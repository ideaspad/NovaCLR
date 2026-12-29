"""TASK-034. Exercise all nine Char.IsAscii* calls together on each Latin-1 code unit."""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess

from char_cases import HEX, PREDICATES, TARGETS, hex_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from float_cases import ORACLE
from math_cases import choose
from migration import require
from scalar_cases import framework


OPS = tuple(op for op in PREDICATES if op.startswith("IsAscii"))
UNITS = (*range(256), 0xFF10, 0xFF21, 0xD800, 0xFFFF)


def prepare(out):
    require(len(OPS) == 9, "ASCII inventory changed")
    methods, checks, names = [], [], []
    mask = " | ".join(f"(char.{op}(c) ? {1 << i} : 0)" for i, op in enumerate(OPS))
    for start in range(0, len(UNITS), len(INPUTS)):
        name = f"Mask{start}"
        value = choose(list(map(str, UNITS[start:start + len(INPUTS)])))
        methods.append(f"public static int {name}(int x) {{ char c = (char)({value}); return {mask}; }}")
        checks.append(f"        Row(nameof({name}), {name});")
        names.append(name)
    source = "\n".join(["using System;", "public static class Entry {", *methods, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "AsciiMasks", source, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    core, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(core)) == CORE, "unexpected CoreLib")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    rows, sites = {}, defaultdict(list)
    for name, record in zip(names, proc.stdout.decode("ascii").splitlines(), strict=True):
        owner, method, *values = record.split("\t")
        require((owner, method) == ("Entry", name) and len(values) == len(INPUTS), "oracle row")
        rows[name] = list(map(int, values))
    for line in metadata:
        name, *site = line.split("\t")
        sites[name].append(site)
    require(list(sites) == names, "site inventory")
    return caller, rows, sites


def expected(client, sites):
    dispatch, events = [], []
    for name, calls in sites.items():
        entry = "Entry::" + name
        pairs, frames = [], []
        for op, site in zip(OPS, calls, strict=True):
            method, il, raw, token, owner, sig = site
            require((token, owner, sig) == (PREDICATES[op][0], "System.Char::" + op, "00010203"),
                    f"{name} wrong call to {op}")
            pairs.extend([[entry, il, "28", raw, entry, method], [owner, il, "20000", token, entry, method]])
            root = [entry, client, method, il, raw, CORE, token, owner]
            frames.append(root + ["enter"])
            if op in HEX:
                frames.extend(hex_events(entry, op))
            for offset, child in PREDICATES[op][2]:
                target = TARGETS[child][0]
                step = [entry, CORE, token, f"IL_{offset:04X}", target, CORE, target, "System.Char::" + child]
                frames.extend([step + ["enter"], step + ["return"]])
            frames.append(root + ["return"])
        dispatch.extend(pairs * len(INPUTS))
        events.extend(frames * len(INPUTS))
    return dispatch, events


def verify(hosts, runtime, out):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, rows, sites = prepare(out)
    paths = [caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf8")
    pairs, events = expected(hashes[caller], sites)
    for label, images in (("full", fx), ("no-core", fx[:1]), ("no-facade", fx[1:]), ("absent", []),
                          ("restored", fx[::-1])):
        actual, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        accepted = len(images) == 2
        for name, values in rows.items():
            want = answers(name, values, "managed" if accepted else "reject")
            require([actual[name, x] for x in INPUTS] == want, f"{label}/{name} status or mask mismatch")
        frames = [s.split("\t") for s in managed.read_text(encoding="ascii").splitlines()]
        require(dispatch == (pairs if accepted else []), label + " dispatch mismatch")
        require(frames == (events if accepted else []), label + " managed trace mismatch")
        print("PASS", label, len(actual), "dispatch", len(dispatch), "events", len(frames), flush=True)
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
