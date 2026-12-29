"""Exercise the DateTime value slots shared by DateOnly and TimeOnly conversions.

python -B tests/compat/date_properties/verify_conversion.py --hosts HOSTS --out NEW [--baseline Z131]
Use the same x64 SDK 10.0.403, 10.0.14 runtime and host pair as verify.py.
"""
import argparse
import json
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, SDK, build, digest, require, run, separate_constructors, verify_trace

PUBLIC = {"System.DateOnly::FromDateTime", "System.TimeOnly::FromDateTime", "System.DateOnly::ToDateTime"}
NESTED = {
    # The application compares converted values in the same call graph.
    ("0600106D", "System.DateOnly::op_Equality"): 15,
    ("060024D7", "System.TimeOnly::op_Equality"): 10,
    ("0600105C", "System.DateOnly::DayNumberFromDateTime"): 25,
    ("06001105", "System.DateTime::get_Ticks"): 25,
    ("0600105E", "System.DateOnly::.ctor"): 25,
    ("06001106", "System.DateTime::get_TimeOfDay"): 20,
    ("060010CC", "System.DateTime::get_UTicks"): 20,
    ("0600251A", "System.TimeSpan::.ctor"): 20,
    ("0600251F", "System.TimeSpan::get_Ticks"): 20,
    ("060024C6", "System.TimeOnly::.ctor"): 20,
    ("060024CD", "System.TimeOnly::get_Ticks"): 25,
    ("060010AE", "System.DateTime::CreateUnchecked"): 25,
    ("060010AD", "System.DateTime::.ctor"): 25,
}


def audit(dll, sites, events, legacy=False):
    report = verify_trace(dll, sites, events, public=PUBLIC, nested=NESTED, legacy=legacy)
    report["conversions"] = report.pop("public_getters")
    report["direct_calls"] = report.pop("getter_calls")
    expected = 0 if legacy else sum(NESTED.values()) + 5 * len(sites)
    require(report["enters"] == expected and not report["services"], "unexpected entry or service")
    return report


def reject_invalid_images(hosts, dll, cases, sites, runtime, core):
    # Runtime signatures and application signatures use distinct TypeDef and
    # TypeRef coded tokens. Change one side only, keeping the encoded widths.
    keys = ("ExtractDay", "ExtractClock", "Combine")
    slots = {s[0]: bytes.fromhex(s[6]) for s in sites if s[0] in keys}
    require(set(slots) == set(keys) and all(len(sig) == 6 and sig[1:3] == b"\x01\x11" and
            sig[4] == 0x11 for sig in slots.values()), "caller signature inventory")
    day, combine = slots["ExtractDay"], slots["Combine"]
    caller_changes = (
        ("arg", "ExtractDay", day[:4] + combine[4:]),
        ("result", "ExtractClock", day),
        ("source", "Combine", combine[:4] + day[4:]),
    )
    clock_body = bytes.fromhex("0F0028061100060A1200281F25000673C62400062A")
    combine_body = bytes.fromhex("027BEE0300046E2100C0692AC90000005A0F0128CD2400065828AE1000062A")
    core_changes = (
        ("local", bytes.fromhex("0507011187A4"), bytes.fromhex("05070111845C"), "ExtractClock", 5),
        ("arg-address", clock_body, clock_body.replace(b"\x0F\x00", b"\x0F\x01"), "ExtractClock", 3),
        ("local-address", clock_body, clock_body.replace(b"\x12\x00", b"\x12\x01"), "ExtractClock", 3),
        ("borrow", clock_body, clock_body.replace(b"\x1F\x25", b"\x05\x11"), "ExtractClock", 3),
        ("receiver", combine_body, combine_body.replace(b"\x0F\x01", b"\x0F\x00"), "Combine", 5),
        ("target", combine_body, combine_body.replace(b"\xCD\x24", b"\x05\x11"), "Combine", 3),
        ("helper", bytes.fromhex("0600010911845C"), bytes.fromhex("06000109118798"), "ExtractDay", 5),
        ("constructor", bytes.fromhex("02285C100006735E1000062A"), bytes.fromhex("02285C10000673C62400062A"),
         "ExtractDay", 5),
    )
    clone = dll.parent / "altered.dll"
    app, image = dll.read_bytes(), core.read_bytes()
    try:
        for label, name, change in caller_changes:
            expected = b"\x06" + slots[name]
            require(app.count(expected) == 1 and slots[name] != change, "ambiguous caller change " + label)
            clone.write_bytes(app.replace(expected, b"\x06" + change))
            run(hosts, clone, label, [cases[name]], [runtime, core], reject=5)
        for label, old, new, name, status in core_changes:
            require(image.count(old) == 1 and len(old) == len(new) and old != new, "ambiguous change " + label)
            clone.write_bytes(image.replace(old, new))
            run(hosts, dll, label, [cases[name]], [runtime, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)
    return (len(caller_changes) + len(core_changes)) * 5


def check_faults(hosts, dll, cases, sites, runtime, core):
    # In a separate clone change only the divisor of DayNumberFromDateTime.
    # The reference process and the ordinary trace always use the untouched file.
    source = bytes.fromhex("0F0028051100062100C0692AC90000005C6D2A")
    image = core.read_bytes()
    require(image.count(source) == 1, "ambiguous date divisor")
    clone = dll.parent / "fault-control.dll"
    clone.write_bytes(image.replace(source, source[:8] + bytes(8) + source[16:]))
    altered, caller = digest(clone), digest(dll)
    require(altered != CORE, "unexpected unmodified fault image")
    try:
        for name, caught in (("ExtractDay", False), ("Recover", True)):
            label = "caught" if caught else "uncaught"
            target = next(s for s in sites if s[0] == name)
            expected = "\t".join(cases[name].split("\t")[:2] + ["2"] * 5) if caught else cases[name]
            origin = None if caught else (
                "System.DivideByZeroException [DateConversion.dll!DateConversion.ExtractDay] "
                "origin=0x0600105C IL_0010 [System.Private.CoreLib.dll!System.DateOnly.DayNumberFromDateTime]")
            captured = run(hosts, dll, label, [expected], [runtime, clone], fault=origin)
            (raw, events), setup = separate_constructors(dll, captured, altered)
            require([group[0][6] for group in setup] == (["060010AF", "060024C5"] if caught else ["060010AF"]) * 5
                    and all(group[-1][-1] == "return" for group in setup), "wrong constructor sequence")
            root = ["DateConversion::" + name, caller, *target[1:4], altered, *target[4:6]]
            helper = [root[0], altered, root[6], "IL_0001", "0600105C", altered, "0600105C",
                      "System.DateOnly::DayNumberFromDateTime"]
            ticks = [root[0], altered, helper[6], "IL_0002", "06001105", altered, "06001105",
                     "System.DateTime::get_Ticks"]
            thrown = [root[0], altered, helper[6], "IL_0010", "00000000", altered, helper[6], helper[7]]
            prefix = [root + ["enter"], helper + ["enter"], ticks + ["enter"], ticks + ["return"],
                      thrown + ["throw"], helper + ["unwind"], root + ["unwind"]]
            stride = len(prefix) + (14 if caught else 0)
            require(len(events) == stride * 5, label + " frame count")
            for start in range(0, len(events), stride):
                require(events[start:start + len(prefix)] == prefix, label + " exception origin or unwind")
                stack, entered = [], []
                for row in events[start + len(prefix):start + stride]:
                    require(len(row) == 9 and row[0] == root[0] and row[5] == altered, "wrong recovery image")
                    if row[-1] == "enter":
                        require(row[1] == (altered if stack else caller) and
                                row[2] == (stack[-1][6] if stack else root[2]), "wrong recovery caller")
                        stack.append(row[:-1])
                        entered.append(row[6])
                    else:
                        require(row[-1] == "return" and stack and stack.pop() == row[:-1], "recovery return")
                if caught:
                    require(not stack and entered == ["060024E3", "06001106", "060010CC", "0600251A",
                                                      "0600251F", "060024C6", "060024D7"],
                            "missing conversion or comparison after catch")
            dispatch = [("06001076", "20001")]
            if caught:
                dispatch.extend([("060024E3", "20000"), ("060024D7", "20000")])
            require([(row[3], row[2]) for row in raw if row[2] in ("20000", "20001")] == dispatch * 5,
                    label + " outer dispatch")
    finally:
        clone.unlink(missing_ok=True)
    return {"altered_image": altered, "caught": 5, "uncaught": 5}


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    runtime, core = fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"
    require(digest(runtime) == FACADE and digest(core) == CORE, "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, sweep = build(dotnet, out, fixture="DateConversion", methods=8, site_count=14, public=PUBLIC)
    for name in ("ExtractDay", "ExtractClock", "Combine", "RoundTrip", "Reassign", "Recover"):
        require(cases[name].split("\t")[2:] == ["1"] * 5, "reference invariant " + name)
    report = {"caller": digest(dll), "core": CORE, "runtime": FACADE, "sdk": SDK, "patch": PATCH,
              "audit": digest(hosts / "bcl_audit_host.exe"), "plain": digest(hosts / "priority_plain.exe")}
    deps = [runtime, core]
    if opts.baseline:
        old = opts.baseline.resolve()
        report["baseline_host"] = digest(old / "bcl_audit_host.exe")
        report["baseline"] = audit(dll, sites, run(old, dll, "old", cases.values(), deps), legacy=True)
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    run(hosts, dll, "years", sweep, deps, plain=True)
    trace = audit(dll, sites, run(hosts, dll, "audit", cases.values(), deps))
    report["candidate"] = trace
    keys = ("ExtractDay", "ExtractClock", "Combine")
    subset = [cases[k] for k in keys]
    fallback = run(hosts, dll, "no-facade", subset, [])
    require(fallback[0] and not fallback[1], "no dependencies must not claim original execution")
    audit(dll, [s for s in sites if s[0] in keys], fallback, legacy=True)
    run(hosts, dll, "missing", subset, [runtime], reject=5)
    run(hosts, dll, "duplicate", subset, [runtime, core, core], reject=5)
    report["rejected_inputs"] = 10 * len(keys) + reject_invalid_images(hosts, dll, cases, sites, runtime, core)
    report["fault_control"] = check_faults(hosts, dll, cases, sites, runtime, core)
    require(digest(core) == CORE and digest(dll) == report["caller"], "source changed")
    again = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(audit(dll, sites, again) == trace, "reverse dependency order")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("PASS 8 methods, 40 inputs, 9999 years,", report["rejected_inputs"], "rejections, reverse-order recovery")
    print("PASS", trace["conversions"], "conversions,", trace["direct_calls"], "root entries,",
          trace["enters"], "total managed entries,", trace["returns"], "returns")
    print("PASS 5 caught and 5 uncaught divide-by-zero controls on an altered image")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
