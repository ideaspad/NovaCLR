"""Short differential for DateOnly and TimeOnly arithmetic and range propagation.

python -B tests/compat/date_properties/verify_arithmetic.py --hosts AUDIT --out NEW [--baseline Z184]
Uses the SDK and runtime packs documented in verify.py.
"""
import argparse
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors, verify_trace

PUBLIC = {"System.DateOnly::AddDays", "System.TimeOnly::Add", "System.TimeOnly::AddHours",
          "System.TimeOnly::AddMinutes"}
HELPERS = {
    ("0600105E", "System.DateOnly::.ctor"): 5,
    ("06001069", "System.DateOnly::get_DayNumber"): 5,
    ("060024C6", "System.TimeOnly::.ctor"): 30,
    ("060024CD", "System.TimeOnly::get_Ticks"): 30,
    ("060024CE", "System.TimeOnly::AddTicks"): 30,
    ("0600251F", "System.TimeSpan::get_Ticks"): 10,
}


def verify_fault(dll, site, captured):
    (raw, frames), setup_calls = separate_constructors(dll, captured)
    require(len(setup_calls) == 5 and all(group[-1][-1] == "return" for group in setup_calls),
            "missing date constructors before arithmetic fault")
    name, method, offset, operand, token, target, _ = site
    entry = dll.stem + "::" + name
    caller = digest(dll)
    root = [entry, caller, method, offset, operand, CORE, token, target]
    dispatches = [raw[i + 1] for i, row in enumerate(raw) if row == [entry, offset, "28", operand, entry, method]]
    require(dispatches == [[target, offset, "20001", token, entry, method]] * 5, "wrong AddDays unwind site")

    def edge(source, il, destination, label, kind, raw_token=None):
        return [entry, CORE, source, il, raw_token or destination, CORE, destination, label, kind]

    helper = "System.DateOnly::<AddDays>g__ThrowOutOfRange|25_0"
    resource = "System.SR::get_ArgumentOutOfRange_AddValue"
    expected = [
        root + ["enter"],
        edge(token, "IL_0010", "060010A3", helper, "enter"),
        edge("060010A3", "IL_0005", "06002137", resource, "enter"),
        edge("06002137", "IL_0005", "06001F56", "System.SR::GetResourceString", "service"),
        edge("060010A3", "IL_0005", "06002137", resource, "return"),
        edge("060010A3", "IL_000A", "06000CA0", "System.ArgumentOutOfRangeException::.ctor", "service"),
        edge("060010A3", "IL_000F", "060010A3", helper, "throw", "00000000"),
        edge(token, "IL_0010", "060010A3", helper, "unwind"),
        root + ["unwind"],
    ]
    require(frames == expected * 5, "wrong resource, exception or caller propagation")


def verify(opts):
    dotnet, out, hosts = opts.dotnet.resolve(), opts.out.resolve(), opts.hosts.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(dep) for dep in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="DateArithmetic", methods=8, site_count=8,
                                 public=PUBLIC, sweep=False)
    fault = cases.pop("Overflow")
    require(fault.split("\t")[2:] == ["-1"] * 5, "wrong reference exception or language")
    require(cases["Days"].split("\t")[-2:] == ["0", "3652058"], "wrong valid day bounds")
    normal = [row for row in sites if row[0] != "Overflow"]
    failed, = [row for row in sites if row[0] == "Overflow"]
    if opts.baseline:
        # The earlier binding gives the generic range message on all five faults.
        # Compare only successful cases for its direct-entry count.
        control = run(opts.baseline.resolve(), dll, "old", cases.values(), deps)
        previous = verify_trace(dll, normal, control, legacy=True, public=PUBLIC)
        require(previous["enters"] == 35, "expected only the existing property reads")
        print("Z184", previous["getter_calls"], "direct arithmetic entries,", previous["enters"], "overall")
    success = run(hosts, dll, "audit", cases.values(), deps)
    trace = verify_trace(dll, normal, success, public=PUBLIC, nested=HELPERS)
    require(trace["enters"] == trace["getter_calls"] + sum(HELPERS.values()) and not trace["services"],
            "unexpected normal entry or runtime service")
    verify_fault(dll, failed, run(hosts, dll, "fault", [fault], deps))
    print("PASS 35 values,", trace["public_getters"], "arithmetic methods,", trace["getter_calls"],
          "direct entries,", trace["enters"], "entries,", trace["returns"], "returns")
    print("PASS 5 range errors, 5 AddDays entries, 5 throws, 10 unwinds, 10 services")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
