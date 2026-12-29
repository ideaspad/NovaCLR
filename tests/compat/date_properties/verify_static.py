"""Short differential for DateOnly/TimeOnly value returns and by-value operators.

python -B tests/compat/date_properties/verify_static.py --hosts AUDIT --out NEW [--baseline Z155]
Requires the SDK and runtime packs documented in verify.py.
"""
import argparse
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, verify_trace

MEMBERS = ("get_MinValue", "get_MaxValue", "op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual",
           "op_GreaterThan", "op_GreaterThanOrEqual")
PUBLIC = {f"System.{kind}::{member}" for kind in ("DateOnly", "TimeOnly") for member in MEMBERS}
PUBLIC.add("System.TimeOnly::op_Subtraction")
HELPERS = {
    ("0600105E", "System.DateOnly::.ctor"): 10,
    ("060024C6", "System.TimeOnly::.ctor"): 10,
    ("0600251A", "System.TimeSpan::.ctor"): 10,
    ("0600251F", "System.TimeSpan::get_Ticks"): 10,
}


def verify(opts):
    dotnet = opts.dotnet.resolve()
    out = opts.out.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(dep) for dep in deps] == [FACADE, CORE], "wrong Microsoft implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="DateStatic", methods=6, site_count=22,
                                 public=PUBLIC, sweep=False)
    for name in ("DayBounds", "ClockBounds"):
        require(cases[name].split("\t")[2:] == ["3"] * 5, "reference bound value")
    if opts.baseline:
        control = run(opts.baseline.resolve(), dll, "old", cases.values(), deps)
        previous = verify_trace(dll, sites, control, legacy=True, public=PUBLIC)
        require(previous["enters"] == 10, "expected only the existing TimeSpan read")
        print("Z155", previous["getter_calls"], "direct static entries,", previous["enters"], "overall")
    events = run(opts.hosts.resolve(), dll, "audit", cases.values(), deps)
    trace = verify_trace(dll, sites, events, public=PUBLIC, nested=HELPERS)
    require(trace["enters"] == trace["getter_calls"] + sum(HELPERS.values()) and not trace["services"],
            "unexpected entry or runtime service")
    print("PASS 6 methods, 30 inputs,", trace["public_getters"], "static methods,",
          trace["getter_calls"], "direct entries,", trace["enters"], "total entries,", trace["returns"], "returns")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
