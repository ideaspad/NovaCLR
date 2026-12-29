"""Short DateOnly and TimeOnly factory differential.

python -B tests/compat/date_properties/verify_factories.py --hosts AUDIT --out NEW [--baseline Z207]
Uses the x64 Windows SDK/runtime packs in verify.py.
"""
import argparse
from pathlib import Path
import shutil
import subprocess

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors, verify_trace

PUBLIC = {"System.DateOnly::FromDayNumber", "System.TimeOnly::FromTimeSpan"}
HELPERS = {
    ("0600105E", "System.DateOnly::.ctor"): 15,
    ("06001069", "System.DateOnly::get_DayNumber"): 5,
    ("0600106A", "System.DateOnly::AddDays"): 5,
    ("06001071", "System.DateOnly::op_LessThan"): 5,
    ("060024C5", "System.TimeOnly::.ctor"): 10,
    ("060024CD", "System.TimeOnly::get_Ticks"): 10,
}


def verify_fault(dll, site, captured):
    (raw, frames), constructors = separate_constructors(dll, captured)
    name, method, offset, operand, token, target, _ = site
    require(len(constructors) == (5 if name == "InvalidClock" else 0) and
            all(len(group) == 2 and group[0][6] == "0600251A" and group[-1][-1] == "return"
                for group in constructors), "wrong duration constructor before factory fault")
    entry = dll.stem + "::" + name
    caller = digest(dll)
    root = [entry, caller, method, offset, operand, CORE, token, target]
    after = [raw[i + 1] for i, row in enumerate(raw) if row == [entry, offset, "28", operand, entry, method]]
    require(after == [[target, offset, "20001", token, entry, method]] * 5, "wrong factory dispatch")

    def edge(source, il, dest, label, kind, raw_token=None):
        return [entry, CORE, source, il, raw_token or dest, CORE, dest, label, kind]

    day = name == "InvalidDay"
    if day:
        step, helper, helper_name = "IL_0009", "0600245D", "System.ThrowHelper::ThrowArgumentOutOfRange_DayNumber"
        key, resource, resource_name = "IL_000B", "0600215F", "System.SR::get_ArgumentOutOfRange_DayNumber"
        create, ctor, throwing = "IL_0010", "06000CA2", "IL_0015"
    else:
        step, helper, helper_name = "IL_0006", "060024C5", "System.TimeOnly::.ctor"
        key, resource, resource_name = "IL_0011", "06002142", "System.SR::get_ArgumentOutOfRange_TimeOnlyBadTicks"
        create, ctor, throwing = "IL_0016", "06000CA0", "IL_001B"
    chain = [
        root + ["enter"],
        edge(token, step, helper, helper_name, "enter"),
        edge(helper, key, resource, resource_name, "enter"),
        edge(resource, "IL_0005", "06001F56", "System.SR::GetResourceString", "service"),
        edge(helper, key, resource, resource_name, "return"),
        edge(helper, create, ctor, "System.ArgumentOutOfRangeException::.ctor", "service"),
        edge(helper, throwing, helper, helper_name, "throw", "00000000"),
        edge(token, step, helper, helper_name, "unwind"),
        root + ["unwind"],
    ]
    if day:
        # The handler reads the message length only after the stack has unwound.
        length = [entry, caller, method, "IL_0072", "0A000011", CORE, "060009E2", "System.String::get_Length"]
        chain.extend([length + ["enter"], length + ["return"]])
    require(frames == chain * 5, "wrong managed exception path for " + name)


def check_box_controls(hosts, dll, sample, facade, core):
    # Only NovaCLR sees this control. A DateOnly token cannot box the Int32
    # argument even though the evaluation stack stores a single 32-bit word.
    original = core.read_bytes()
    body = bytes.fromhex("72BA3B0170028C6E010002285F21000673A20C00067A")
    require(original.count(body) == 1, "ambiguous box site")
    changed = body.replace(bytes.fromhex("8C6E010002"), bytes.fromhex("8C15010002"))
    clone = dll.parent / "invalid-box.dll"
    try:
        clone.write_bytes(original.replace(body, changed))
        run(hosts, dll, "bad-box", [sample], [facade, clone], reject=5)

        # Repeat ldarg.0, box Int32, pop, br.s IL_0000 in this private
        # control. The invocation budget must stop it outside the catch.
        loop = bytes.fromhex("028C6E010002262BF7")
        replacement = loop + bytes(len(body) - len(loop) - 1) + b"\x2a"
        clone.write_bytes(original.replace(body, replacement))
        out = dll.parent
        result = subprocess.run([hosts / "bcl_audit_host.exe", "--load", facade, "--load", clone,
                                 dll, out / "InvalidDay.tsv", out / "budget.raw.tsv", out / "budget.events.tsv"],
                                cwd=out, capture_output=True, timeout=65)
        log = result.stdout + result.stderr
        (out / "budget.log").write_bytes(log)
        require(result.returncode == 1 and b"sentinel overwritten" not in log and
                b"methods=1 rows=5 exceptions=0" in log and log.count(b" status=7") == 5 and
                log.count(b"0x0600245D IL_0001: typed invocation storage budget exhausted") == 5,
                "linked box did not consume the invocation budget")
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(dep) for dep in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="DateFactories", methods=6, site_count=6,
                                 public=PUBLIC, sweep=False)
    faults = {key: cases.pop(key) for key in ("InvalidDay", "InvalidClock")}
    require(cases["DayNumber"].split("\t")[-2:] == ["0", "3652058"], "wrong valid bounds")
    require(all(int(value) < 0 for case in faults.values() for value in case.split("\t")[2:]),
            "wrong reference language or invalid exception")
    normal = [site for site in sites if site[0] in cases]
    if opts.baseline:
        previous = run(opts.baseline.resolve(), dll, "old", cases.values(), deps)
        trace = verify_trace(dll, normal, previous, legacy=True, public=PUBLIC)
        require(trace["enters"] == 30, "wrong legacy entry count")
        print("Z207", trace["getter_calls"], "factory entries,", trace["enters"], "total")
    current = run(hosts, dll, "audit", cases.values(), deps)
    trace = verify_trace(dll, normal, current, public=PUBLIC, nested=HELPERS)
    require(trace["setup_constructors"] == 10, "missing duration constructors")
    require(trace["enters"] == trace["getter_calls"] + sum(HELPERS.values()) and not trace["services"],
            "unexpected managed entries or service on normal paths")
    for name, case in faults.items():
        site, = [row for row in sites if row[0] == name]
        verify_fault(dll, site, run(hosts, dll, name, [case], deps))
    check_box_controls(hosts, dll, cases["DayNumber"], *deps)
    print("PASS 20 values,", trace["getter_calls"], "factory entries,", trace["enters"],
          "entries,", trace["returns"], "returns")
    print("PASS 10 range errors, 10 factory entries, 10 throws, 20 unwinds, 20 services")
    print("PASS 5 malformed Int32 box rejections before dispatch, 5 storage limits at box")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
