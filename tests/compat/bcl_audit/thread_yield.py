"""Verify original Thread.Yield and Thread.Sleep wrappers on Windows x64.

python -B thread_yield.py --runtime FX --hosts HOSTS --context thread_yield_context.exe
                          --source ThreadYield.cs --out NEW [--baseline OLD_HOSTS]
Use one build for the typed context probe and both hosts. Never run the
blocking negative entries on a runtime that allows indefinite sleeps.
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from exit_code import service_opcode
from migration import ROOT, require
from scalar_cases import framework
from thread_id import THREAD, changed

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image

HERE = Path(__file__).resolve().parent
NAMES = ("YieldOnly", "SleepZero", "Mixed", "Negative", "Duration", "DurationRange")
BLOCKED = ("Blocked", "BlockedDuration")
YIELD, SLEEP, DURATION = "06003E6F", "06003EAA", "06003ED0"
SWITCH, ZERO, TO_MS = "06003E6E", "06003E69", "06003F19"
LESS, GREATER, INT32_COMPARE, INT64_COMPARE = "06000CB7", "06000CB5", "0600165A", "060016EC"


def prepare(runtime, out, source):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    caller = out / "ThreadYield.dll"
    subprocess.run([dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
                    "/target:exe", "/langversion:14", "/out:" + str(caller),
                    *["/r:" + str(p) for p in sorted(ref.glob("*.dll"))], source],
                   cwd=out, timeout=120, check=True)
    config = {"runtimeOptions": {"tfm": "net10.0",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    reference = subprocess.check_output([dotnet, "exec", "--fx-version", "10.0.14", caller],
                                        cwd=out, timeout=90)
    (out / "reference.tsv").write_bytes(reference)
    rows = [line.split("\t") for line in reference.decode().splitlines()]
    require(tuple(row[:2] for row in rows) == tuple(["Entry", name] for name in NAMES), "reference rows")
    selected = {row[1]: tuple(map(int, row[2:])) for row in rows}
    require(all(values == INPUTS for values in selected.values()), "reference scheduling semantics")
    return caller, selected


def wrong_signatures(path, out):
    data = bytearray(path.read_bytes())
    targets = set()
    with closing(Image(path, digest(path))) as image:
        for row in range(1, image.counts[10] + 1):
            _, name, blob = image.row(10, row)
            if image.string(name) not in ("Yield", "Sleep"):
                continue
            sig = image.blob(blob)
            offset = image.streams["#Blob"][0] + blob + 1
            if sig == bytes.fromhex("000002"):
                data[offset + 2] = 8  # Boolean to Int32
                targets.add(YIELD)
            elif sig == bytes.fromhex("00010108"):
                data[offset + 3] = 9  # Int32 to UInt32
                targets.add(SLEEP)
            elif sig.startswith(bytes.fromhex("00010111")):
                data[offset + 3] = 0x12  # value type to class
                targets.add(DURATION)
    require(targets == {YIELD, SLEEP, DURATION}, "incomplete MemberRef mutation")
    copy = out / "wrong-signatures.dll"
    copy.write_bytes(data)
    return copy


def check_definitions(core):
    with closing(Image(core, CORE)) as image:
        for token, name, sig, code in (
            (YIELD, "Yield", "000002", "286e3e000616fe032a"),
            (SLEEP, "Sleep", "00010108", "021572b3070070283400002b0228693e00062a"),
            (DURATION, "Sleep", "0001011187a4", "0228193f000628aa3e00062a"),
        ):
            method = image.method(token)
            require((method.full_name, method.signature.hex(), method.code.hex()) ==
                    ("System.Threading.Thread::" + name, sig, code), "original Thread IL")
        imports = {}
        for i in range(1, image.counts[28] + 1):
            flags, member, name, lib = image.row(28, i)
            token = f"06{member >> 1:06X}"
            if member & 1 and token in (SWITCH, ZERO):
                require(flags == 0x101 and image.string(image.row(26, lib)[0]) == "QCall" and
                        token not in imports, "unexpected QCall")
                imports[token] = image.string(name)
        require(imports == {SWITCH: "ThreadNative_YieldThread", ZERO: "ThreadNative_Sleep"}, "QCall names")
        for token, sig in ((SWITCH, "0000111c"), (ZERO, "00010108")):
            m = image.method(token)
            require((m.impl, m.flags, m.rva, m.signature.hex()) == (0x80, 0x2091, 0, sig), "QCall signature")
        require(image.type_name(7) == "Interop+BOOL", "YieldInternal return type")


def check_trace(caller, core, raw, events):
    # Reconstruct the exact nested calls, including constrained CompareTo
    # dispatch and the unwind through the managed range guard.
    expected = []
    seen = Counter()
    direct = {"get_CurrentManagedThreadId": (service_opcode("LinkedCurrentManagedThreadId"), "06000548"),
              "Collect": (service_opcode("GCCollect"), "00000000")}
    with closing(Image(caller, digest(caller))) as app, closing(Image(core, CORE)) as bcl:
        def record(source, pos, operand, callee, event):
            site = f"IL_{pos:04X}"
            if event != "throw":
                _, (name, _, _) = bcl.site(source, site, operand)
                require(name == bcl.method(callee).name, "managed operand")
            expected.append([entry, CORE, source, site, operand, CORE, callee, bcl.method(callee).full_name, event])

        def guard(source, pos, operand, upper, fail):
            check = GREATER if upper else LESS
            compare = INT32_COMPARE if source == SLEEP else INT64_COMPARE
            record(source, pos, operand, check, "enter")
            for event in ("enter", "return"):
                record(check, 3, "0A00013C", compare, event)
            if fail:
                spec, throw, resource = (("2B000218", "06000CAA", "0600217C") if upper else
                                         ("2B00021A", "06000CAC", "0600217E"))
                record(check, 20, spec, throw, "enter")
                record(throw, 7, resource, resource, "enter")
                record(resource, 5, "06001F56", "06001F56", "service")
                record(throw, 7, resource, resource, "return")
                record(throw, 25, "06001F59", "06001F59", "service")
                record(throw, 30, "06000CA2", "06000CA2", "service")
                record(throw, 35, "00000000", throw, "throw")
                record(check, 20, spec, throw, "unwind")
            record(source, pos, operand, check, "unwind" if fail else "return")

        records = iter(raw)
        for row in records:
            owner, site, op, operand, entry, token = row
            _, (name, signature, closed) = app.site(token, site, operand)
            require(owner == entry == app.method(token).full_name and not closed, "caller identity")
            blocked = name == "Sleep" and entry.split("::")[1] in BLOCKED
            dispatch = None if blocked else next(records)
            if name in direct:
                require(op == "28" and dispatch == [owner, site, *direct[name], entry, token], name)
                seen[name] += 1
                continue
            if name == ".ctor":
                target = "0600251A"
                require(op == "73" and signature == "2001010a", "TimeSpan ticks constructor")
            elif name == "Yield":
                target = YIELD
                require(op == "28" and signature == "000002", "Yield signature")
            else:
                require(name == "Sleep" and op == "28" and
                        (signature == "00010108" or signature.startswith("00010111")), "Sleep signature")
                target = SLEEP if signature == "00010108" else DURATION
            label = bcl.method(target).full_name
            unwinds = name == "Sleep" and entry in ("Entry::Negative", "Entry::DurationRange")
            if not blocked:
                code = "20001" if unwinds else "20000"
                require(dispatch == [label, site, code, target, entry, token], f"wrong managed dispatch {dispatch}")
            edge = [entry, app.sha, token, site, operand, CORE, target, label]
            expected.append([*edge, "enter"])
            seen[target] += 1
            if target == YIELD:
                record(YIELD, 0, SWITCH, SWITCH, "service")
            if target == DURATION:
                record(DURATION, 1, TO_MS, TO_MS, "enter")
                for event in ("enter", "return"):
                    record(TO_MS, 2, "06002529", "06002529", event)
                bad = entry == "Entry::DurationRange"
                lower = False
                if bad:
                    lower = INPUTS[seen[entry]] < 0
                    seen[entry] += 1
                guard(TO_MS, 16, "2B000A7D", False, lower)
                if not lower:
                    guard(TO_MS, 33, "2B00016F", True, bad)
                record(DURATION, 1, TO_MS, TO_MS, "unwind" if bad else "return")
                if bad:
                    expected.append([*edge, "unwind"])
                    continue
                record(DURATION, 6, SLEEP, SLEEP, "enter")
            if target in (SLEEP, DURATION):
                negative = entry == "Entry::Negative"
                guard(SLEEP, 7, "2B000034", False, negative)
                if negative:
                    expected.append([*edge, "unwind"])
                    continue
                if blocked:
                    continue  # No service and no normal return on unsupported blocking waits.
                record(SLEEP, 13, ZERO, ZERO, "service")
                if target == DURATION:
                    record(DURATION, 6, SLEEP, SLEEP, "return")
            expected.append([*edge, "return"])
    require(seen == {YIELD: 15, SLEEP: 20, DURATION: 15, "0600251A": 15,
                     "Entry::DurationRange": 5, "Collect": 5, "get_CurrentManagedThreadId": 10}, "dispatch totals")
    require(len(events) == len(expected), "wrong managed event count")
    for i, (actual, wanted) in enumerate(zip(events, expected)):
        require(actual == wanted, f"managed event {i} {actual} expected {wanted}")


def exercise(hosts, out, tag, images, caller, selected, *, reject=False):
    results, raw, path = invoke(hosts, out, tag, images, caller, selected)
    for name, values in selected.items():
        route = "reject" if reject or name in BLOCKED else "linked"
        expected = answers(name, values, route)
        require([results[name, x] for x in INPUTS] == expected, f"{tag} {name} result or sentinel")
    events = [line.split("\t") for line in path.read_text().splitlines()]
    if reject:
        require(not raw and not events, tag + " dispatched before rejection")
    else:
        check_trace(caller, next(p for p in images if p.name == "System.Private.CoreLib.dll"), raw, events)
        log = (out / (tag + ".priority_plain.log")).read_text()
        require(log.count("0x06003EAA IL_000D: blocking Thread.Sleep requires a scheduler") ==
                len(BLOCKED) * len(INPUTS), "wrong blocking boundary")
    return raw, events


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "context", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=HERE / "ThreadYield.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    out, hosts, runtime = args.out.resolve(), args.hosts.resolve(), args.runtime.resolve()
    out.mkdir(parents=True)
    caller, selected = prepare(runtime, out, args.source.resolve())
    selected.update({name: INPUTS for name in BLOCKED})
    facade, core = framework(runtime)
    thread = runtime / "System.Threading.Thread.dll"
    require(digest(thread) == THREAD, "Thread facade")
    check_definitions(core)
    images = [facade, core, thread]
    if args.baseline:
        exercise(args.baseline.resolve(), out, "baseline", images, caller, selected, reject=True)
    normal = exercise(hosts, out, "linked", images, caller, selected)
    subprocess.run([args.context.resolve(), caller, *images], cwd=out, check=True, timeout=120)
    sample = {key: selected[key] for key in ("YieldOnly", "SleepZero", "Duration")}
    duration = {"Duration": selected["Duration"]}
    for tag, deps, app, rows in (
        ("standalone", [], caller, sample),
        ("missing-core", [facade, thread], caller, sample),
        ("missing-thread", [facade, core], caller, sample),
        ("missing-runtime", [core, thread], caller, duration),
        ("duplicate-core", [*images, core], caller, sample),
        ("changed-core", [facade, changed(core, out), thread], caller, sample),
        ("changed-thread", [facade, core, changed(thread, out)], caller, sample),
        ("changed-runtime", [changed(facade, out), core, thread], caller, duration),
        ("wrong-signatures", images, wrong_signatures(caller, out), sample),
    ):
        exercise(hosts, out, tag, deps, app, rows, reject=True)
    require(exercise(hosts, out, "reverse", images[::-1], caller, selected) == normal, "load order")
    print(f"PASS Thread scheduling, {len(normal[0])} dispatch and {len(normal[1])} managed events per order")


if __name__ == "__main__":
    main()
