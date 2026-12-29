"""TASK-054. Verify the signed scalar dependency matrix on a pinned bcl-mixed Priority capture.

Run in a Windows x64 checkout, Python 3.11+, .NET 10.0.14. Each host invocation
gets a new process. --replay verifies files at their original paths without launching
the executable. Expected failures are part of this test. No VM state is persisted.
"""
import argparse
from collections import Counter
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

FROZEN = {
    "Priority.dll": "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0",
    "cases.tsv": "62dcd7023bce5af677fa2656d897c8df0d4ac5e100d90758207b2d043eafe69d",
    "audit.tsv": "74779e574b89bdb745e1c48aeb2a8b296f9456908cd50ed4197f869d5a55aeb6",
    "managed.tsv": "8302c1339521d225a70bdb6dd6f75658a826dc741fd44d1bfbd8584fb0a8ace2",
}
RUNTIME = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "Microsoft.VisualBasic.Core.dll": "578203d4915aa43283a3d6fa1083f4b80f333ef544e39ff0fcfdada1b7499a7d",
}
HOSTS = {
    "priority_plain.exe": "3d8341c99d9e7f815c26fd68832bb0cc528eb3f579c43906bf419e15d16089ea",
    "bcl_audit_host.exe": "d17d04021150c6e22fb39065b0eb0beea9540c542554cb039172a522880e69b8",
}
# Priority MemberRef -> (CoreLib MethodDef, full name, prior dispatch pair, visits, sites, roots)
TARGET = {
    "0A00028E": ("06000D49", "System.BitConverter::DoubleToInt64Bits", "100A3", "0000003A", 349, 24, 37),
    "0A00071E": ("06000D4B", "System.BitConverter::SingleToInt32Bits", "100A3", "00000038", 5921, 102, 138),
    "0A002DC7": ("0600120F", "System.Double::IsNegative", "100E5", "00003D0D", 326, 6, 22),
    "0A002E06": ("06001D97", "System.Single::IsNegative", "100E5", "00003D0C", 55, 2, 2),
}
INPUTS = (0, 1, -1, -2147483648, 2147483647)
CALLER = FROZEN["Priority.dll"]
CORE = RUNTIME["System.Private.CoreLib.dll"]


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def sha(path):
    with path.open("rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def table(path, names, rows):
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(names.split())
        writer.writerows(rows)


def parse(lines):
    for row in lines:
        yield row.rstrip(b"\r\n").decode("utf-8").split("\t")


def select(capture, out):
    for name, expected in FROZEN.items():
        require(sha(capture / name) == expected, "wrong seventh-batch " + name)
    # Select by the actual old call and its dispatch together. A method can serve
    # several roots and a repeated instruction can visit the same site many times.
    sites, visits = {}, Counter()
    with (capture / "audit.tsv").open("rb") as file:
        rows = parse(file)
        for caller, il, op, ref, root, token in rows:
            if op != "28" or ref not in TARGET:
                continue
            definition, name, code, action = TARGET[ref][:4]
            require(next(rows) == [caller, il, code, action, root, token], "unpaired " + name)
            key = (root, token, il)
            require(sites.setdefault(key, (caller, ref)) == (caller, ref), f"alias at {key}")
            visits[key] += 1
    for ref, item in TARGET.items():
        selected = [key for key, (_, operand) in sites.items() if operand == ref]
        stats = sum(visits[k] for k in selected), len({k[1:] for k in selected}), len({k[0] for k in selected})
        require(stats == item[4:], f"wrong seventh-batch {item[1]} {stats}")
    roots = {k[0] for k in sites}
    require(len(roots) == 178 and len({k[1:] for k in sites}) == 134 and visits.total() == 6651, "root union")
    table(out / "sites.tsv", "root caller_token il caller memberref definition method visits",
          ((*key, *sites[key], *TARGET[sites[key][1]][:2], visits[key]) for key in sorted(sites)))
    selected = []
    cases = {}
    for raw in (capture / "cases.tsv").read_bytes().splitlines(keepends=True):
        cls, method, *answers = raw.decode("utf-8").strip().split("\t")
        root = cls + "::" + method
        if root in roots:
            require(root not in cases and len(answers) == len(INPUTS), "bad case " + root)
            cases[root] = list(map(int, answers))
            selected.append(raw)
    require(cases.keys() == roots, "uncovered entry")
    (out / "batch.tsv").write_bytes(b"".join(selected))
    prior = {}
    with (capture / "managed.tsv").open("rb") as file:
        for row in parse(file):
            if row[0] not in roots or row[1] != CALLER:
                continue
            key = (row[0], row[2], row[3])
            require(key not in sites and prior.setdefault(key, row[7]) == row[7], "prior overlap")
    require(len({k[0] for k in prior}) == 28, "wrong prior roots")
    table(out / "prior.tsv", "root caller_token il method", ((*k, prior[k]) for k in sorted(prior)))
    print(f"SELECT {len(cases)} roots, {len(sites)} root-sites, 134 locations, {visits.total()} calls, {len(prior)} prior root-sites", flush=True)
    return cases, visits, sites, prior


MODES = dict(pair=(0, 1), reverse=(1, 0), none=(), facade=(0,), core=(1,),
             dupFacade=(0, 1, 0), dupCore=(0, 1, 1), all=(2, 0, 1), restore=(0, 1))


def record(hosts, capture, runtime, out):
    images = list(runtime / name for name in RUNTIME)
    inputs = [*images, *(hosts / name for name in HOSTS), capture / "Priority.dll", out / "batch.tsv"]
    locked = {f.name: sha(f) for f in inputs}
    require(all(locked[x] == y for x, y in RUNTIME.items()), "wrong runtime")
    require(locked["Priority.dll"] == CALLER, "wrong Priority.dll")
    with (out / "inputs.sha256").open("x", encoding="ascii") as file:
        for name, value in locked.items():
            file.write(value + "  " + name + "\n")
    env = {k: v for k, v in os.environ.items() if k.upper() in {"SYSTEMROOT", "WINDIR", "COMSPEC"}}
    env.update(PATH=str(Path(os.environ["SystemRoot"]) / "System32"), TEMP=str(out), TMP=str(out))
    with (out / "runs.jsonl").open("x", encoding="utf-8") as runs:
        for mode, selection in MODES.items():
            outputs = []
            for host in HOSTS:
                prefix = mode + "." + Path(host).stem
                traces = [out / (mode + "." + k + ".tsv") for k in ("dispatch", "managed")] if host == "bcl_audit_host.exe" else []
                cmd = [hosts / host, *(s for idx in selection for s in ("--load", images[idx])),
                       capture / "Priority.dll", out / "batch.tsv", *traces]
                p = subprocess.run(cmd, cwd=out, env=env, capture_output=True, timeout=240)
                (out / (prefix + ".stdout")).write_bytes(p.stdout)
                (out / (prefix + ".stderr")).write_bytes(p.stderr)
                runs.write(json.dumps(dict(mode=mode, actor=host, cmd=list(map(str, cmd)), status=p.returncode)) + "\n")
                runs.flush()
                outputs.append((p.returncode, p.stdout, p.stderr))
                require(p.returncode in (0, 1) and b"sentinel overwritten" not in p.stderr, prefix)
            require(outputs[0] == outputs[1], f"different hosts {mode}")
            print(out.name, mode, "rc", p.returncode, "PASS", p.stdout.count(b"PASS "),
                  "rejected", p.stderr.count(b"status=5"), flush=True)
    require(locked == {f.name: sha(f) for f in inputs}, "inputs changed while running")


DIAGNOSTIC = re.compile(r"  invoke: 0x([0-9A-F]{8}) (IL_[0-9A-F]+): (.+) \[Priority.dll!(.+)\]")
ERROR = re.compile(r"(\S+) input=(-?[0-9]+) expected=(-?[0-9]+) actual=(-?[0-9]+) status=([0-9]+)")
SCALAR = {"unsupported IL opcode", "unsupported method, sections or locals", "unsupported MemberRef call"}
REASONS = {"none": "unbound external method", "core": "unbound external method",
           "facade": "assembly: missing identity", "dupFacade": "assembly: ambiguous identity",
           "dupCore": "assembly: ambiguous identity"}


def diagnose(out, mode, cases, sites, prior, status):
    plain = out / (mode + ".priority_plain")
    audit = out / (mode + ".bcl_audit_host")
    outputs = []
    for ext in (".stdout", ".stderr"):
        x, y = (Path(str(prefix) + ext).read_bytes() for prefix in (plain, audit))
        require(x == y, f"changed host output: {mode}{ext}")
        outputs.append(x.decode("utf-8").splitlines())
    stdout, stderr = outputs
    require(status == [int(bool(stderr))] * 2, "wrong host status " + mode)
    require(len(stderr) % 2 == 0, "incomplete failure")
    errors, rows = {}, []
    for error, detail in zip(stderr[::2], stderr[1::2], strict=True):
        fields = ERROR.fullmatch(error)
        reason = DIAGNOSTIC.fullmatch(detail)
        require(fields and reason and mode in REASONS, error + "\n" + detail)
        root, arg, expected, actual, code = fields.groups()
        token, il, why, caller = reason.groups()
        require(root.replace("::", ".") == caller and root in cases, "wrong caller " + detail)
        require(arg in {str(x) for x in INPUTS}, "unknown input")
        x = int(arg)
        require(int(expected) == cases[root][INPUTS.index(x)], error)
        sentinel = 2147483647 if expected == "-2147483648" else -2147483648
        require(code == "5" and int(actual) == sentinel, "wrong rejection " + error)
        key = (root, token, il)
        target = ""
        if why in SCALAR:
            category = "scalar-rejection"
        elif why == REASONS[mode] and key in sites:
            category = "signed-target"
            target = TARGET[sites[key][1]][1]
        elif why == REASONS[mode] and key in prior:
            category = "prior-linked"
            target = prior[key]
        else:
            raise ValueError("unattributed refusal " + detail)
        check = token, il, category, target, why
        require(errors.setdefault(root, check) == check, "different first error for " + root)
        rows.append((root, x, token, il, category, target, why))
    expected_order = [(root, x) for root in cases if root in errors for x in INPUTS]
    require([row[:2] for row in rows] == expected_order, f"rejection order {mode}")
    passed = [root for root in cases if root not in errors]
    require(stdout == [f"PASS {root} 5" for root in passed] +
            [f"NovaCLR priority methods={len(cases)} rows={len(cases)*5} exceptions=0"], "bad stdout")
    return set(passed), rows


def frame(key, ref):
    root, token, il = key
    target, name = TARGET[ref][:2]
    frame = [root, CALLER, token, il, ref, CORE, target, name]
    child = []
    if target in ("0600120F", "06001D97"):
        bits = "0A00028E" if target == "0600120F" else "0A00071E"
        conversion, method = TARGET[bits][:2]
        child = [root, CORE, target, "IL_0001", conversion, CORE, conversion, method]
    source = child[6] if child else target
    token = "2B000235" if source == "06000D49" else "2B000237"
    service = [root, CORE, source, "IL_0001", token, CORE, "06008369",
               "System.Runtime.CompilerServices.Unsafe::BitCast", "service"]
    yield frame + ["enter"]
    if child:
        yield child + ["enter"]
    yield service
    if child:
        yield child + ["return"]
    yield frame + ["return"]


def reference(capture, cases, sites):
    old, new = [], []
    with (capture / "audit.tsv").open("rb") as source:
        rows = parse(source)
        for row in rows:
            caller, il, op, ref, root, token = row
            if root not in cases:
                continue
            old.append(row)
            new.append(row)
            if op == "28" and ref in TARGET:
                require(sites[root, token, il] == (caller, ref), "wrong direct target")
                old.append(next(rows))
                method, name = TARGET[ref][:2]
                new.append([name, il, "20000", method, root, token])
    with (capture / "managed.tsv").open("rb") as source:
        previous = [r for r in parse(source) if r[0] in cases]
    return old, new, previous


def first_errors(rows, fallback):
    # Compare all roots, locations and reasons across load variants. Resolver
    # diagnostics depend on the variant and were separately matched above.
    normalized = ("\t".join(map(str, (*r[:6], r[6] if r[4] == "scalar-rejection" else "resolver")))
                  + "\n" for r in rows)
    expected = ("5e3a709691af7435b6f6c78611b974d4d55a5f11ac24dbbc3ccc8f40f575f1ea" if fallback
                else "aadaa419a405f8b4b8a12165524d67e76f4c282e6035d53ffcfc37f983f0ed47")
    require(hashlib.sha256("".join(normalized).encode("utf-8")).hexdigest() == expected,
            "changed per-root rejection")


def check_traces(out, mode, passed, migrated, traces, visits, sites):
    old, new, prior = traces
    with (out / (mode + ".dispatch.tsv")).open("rb") as file:
        observed = list(parse(file))
        expected = [row for row in (new if migrated else old) if row[4] in passed]
        require(observed == expected, f"{mode} dispatch outside allowed target or body entered after refusal")
    count, before, added = 0, [], Counter()
    with (out / (mode + ".managed.tsv")).open("rb") as file:
        stream = parse(file)
        for row in stream:
            require(row[0] in passed, "managed frame for rejected entry")
            if row[1] == CALLER and row[4] in TARGET:
                key = row[0], row[2], row[3]
                require(migrated and sites[key][1] == row[4], "unexpected signed frame")
                group = frame(key, row[4])
                require(row == next(group), "wrong entry")
                count += 1
                added[key] += 1
                for wanted in group:
                    require(next(stream, None) == wanted, "wrong nested frame")
                    count += 1
            else:
                before.append(row)
    require(before == [row for row in prior if row[0] in passed], "prior events changed")
    wanted = Counter({k: n for k, n in visits.items() if k[0] in passed}) if migrated else Counter()
    require(added == wanted, "signed frame counts")
    if migrated and passed:
        require(count == 20715 and added.total() == 6651, "unexpected new events")
        # The two orders, restore, both migration variants and optional VB
        # produced identical interleaving of old events and new frame groups.
        require(sha(out / (mode + ".managed.tsv")) ==
                "576d87ffa563442134e93b1274c99229678cc4d53920045c01927038c66032c1", "changed event order")
    return len(observed), len(before) + count, added.total(), count


def inspect(stage, hosts, capture, runtime, out, report, cases, visits, sites, prior, traces):
    require((report / "batch.tsv").read_bytes() == (out / "batch.tsv").read_bytes(), "wrong subset")
    expected = {**RUNTIME, "Priority.dll": CALLER, "batch.tsv": sha(report / "batch.tsv"),
                **{k: sha(hosts / k) for k in HOSTS}}
    checkfile = (out / "inputs.sha256").read_text("ascii").splitlines()
    require(sorted(checkfile) == sorted(v + "  " + k for k, v in expected.items()), "wrong inputs")
    if stage == "baseline":
        require(all(expected[k] == v for k, v in HOSTS.items()), "unlocked baseline hosts")
    runs = [json.loads(line) for line in (out / "runs.jsonl").read_text("utf-8").splitlines()]
    require(len(runs) == 2 * len(MODES), "incomplete runs")
    results, details = [], []
    previously_linked = {k[0] for k in prior}
    for index, (mode, selection) in enumerate(MODES.items()):
        jobs = runs[2*index:2*index+2]
        for host, job in zip(HOSTS, jobs, strict=True):
            command = [hosts / host, *(s for idx in selection for s in ("--load", runtime / tuple(RUNTIME)[idx])),
                       capture / "Priority.dll", out / "batch.tsv"]
            if host == "bcl_audit_host.exe":
                command.extend(out / (mode + "." + k + ".tsv") for k in ("dispatch", "managed"))
            require(job["mode"] == mode and job["actor"] == host and job["cmd"] == list(map(str, command)),
                    "wrong invocation " + mode)
        passed, refused = diagnose(out, mode, cases, sites, prior, [j["status"] for j in jobs])
        fallback = stage == "baseline" or (stage == "prefer" and mode in ("none", "core"))
        good = set(cases)
        if mode in REASONS:
            good = good - previously_linked if fallback else set()
        require(passed == good, f"{stage}/{mode}: wrong accepted roots {passed ^ good}")
        hits = Counter(row[4] for row in refused)
        by_target = Counter(row[5] for row in refused if row[4] == "signed-target")
        if mode in REASONS:
            first_errors(refused, fallback)
            counts = (0, 45, 95) if fallback else (330, 25, 535)
            require(tuple(hits[k] for k in ("signed-target", "prior-linked", "scalar-rejection")) == counts,
                    "changed diagnostic mix " + mode + str(hits))
            if not fallback:
                require(by_target == {"System.BitConverter::SingleToInt32Bits": 260,
                                      "System.BitConverter::DoubleToInt64Bits": 65,
                                      "System.Double::IsNegative": 5}, "changed direct refusal sites")
        else:
            for suffix in ("dispatch.tsv", "managed.tsv", "priority_plain.stdout", "priority_plain.stderr"):
                require(sha(out / (mode + "." + suffix)) == sha(out / ("pair." + suffix)), "order or restore drift")
        rc = check_traces(out, mode, passed, not fallback, traces, visits, sites)
        results.append((stage, mode, len(passed), 5*len(passed), len(refused), hits["signed-target"],
                        hits["prior-linked"], hits["scalar-rejection"], *rc))
        details.extend((stage, mode, *r) for r in refused)
        print(stage, mode, "pass", len(passed), "refuse", len(refused), dict(hits), rc, flush=True)
    table(report / (stage + "-details.tsv"), "stage mode root input method il position target diagnostic", details)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--priority", type=Path, required=True, help="Frozen seventh-batch capture/priority")
    parser.add_argument("--runtime", type=Path, required=True)
    for stage in ("baseline", "prefer", "removed"):
        parser.add_argument("--" + stage, type=Path, help="Directory containing both hosts")
    parser.add_argument("--out", type=Path, required=True, help="New evidence directory")
    parser.add_argument("--replay", type=Path, help="Read prior per-stage folders instead of launching hosts")
    args = parser.parse_args()
    stages = {name: getattr(args, name).resolve() for name in ("baseline", "prefer", "removed") if getattr(args, name)}
    require(stages and len(set(stages.values())) == len(stages), "specify distinct host pairs")
    out, runtime, capture = args.out.resolve(), args.runtime.resolve(), args.priority.resolve()
    for f, digest in RUNTIME.items():
        require(sha(runtime / f) == digest, "wrong framework image " + f)
    out.mkdir(parents=True)
    cases, visits, sites, prior = select(capture, out)
    traces = reference(capture, cases, sites)
    results, artifacts = [], {}
    for stage, hosts in stages.items():
        folder = (args.replay.resolve() if args.replay else out) / stage
        if not args.replay:
            folder.mkdir()
            (folder / "batch.tsv").write_bytes((out / "batch.tsv").read_bytes())
            record(hosts, capture, runtime, folder)
        results.extend(inspect(stage, hosts, capture, runtime, folder, out, cases, visits, sites, prior, traces))
        artifacts.update((stage + "/" + p.name, sha(p)) for p in sorted(folder.iterdir()) if p.is_file())
    table(out / "matrix.tsv", "stage mode passed_roots passed_rows rejected_rows signed_target prior_linked scalar_rejection dispatch_rows managed_rows signed_direct signed_events", results)
    records = {**FROZEN, **RUNTIME, **artifacts}
    files = sorted(p for p in out.iterdir() if p.is_file())
    records.update(("report/" + f.name, sha(f)) for f in files)
    records[Path(__file__).name] = sha(Path(__file__))
    (out / "results.sha256").write_text("".join(f"{digest}  {name}\n" for name, digest in records.items()),
                                       encoding="utf-8", newline="\n")
    print(f"PASS {len(stages)} variants, {len(results)} load scenarios, both hosts")


if __name__ == "__main__":
    main()

