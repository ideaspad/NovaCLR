"""TASK-034 real constrained INumber<int> calls through the public ABI.

Pass --hosts DIR --runtime FX --out NEW. Optionally supply --baseline PREVIOUS
for an older frozen host pair, --probe EXE for constrained_order_probe.cpp or
--replay PREVIOUS_RUN for an already built, hash-checked reference input.
"""
import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework

SOURCE = Path(__file__).with_name("ConstrainedOrder.cs.in")
DLL = Path("caller/bin/Release/net10.0/ConstrainedOrder.dll")
ENTRIES = ("Max", "Min", "Sign", "Nested", "Repeated", "Scope", "Mixed", "Dual", "Callback",
           "Caught", "Before", "Legacy", "Floating", "Direct")
# Slot, concrete MethodDef, Math helper and prior adapter id in the locked release.
TARGETS = {
    "Max": ("06003271", "060016A7", "06000667", "00000047"),
    "Min": ("06003274", "060016A9", "06000675", "0000004A"),
    "Sign": ("06003277", "060016AB", "0600068C", "0000004D"),
}


@dataclass(frozen=True)
class Site:
    name: str
    caller: str
    constraint: str
    il: str
    member: str
    slot: str
    op: str
    root: str
    inner_il: str
    helper: str

    def raw(self, entry):
        return ["Entry::" + self.name, self.il, "28", self.member, entry, self.caller]

    def service(self, entry, tag=None):
        prefix = f"IL_{int(self.il[3:], 16) - 6:04X}"
        return ["Entry::" + self.name, prefix, "10119", tag or TARGETS[self.op][-1], entry, self.caller]

    def returned(self, entry):
        return ["System.Int32::" + self.op, self.il, "20000", self.root, entry, self.caller]

    def managed(self, entry, client):
        return [
            [entry, CORE, self.root, self.inner_il, self.helper, CORE, self.helper, "System.Math::" + self.op],
            [entry, client, self.caller, self.il, self.member, CORE, self.root, "System.Int32::" + self.op],
        ]


def hashes(folder):
    return {"source": digest(SOURCE), **{str(p): digest(folder / p) for p in (DLL, "oracle.tsv", "sites.tsv")}}


def prepare(folder, replay):
    if replay:
        require(hashes(folder) == json.loads((folder / "reference.json").read_text()), "changed reference")
    else:
        client = build(folder / "caller", "ConstrainedOrder", SOURCE.read_text(encoding="utf-8"),
                       "<OutputType>Exe</OutputType>" + PROJECT)
        reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", client],
                                   capture_output=True, check=True, timeout=90)
        (folder / "oracle.tsv").write_bytes(reference.stdout)
        (folder / "sites.tsv").write_bytes(reference.stderr)
        (folder / "reference.json").write_text(json.dumps(hashes(folder), indent=2), encoding="utf-8")
    core, *rows = (folder / "sites.tsv").read_text(encoding="utf-8").splitlines()
    require(digest(Path(core)) == CORE, "unexpected reference CoreLib")
    sites = defaultdict(list)
    for line in rows[:-1]:
        site = Site(*line.split("\t"))
        require((site.slot, site.root, site.helper) == TARGETS[site.op][:3] and
                site.inner_il == ("IL_0001" if site.op == "Sign" else "IL_0002") and
                site.member.startswith("0A") and site.constraint.startswith("1B"), site)
        sites[site.name].append(site)
    require({k: len(v) for k, v in sites.items()} ==
            {"Greater": 1, "Smaller": 1, "Direction": 1, "Both": 2, "Twice": 2, "Relay": 1, "Second": 1},
            "missing physical sites")
    require(sites["Twice"][0].member == sites["Twice"][1].member and
            sites["Twice"][0].il != sites["Twice"][1].il and
            sites["Second"][0].constraint != sites["Smaller"][0].constraint, "wrong projected sites")
    name, caller, il, member, root = rows[-1].split("\t")
    require(name == "Direct" and root == TARGETS["Sign"][1] and member.startswith("0A"), "direct control")
    sites[name].append(Site(name, caller, "", il, member, "", "Sign", root, "IL_0001", TARGETS["Sign"][2]))
    rows = [row.split("\t") for row in (folder / "oracle.tsv").read_text().splitlines()]
    require(tuple(row[1] for row in rows) == ENTRIES and all(len(row) == 7 and row[0] == "Entry" for row in rows),
            "oracle rows")
    return folder / DLL, sites, {row[1]: list(map(int, row[2:])) for row in rows}


def visits(name, x):
    if name == "Before":
        return [] if x == 2147483647 else ["Greater"]
    if name == "Caught":
        return ["Relay", "Smaller"] if x > 0 else ["Relay"]
    return {"Max": ["Greater"], "Min": ["Smaller"], "Sign": ["Direction"],
            "Nested": ["Both", "Direction"], "Repeated": ["Twice"], "Scope": ["Second"],
            "Mixed": ["Second"], "Dual": ["Direction", "Floating"], "Floating": ["Floating"],
            "Callback": ["Relay", "Greater", "Smaller"], "Legacy": [], "Direct": ["Direct"]}[name]


def check(hosts, out, label, images, fixture, legacy=False, generic_only=False):
    dll, sites, answers = fixture
    if generic_only:
        answers = {k: v for k, v in answers.items() if k != "Direct"}
    actual, dispatch, path = invoke(hosts, out, label, images, dll, answers)
    for name, values in answers.items():
        for x, wanted in zip(INPUTS, values):
            require(actual[name, x] == (wanted, 0), f"{label} {name}({x}) mismatch")
    source = digest(dll)
    managed = []
    routes = []
    counts = Counter()
    for name in answers:
        entry = "Entry::" + name
        for x in INPUTS:
            for use in visits(name, x):
                for site in sites["Direction" if use == "Floating" else use]:
                    if name == "Direct":
                        managed.extend(site.managed(entry, source))
                    elif use == "Floating":
                        routes.append((site.raw(entry), site.service(entry, "0D00004D")))
                    elif legacy or name == "Mixed":
                        routes.append((site.raw(entry), site.service(entry)))
                    else:
                        counts[site.op] += 1
                        routes.append((site.raw(entry), site.returned(entry)))
                        managed.extend(site.managed(entry, source))
    got = []
    aliases = 0
    for i, row in enumerate(dispatch):
        require(len(row) == 6, "malformed dispatch")
        if row[2] not in ("10119", "20000"):
            continue
        require(i > 0, "orphan dispatch")
        previous = dispatch[i - 1]
        if row[4] == "Entry::Legacy":
            require(row[:4] == ["Entry::Alias", "IL_0002", "10119", "00000048"] and
                    previous[:3] == ["Entry::Alias", "IL_0008", "28"] and
                    previous[3].startswith("0A") and previous[4:] == row[4:], "changed MaxNative dispatch")
            aliases += 1
        else:
            got.append((previous, row))
    require(aliases == 5 and got == routes, label + " wrong site, scope or dispatch order")
    events = [line.split("\t") for line in path.read_text().splitlines()]
    require(events == managed, label + " incorrect managed return stream")
    require(counts == ({} if legacy else {"Max": 29, "Min": 22, "Sign": 25}), "missing generic coverage")
    print(f"PASS {label} inputs={len(actual)} order={sum(counts.values())} services={len(got) + aliases - sum(counts.values())} "
          f"managed={len(events)}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out", "baseline", "probe", "replay"):
        parser.add_argument("--" + name, type=Path, required=name in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    images = framework(args.runtime.resolve())
    fixture = prepare(args.replay.resolve() if args.replay else out, args.replay is not None)
    if args.baseline:
        check(args.baseline.resolve(), out, "before", images, fixture, legacy=True)
    check(args.hosts.resolve(), out, "loaded", images, fixture)
    check(args.hosts.resolve(), out, "unloaded", [], fixture, legacy=True, generic_only=True)
    if args.probe:
        proc = subprocess.run([args.probe.resolve(), fixture[0], *images],
                              capture_output=True, timeout=300)
        (out / "probe.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0, (proc.stdout + proc.stderr).decode("utf-8"))
        print("\n".join(proc.stdout.decode("utf-8").splitlines()))


if __name__ == "__main__":
    main()
