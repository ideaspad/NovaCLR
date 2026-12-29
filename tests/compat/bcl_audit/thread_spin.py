"""Verify original Thread.SpinWait and LongSpinWait wrappers on Windows x64.

python -B thread_spin.py --runtime FX --hosts HOSTS --context thread_spin_context.exe
                          --source ThreadSpin.cs --out NEW [--baseline OLD_HOSTS]
Use the same build for the typed probe and both hosts.
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import ROOT, require
from scalar_cases import framework
from thread_id import THREAD, changed

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image

HERE = Path(__file__).resolve().parent
NAMES = ("Short", "Boundary", "Mixed", "Canceled")
SPIN, LONG, SHORT_CALL, LONG_CALL = "06003E6D", "06003E6C", "06003E6A", "06003E6B"


def prepare(runtime, out, source):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    caller = out / "ThreadSpin.dll"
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


def definitions(path):
    with closing(Image(path, CORE)) as image:
        expected = {
            SPIN: ("SpinWait", 0, 0x96, "0220000400002f0702286a3e00062a02286c3e00062a"),
            LONG: ("LongSpinWait", 8, 0x91, "02286b3e00062a"),
            SHORT_CALL: ("SpinWaitInternal", 0x80, 0x2091, ""),
            LONG_CALL: ("LongSpinWaitInternal", 0x80, 0x2091, ""),
        }
        for token, (name, impl, flags, code) in expected.items():
            method = image.method(token)
            require((method.full_name, method.impl, method.flags, method.signature.hex(), method.code.hex()) ==
                    ("System.Threading.Thread::" + name, impl, flags, "00010108", code), "SpinWait definition")
            require(bool(method.rva) == bool(code), "incorrect IL or QCall body")
        imports = []
        for row in range(1, image.counts[28] + 1):
            flags, member, name, lib = image.row(28, row)
            token = f"06{member >> 1:06X}"
            if member & 1 and token in (SHORT_CALL, LONG_CALL):
                require((flags, image.string(name), image.string(image.row(26, lib)[0])) ==
                        (0x101, "ThreadNative_SpinWait", "QCall"), "SpinWait import")
                imports.append(token)
        require(sorted(imports) == [SHORT_CALL, LONG_CALL], "incomplete spin imports")


def wrong_signature(path, out):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as app:
        rows = [app.row(10, n) for n in range(1, app.counts[10] + 1)]
        (blob,) = [sig for _, name, sig in rows if app.string(name) == "SpinWait"]
        require(app.blob(blob).hex() == "00010108", "original SpinWait signature")
        data[app.streams["#Blob"][0] + blob + 4] = 9  # UInt32 has the same evaluation-stack type.
    copy = out / "wrong-signature.dll"
    copy.write_bytes(data)
    return copy


def check_trace(caller, core, raw, events):
    expected = []
    counts = Counter()
    with closing(Image(caller, digest(caller))) as app, closing(Image(core, CORE)) as bcl:
        def record(source, site, target, event):
            _, (called, sig, closed) = bcl.site(source, site, target)
            callee = bcl.method(target)
            require((called, sig, closed) == (callee.name, "00010108", ""), "nested spin target")
            expected.append([entry, CORE, source, site, target, CORE, target, callee.full_name, event])

        for index, (owner, site, op, operand, entry, token) in enumerate(raw):
            if op != "28" or not operand.startswith("0A"):
                continue
            _, (name, signature, closed) = app.site(token, site, operand)
            if name != "SpinWait":
                continue
            require(owner == entry == app.method(token).full_name and not closed and signature == "00010108",
                    "caller, specialization or signature")
            number = counts[entry]
            counts[entry] += 1
            # The five ABI rows use INPUTS in order. Mixed calls long then short.
            large = (entry == "Entry::Boundary" and INPUTS[number] >= 0 or
                     entry == "Entry::Mixed" and number % 2 == 0 or entry == "Entry::Canceled")
            exhausted = entry == "Entry::Direct" and INPUTS[number] == 2147483647
            method = bcl.method(SPIN).full_name
            edge = [entry, app.sha, token, site, operand, CORE, SPIN, method]
            expected.append([*edge, "enter"])
            if exhausted or large:
                record(SPIN, "IL_0010", LONG, "enter")
                if exhausted:
                    continue  # No QCall or managed return after budget refusal.
                record(LONG, "IL_0001", LONG_CALL, "service")
                record(SPIN, "IL_0010", LONG, "return")
            else:
                record(SPIN, "IL_0009", SHORT_CALL, "service")
            expected.append([*edge, "return"])
            require(raw[index + 1] == [method, site, "20000", SPIN, entry, token], "wrong public dispatch")
    require(counts == {"Entry::" + name: 10 if name == "Mixed" else 5 for name in (*NAMES, "Direct")},
            "incomplete caller dispatch")
    spin_tokens = {SPIN, LONG, SHORT_CALL, LONG_CALL}
    actual = [row for row in events if row[2] in spin_tokens or row[6] in spin_tokens]
    require(len(actual) == len(expected), "spin trace count")
    for i, (observed, wanted) in enumerate(zip(actual, expected)):
        require(observed == wanted, f"wrong SpinWait event {i} {observed} expected {wanted}")
    # Mixed also passes through the earlier Yield and Sleep(0) wrappers.
    calls = Counter(row[6] for row in events if row[8] == "service")
    require(calls[SHORT_CALL] == 16 and calls[LONG_CALL] == 13 and
            calls["06003E6E"] == calls["06003E69"] == 5, "scheduling service totals")


def exercise(hosts, out, label, images, caller, selected, *, reject=False):
    results, raw, path = invoke(hosts, out, label, images, caller, selected)
    for name, values in selected.items():
        expected = answers(name, values, "reject" if reject else "linked")
        if name == "Direct" and not reject:
            expected[-1] = (-2147483648, 7)
        require([results[name, x] for x in INPUTS] == expected, f"{label} {name} status or sentinel")
    events = [line.split("\t") for line in path.read_text().splitlines()]
    if reject:
        require(not raw and not events, label + " dispatched before rejection")
    else:
        check_trace(caller, next(p for p in images if p.name == "System.Private.CoreLib.dll"), raw, events)
        log = (out / (label + ".priority_plain.log")).read_text()
        require(log.count("0x06003E6C IL_0001: thread spin budget") == 1, "wrong spin limit site")
    return raw, events


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "context", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE / "ThreadSpin.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    hosts, runtime, out = args.hosts.resolve(), args.runtime.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    caller, selected = prepare(runtime, out, args.source.resolve())
    selected["Direct"] = INPUTS
    facade, core = framework(runtime)
    thread = runtime / "System.Threading.Thread.dll"
    require(digest(thread) == THREAD, "Thread facade")
    definitions(core)
    images = [facade, core, thread]
    if args.baseline:
        exercise(args.baseline.resolve(), out, "baseline", images, caller, selected, reject=True)
    normal = exercise(hosts, out, "linked", images, caller, selected)
    subprocess.run([args.context.resolve(), caller, *images], cwd=out, timeout=120, check=True)
    sample = {key: selected[key] for key in ("Short", "Boundary")}
    for label, deps, image in (
        ("standalone", [], caller),
        ("missing-core", [facade, thread], caller),
        ("missing-thread", [facade, core], caller),
        ("duplicate-core", [*images, core], caller),
        ("changed-core", [facade, changed(core, out), thread], caller),
        ("changed-thread", [facade, core, changed(thread, out)], caller),
        ("wrong-signature", images, wrong_signature(caller, out)),
    ):
        exercise(hosts, out, label, deps, image, sample, reject=True)
    require(exercise(hosts, out, "reverse", images[::-1], caller, selected) == normal, "load order")
    print(f"PASS Thread.SpinWait, {len(normal[0])} dispatch and {len(normal[1])} managed events per order")


if __name__ == "__main__":
    main()
