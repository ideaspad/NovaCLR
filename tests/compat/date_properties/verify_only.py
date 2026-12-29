"""TASK-042. Verify the DateOnly and TimeOnly managed instance methods.

python -B tests/compat/date_properties/verify_only.py --hosts HOSTS --out NEW [--baseline Z97]
Use a fresh output directory and the same host pair, SDK and runtime as verify.py.
"""
import argparse
import json
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, SDK, build, digest, require, run, separate_constructors, verify_trace

DATE = "Year Month Day DayOfYear DayNumber DayOfWeek"
CLOCK = "Hour Minute Second Millisecond Microsecond Nanosecond Ticks"
PUBLIC = {"System.DateOnly::get_" + prop for prop in DATE.split()}
PUBLIC.update("System.TimeOnly::get_" + prop for prop in CLOCK.split())
PUBLIC.add("System.TimeOnly::ToTimeSpan")
NESTED = {
    # The Min and Max cases also consume the static value factories.
    ("0600105F", "System.DateOnly::get_MinValue"): 5,
    # DaySample uses the day-number factory only on its last input.
    ("06001063", "System.DateOnly::FromDayNumber"): 9,
    ("0600105E", "System.DateOnly::.ctor"): 14,
    ("060024C0", "System.TimeOnly::get_MaxValue"): 5,
    ("060024C6", "System.TimeOnly::.ctor"): 5,
    ("0600105D", "System.DateOnly::GetEquivalentDateTime"): 35,
    ("060010AE", "System.DateTime::CreateUnchecked"): 35,
    ("060010AD", "System.DateTime::.ctor"): 35,
    ("06001108", "System.DateTime::get_Year"): 10,
    ("06001102", "System.DateTime::get_Month"): 10,
    ("060010F7", "System.DateTime::get_Day"): 10,
    ("060010F9", "System.DateTime::get_DayOfYear"): 5,
    ("060010CC", "System.DateTime::get_UTicks"): 25,
    ("06001109", "System.DateTime::GetYear"): 10,
    ("0600064C", "System.Math::DivRem"): 10,
    ("06002A7F", "System.ValueTuple`2::.ctor"): 10,
    ("0600063A", "System.Math::BigMul"): 20,
    ("0600251A", "System.TimeSpan::.ctor"): 5,
    ("06002576", "System.TimeSpan::op_Equality"): 5,
}


def reject_invalid_images(hosts, caller, cases, runtime, core):
    # Every change is confined to a private copy of the locked implementation.
    # Only NovaCLR loads these copies. Check the number of occurrences before editing.
    image = core.read_bytes()
    clone = caller.parent / "altered.dll"
    year = bytes.fromhex("02285D1000060A120028081100062A")
    hour = bytes.fromhex("027BCF060004210068C461080000005C692A")
    clock = bytes.fromhex("027BCF060004731A2500062A")
    samples = (
        ("field", b"_dayNumber\0", b"_dayNumbeX\0", "DayNumber", 5),
        ("clock", hour, hour.replace(b"\xCF\x06", b"\xF5\x03"), "Hour", 5),
        ("index", year, year.replace(b"\x12\x00", b"\x12\x01"), "Year", 3),
        ("refkind", year, year.replace(b"\x08\x11", b"\xC7\x24"), "Year", 3),
        ("date-local", bytes.fromhex("05070111845C"), bytes.fromhex("050701118454"), "Year", 5),
        ("factory", bytes.fromhex("06000111845C0A"), bytes.fromhex("0600011184540A"), "Month", 5),
        ("construct", clock, clock.replace(b"\x1A\x25", b"\xAC\x10"), "Interval", 5),
    )
    try:
        for label, old, new, name, status in samples:
            require(image.count(old) == 1 and len(old) == len(new) and old != new, "ambiguous change " + label)
            clone.write_bytes(image.replace(old, new))
            run(hosts, caller, label, [cases[name]], [runtime, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)
    return len(samples) * 5


def check_faults(hosts, dll, cases, sites, runtime, core):
    # Exercise the shared unwinder in a private control. The resulting image is
    # never passed to dotnet or included in original-method entry counts.
    image = core.read_bytes()
    source = bytes.fromhex("027BEE0300046E2100C0692AC90000005A28AE1000062A")
    require(image.count(source) == 1 and source[16] == 0x5A, "unexpected date helper")
    # Keep the same instruction boundaries, but replace the multiply with div.un by zero.
    replacement = source[:8] + bytes(8) + b"\x5C" + source[17:]
    clone = dll.parent / "fault-injection.dll"
    clone.write_bytes(image.replace(source, replacement))
    altered, caller = digest(clone), digest(dll)
    require(altered != CORE, "fault control must use a different image")
    try:
        for entry, caught in (("Month", False), ("ManagedRecovery", True)):
            label = "caught" if caught else "uncaught"
            expected = cases["DayNumber"].replace("\tDayNumber\t", "\tManagedRecovery\t") if caught else cases[entry]
            fault = None if caught else (
                "System.DivideByZeroException [OnlyProperties.dll!OnlyProperties.Month] "
                "origin=0x0600105D IL_0010 [System.Private.CoreLib.dll!System.DateOnly.GetEquivalentDateTime]")
            captured = run(hosts, dll, label, [expected], [runtime, clone], fault=fault)
            (raw, events), setup_calls = separate_constructors(dll, captured, altered)
            require(len(setup_calls) == 4 and all(group[-1][-1] == "return" for group in setup_calls),
                    "missing successful date constructors before injected fault")
            _, method, offset, operand, definition, name, _ = next(site for site in sites if site[0] == entry)
            root = ["OnlyProperties::" + entry, caller, method, offset, operand, altered, definition, name]
            helper = [root[0], altered, definition, "IL_0001", "0600105D", altered, "0600105D",
                      "System.DateOnly::GetEquivalentDateTime"]
            fault_site = [root[0], altered, helper[6], "IL_0010", "00000000", altered, helper[6], helper[7]]
            sequence = [root + ["enter"], helper + ["enter"], fault_site + ["throw"],
                        helper + ["unwind"], root + ["unwind"]]
            dispatch = [(definition, "20001")]
            if caught:
                target = next(site for site in sites if site[0] == "DayNumber")
                resume = [root[0], caller, method, "IL_0014", target[3], altered, target[4], target[5]]
                sequence.extend([resume + ["enter"], resume + ["return"]])
                dispatch.append((target[4], "20000"))
            # Only the final DaySample invokes FromDayNumber before the fault.
            factory = [root[0], caller, "06000001", "IL_004C", "0A000007", altered, "06001063",
                       "System.DateOnly::FromDayNumber"]
            ctor = [root[0], altered, factory[6], "IL_000F", "0600105E", altered, "0600105E", "System.DateOnly::.ctor"]
            setup = [factory + ["enter"], ctor + ["enter"], ctor + ["return"], factory + ["return"]]
            require(events == sequence * 4 + setup + sequence, label + " origin or unwinding order")
            require([(row[3], row[2]) for row in raw if row[2] in ("20000", "20001")] ==
                    dispatch * 4 + [(factory[6], "20000")] + dispatch,
                    label + " outer dispatch")
    finally:
        clone.unlink(missing_ok=True)
    return {"altered_image": altered, "caught": 5, "uncaught": 5}


def instance_metrics(trace):
    # The public surface also includes ToTimeSpan, which is a method.
    result = dict(trace)
    result["instance_methods"] = result.pop("public_getters")
    result["instance_entries"] = result.pop("getter_calls")
    return result


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    runtime, core = fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"
    require(digest(runtime) == FACADE and digest(core) == CORE, "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, sweep = build(dotnet, out, fixture="OnlyProperties", methods=21, site_count=22, public=PUBLIC)
    report = {"caller": digest(dll), "core": CORE, "runtime": FACADE, "sdk": SDK, "patch": PATCH,
              "audit": digest(hosts / "bcl_audit_host.exe"), "plain": digest(hosts / "priority_plain.exe")}
    deps = [runtime, core]
    if opts.baseline:
        old = opts.baseline.resolve()
        report["baseline_host"] = digest(old / "bcl_audit_host.exe")
        baseline = verify_trace(dll, sites, run(old, dll, "old", cases.values(), deps),
                                legacy=True, public=PUBLIC)
        report["baseline"] = instance_metrics(baseline)
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    run(hosts, dll, "years", sweep, deps, plain=True)
    trace = verify_trace(dll, sites, run(hosts, dll, "audit", cases.values(), deps), public=PUBLIC, nested=NESTED)
    require(trace["enters"] == trace["getter_calls"] + sum(NESTED.values()) and not trace["services"],
            "unexpected managed entry or service")
    report["candidate"] = instance_metrics(trace)
    keys = ("Year", "DayNumber", "Hour", "Interval")
    subset = [cases[k] for k in keys]
    fallback = run(hosts, dll, "no-facade", subset, [])
    require(fallback[0] and not fallback[1], "no dependencies must not claim original execution")
    verify_trace(dll, [site for site in sites if site[0] in keys], fallback, legacy=True, public=PUBLIC)
    run(hosts, dll, "missing", subset, [runtime], reject=5)
    run(hosts, dll, "duplicate", subset, [runtime, core, core], reject=5)
    report["rejected_inputs"] = 2 * 5 * len(keys) + reject_invalid_images(hosts, dll, cases, runtime, core)
    report["fault_control"] = check_faults(hosts, dll, cases, sites, runtime, core)
    require(digest(core) == CORE and digest(dll) == report["caller"], "source changed")
    again = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(verify_trace(dll, sites, again, public=PUBLIC, nested=NESTED) == trace, "reverse dependency order")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("PASS 21 methods, 105 inputs, 9999 years,", report["rejected_inputs"], "rejections, reverse-order recovery")
    print("PASS", trace["public_getters"], "instance methods,", trace["getter_calls"], "root entries,",
          trace["enters"], "total managed entries,", trace["returns"], "returns")
    print("PASS 5 caught and 5 uncaught fault controls on a separate, altered image")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
