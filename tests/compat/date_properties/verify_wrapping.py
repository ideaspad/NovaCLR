"""TASK-042, TASK-031. TimeOnly arithmetic with a writable Int32 output.

python -B tests/compat/date_properties/verify_wrapping.py --hosts HOSTS --out NEW [--baseline OLD]
Use the Windows x64 SDK, runtime, priority_plain and bcl_audit_host pinned by verify.py.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, verify_trace

PUBLIC = {"System.TimeOnly::Add", "System.TimeOnly::AddHours", "System.TimeOnly::AddMinutes"}
OVERLOADS = {"060024D1", "060024D3", "060024D5"}
HELPERS = {
    ("0600251F", "System.TimeSpan::get_Ticks"): 25,
    ("060024CF", "System.TimeOnly::AddTicks"): 65,
    ("0600064D", "System.Math::DivRem"): 65,
    ("06002A7F", "System.ValueTuple`2::.ctor"): 65,
    ("060024C6", "System.TimeOnly::.ctor"): 65,
    ("060024CD", "System.TimeOnly::get_Ticks"): 40,
}


def check_trace(dll, sites, events):
    report = verify_trace(dll, sites, events, public=PUBLIC, nested=HELPERS)
    require(report["getter_calls"] == 65 and report["public_getters"] == 3 and
            report["enters"] == report["getter_calls"] + sum(HELPERS.values()) and
            not report["services"], "unexpected arithmetic dispatch")
    caller = digest(dll)
    setup = Counter((row[2], row[6], row[7]) for row in events[1]
                    if row[1] == caller and row[-1] == "enter" and row[7].endswith("::.ctor"))
    require(report["setup_constructors"] == 85 and setup == {
        ("06000001", "060024C5", "System.TimeOnly::.ctor"): 60,
        ("06000002", "0600251A", "System.TimeSpan::.ctor"): 25,
    }, "clock or duration preparation mismatch")
    edges = Counter(tuple(row[2:5]) + (row[6],) for row in events[1]
                    if row[1] == CORE and row[-1] == "enter")
    require(edges == {
        ("060024D1", "IL_0003", "0600251F", "0600251F"): 25,
        ("060024D1", "IL_0009", "060024CF", "060024CF"): 25,
        ("060024D3", "IL_000E", "060024CF", "060024CF"): 20,
        ("060024D5", "IL_000E", "060024CF", "060024CF"): 20,
        ("060024CF", "IL_000A", "0600064D", "0600064D"): 65,
        ("0600064D", "IL_000A", "0A000158", "06002A7F"): 65,
        ("060024CF", "IL_005F", "060024C6", "060024C6"): 65,
    }, "missing or altered wrapped-clock call edge")
    return report


def reject_changes(hosts, dll, cases, sites, facade, core):
    # Keep the unsupported controls local to NovaCLR. The Microsoft process
    # only executes the unmodified input and its original implementation.
    named = next(bytes.fromhex(row[6]) for row in sites if row[0] == "HourDays")
    require(named[-2:] == bytes([0x10, 8]) and len(named) < 128, "wrong output signature")
    original = bytes([len(named)]) + named
    wrong = dll.parent / "unsigned-output.dll"
    try:
        image = dll.read_bytes()
        require(image.count(original) == 1, "ambiguous caller control")
        wrong.write_bytes(image.replace(original, original[:-1] + bytes([9])))
        run(hosts, wrong, "wrong-out", [cases["HourDays"]], [facade, core], reject=5)
    finally:
        wrong.unlink(missing_ok=True)

    changes = (
        # DivRem(Int64,Int64) cannot construct or read the closed UInt32 pair.
        ("wrong-pair", "DeltaDays", "02035B0A060206035A59735801000A2A", "735801000A", "73FA00000A", 5),
        ("wrong-field", "MinuteDays", "7BC109000A0A7BC209000A", "7BC109000A", "7BFB00000A", 5),
        # Clear Param.Out for AddTicks(..., out int) without touching its signature.
        ("direction", "DeltaDays", "00000100A340070000000100A34007000200020078A60700",
         "0200020078A60700", "0000020078A60700", 5),
        # No address-of-byref or unassigned out parameter may reach execution.
        ("wrong-span", "DeltaDays", "0F01281F2500060428CF240006", "0F01", "0F02", 5),
        ("no-store", "HourDays", "040669540773C62400062A", "04066954", "00000000", 3),
        ("no-forward", "MinuteDays", "02032300000000A3E1C1415A6A0428CF2400062A", "0428CF240006", "0028CE240006", 3),
    )
    image = core.read_bytes()
    clone = dll.parent / "changed.dll"
    try:
        for label, name, source, old, new, status in changes:
            before = bytes.fromhex(source)
            after = before.replace(bytes.fromhex(old), bytes.fromhex(new))
            require(len(before) == len(after) and before != after and image.count(before) == 1, label)
            clone.write_bytes(image.replace(before, after))
            run(hosts, dll, label, [cases[name]], [facade, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(dep) for dep in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="TimeWrapping", methods=12, site_count=13,
                                 public=PUBLIC, sweep=False)
    require({row[4] for row in sites} == OVERLOADS, "wrong TimeOnly constructor or method")
    require(cases["DeltaDays"].split("\t")[2:] == ["0", "1", "-1", "-10675199", "10675199"],
            "incorrect reference for negative or overflowing offsets")
    keys = ("Reuse", "ArrayDestination", "AliasArgument")
    subset = [cases[key] for key in keys]
    if opts.baseline:
        prior = opts.baseline.resolve()
        before = run(prior, dll, "before", subset, deps)
        report = verify_trace(dll, [s for s in sites if s[0] in keys], before, legacy=True, public=PUBLIC)
        require(report["enters"] == 10 and not report["getter_calls"], "unexpected prior dispatch")
        failed = [row for name, row in cases.items() if name not in keys]
        run(prior, dll, "unassigned", failed, deps, reject=3)
        require((out / "unassigned.log").read_text(encoding="ascii").count("unassigned out parameter") == 45,
                "baseline failed for an unrelated reason")
        print("PASS 20 prior native calls and 45 prior unassigned out diagnostics")
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    audit = run(hosts, dll, "audit", cases.values(), deps)
    trace = check_trace(dll, sites, audit)
    print("PASS 60 inputs, 65 direct entries and", trace["enters"], "managed entries and returns")
    run(hosts, dll, "missing", subset, deps[:1], reject=5)
    run(hosts, dll, "duplicate", subset, [*deps, deps[1]], reject=5)
    reject_changes(hosts, dll, cases, sites, *deps)
    require([digest(dep) for dep in deps] == [FACADE, CORE], "changed original implementation")
    recovery = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(check_trace(dll, sites, recovery) == trace and recovery == audit, "changed trace after rejection")
    print("PASS 65 pre-dispatch rejections and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
