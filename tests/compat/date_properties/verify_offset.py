"""DateTimeOffset field projections and wall-clock conversions in the original CoreLib.

python -B tests/compat/date_properties/verify_offset.py --hosts HOSTS --out NEW [--baseline OLD]
Use the Windows x64 SDK, runtime and priority hosts pinned by verify.py.
"""
import argparse
from collections import Counter
from pathlib import Path
import shutil

from verify import CORE, FACADE, PATCH, build, digest, require, run, separate_constructors, verify_trace


OFFSET = "System.DateTimeOffset::"
PROPERTIES = ("DateTime UtcDateTime Date Day DayOfWeek DayOfYear Hour Millisecond Microsecond Nanosecond "
              "Minute Month Offset TotalOffsetMinutes Second Ticks UtcTicks TimeOfDay Year")
PUBLIC = {OFFSET + "get_" + name for name in PROPERTIES.split()}
PUBLIC.update({OFFSET + "ToUnixTimeSeconds", OFFSET + "ToUnixTimeMilliseconds"})


# The receiver and local are both checked. In 10.0.14, second and
# subsecond components borrow a UTC DateTime. All other components and
# local ticks come from get_ClockDateTime instead.
COMPONENTS = {
    "Date": "060010F1", "Day": "060010F7", "DayOfWeek": "060010F8", "DayOfYear": "060010F9",
    "Hour": "060010FB", "Millisecond": "060010FE", "Microsecond": "060010FF", "Nanosecond": "06001100",
    "Minute": "06001101", "Month": "06001102", "Second": "06001104", "Ticks": "06001105",
    "TimeOfDay": "06001106", "Year": "06001108",
}
OBSERVATIONS = {
    ("060010FD", "System.DateTime::get_Kind"): 10,
    ("06001105", "System.DateTime::get_Ticks"): 30,
    ("0600251F", "System.TimeSpan::get_Ticks"): 20,
}


def audit(dll, sites, events, legacy=False):
    report = verify_trace(dll, sites, events, public=PUBLIC, nested={}, legacy=legacy)
    (_, frames), setup = separate_constructors(dll, events)
    constructors = {"0600251A": 104}
    if not legacy:
        constructors["06001160"] = 104
    require(Counter(group[0][6] for group in setup) == constructors, "unexpected offset fixture constructor")
    entered = Counter((row[6], row[7]) for row in frames if row[-1] == "enter")
    expected = Counter(OBSERVATIONS)
    # Both constructor trees belong to input preparation, outside the property observations.
    require(not report["services"] and report["setup_constructors"] == sum(constructors.values()),
            "unexpected service or setup call")
    if legacy:
        require(entered == expected, "baseline already has managed offset calls")
        return

    edges = Counter()
    utc = "0600116E", OFFSET + "get_UtcDateTime"
    clock = "06001171", OFFSET + "get_ClockDateTime"
    ticks = "06001180", OFFSET + "get_UtcTicks"
    factory = "060010AE", "System.DateTime::CreateUnchecked"
    duration = "0600251A", "System.TimeSpan::.ctor"

    def call(source, il, target, count):
        edges[source, il, target[0], target[0]] += count
        expected[target] += count

    for _, _, _, _, token, method, _ in sites:
        expected[token, method] += 5
        prop = method.removeprefix(OFFSET + "get_")
        if prop in COMPONENTS:
            use_utc = prop in ("Second", "Millisecond", "Microsecond", "Nanosecond")
            call(token, "IL_0001", utc if use_utc else clock, 5)
            call(token, "IL_0009", (COMPONENTS[prop], "System.DateTime::get_" + prop), 5)
        elif prop == "DateTime":
            call(token, "IL_0001", clock, 5)
        elif prop == "Offset":
            call(token, "IL_000E", duration, 5)
        elif method.startswith(OFFSET + "ToUnixTime"):
            call(token, "IL_0001", ticks, 5)

    call(clock[0], "IL_0001", ticks, expected[clock])
    call(clock[0], "IL_0015", factory, expected[clock])
    call(utc[0], "IL_0015", factory, expected[utc])
    owners = {site[4] for site in sites} | {clock[0]}
    actual = Counter((row[2], row[3], row[4], row[6]) for row in frames if row[-1] == "enter" and row[1] == CORE and
                     row[2] in owners)
    require(actual == edges, "wrong offset method or nested receiver")

    # Further verified DateTime dependencies of the 14 components, including
    # GetYear's closed ValueTuple<UInt32, UInt32>. The 60 observations above
    # are direct application calls and are independent of the 180 roots.
    expected.update({
        ("060010AD", "System.DateTime::.ctor"): expected[factory] + 10,
        ("060010CC", "System.DateTime::get_UTicks"): 75,
        ("060010CD", "System.DateTime::get_InternalKind"): 10,
        ("06001109", "System.DateTime::GetYear"): 5,
        ("0600063A", "System.Math::BigMul"): 10,
        ("0600064C", "System.Math::DivRem"): 5,
        ("06002A7F", "System.ValueTuple`2::.ctor"): 5,
        duration: 10,
    })
    require(report["getter_calls"] == 180 and report["public_getters"] == 21 and
            entered == expected and report["enters"] == 945, "incomplete managed graph")


def reject_changes(hosts, dll, cases, sites, facade, core):
    # The Microsoft process sees only the original files. Mutate short-lived
    # clones to probe verification in NovaCLR before any managed dispatch.
    named = {row[0]: bytes.fromhex(row[6]) for row in sites}
    date, duration = named["WallKind"], named["OffsetLow"]
    require(len(date) == len(duration) < 128 and date != duration and date[:3] == bytes.fromhex("200011"),
            "wrong named value signatures")
    prefix = bytes([len(date)])
    fixture = dll.read_bytes()
    bad = dll.parent / "bad-result.dll"
    try:
        for name, src, dst in (("WallKind", date, duration), ("OffsetLow", duration, date)):
            require(fixture.count(prefix + src) == 1, "ambiguous named result")
            bad.write_bytes(fixture.replace(prefix + src, prefix + dst))
            run(hosts, bad, "wrong-" + name, [cases[name]], [facade, core], reject=5)
    finally:
        bad.unlink(missing_ok=True)

    # Each of the next five controls changes one field operation in get_UtcTicks.
    load = bytes.fromhex("027C020400047BF50300042A")
    changes = (
        ("wrong-address", "UtcTicksLow", load, bytes.fromhex("027C030400047BF50300042A"), 5),
        ("wrong-field", "UtcTicksLow", load, bytes.fromhex("027C020400047BEC0600042A"), 5),
        ("wrong-load", "UtcTicksLow", load, bytes.fromhex("027B020400047BF50300042A"), 5),
        ("wrong-store", "UtcTicksLow", load, bytes.fromhex("027C020400047DF50300042A"), 5),
        ("no-borrow", "UtcTicksHigh", load, bytes.fromhex("0200000000007BF50300042A"), 3),
        ("wrong-date", "TotalOffsetMinutes", b"_dateTime\0", b"_dateTime".upper() + b"\0", 5),
        ("wrong-minutes", "UtcKind", b"_offsetMinutes\0", b"_offsetMinutes".upper() + b"\0", 5),
        ("wrong-inner", "OffsetHigh", b"_dateData\0", b"_dateData".upper() + b"\0", 5),
    )
    image = core.read_bytes()
    clone = dll.parent / "changed.dll"
    try:
        for label, name, source, replacement, status in changes:
            require(image.count(source) == 1 and len(source) == len(replacement), "ambiguous " + label)
            clone.write_bytes(image.replace(source, replacement))
            run(hosts, dll, label, [cases[name]], [facade, clone], reject=status)
    finally:
        clone.unlink(missing_ok=True)


def verify(opts):
    hosts, out = opts.hosts.resolve(), opts.out.resolve()
    dotnet = opts.dotnet.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    deps = [fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"]
    require([digest(p) for p in deps] == [FACADE, CORE], "wrong original implementation")
    out.mkdir(parents=True)
    dll, cases, sites, _ = build(dotnet, out, fixture="OffsetProperties", methods=34,
                                 site_count=36, public=PUBLIC, sweep=False)
    require(cases["TotalOffsetMinutes"].split("\t")[2:] == ["0", "0", "840", "-840", "-330"] and
            all(cases[name].split("\t")[-1] == "-1" for name in ("SecondsLow", "MillisecondsLow")),
            "wrong boundary inputs")
    if opts.baseline:
        old = run(opts.baseline.resolve(), dll, "before", cases.values(), deps)
        audit(dll, sites, old, legacy=True)
        print("PASS 180 prior offset bindings and 60 managed observations")
    run(hosts, dll, "plain", cases.values(), deps, plain=True)
    current = run(hosts, dll, "audit", cases.values(), deps)
    audit(dll, sites, current)
    print("PASS 21 original methods, 170 inputs, 180 direct entries, 945 entries and returns")
    subset = [cases[k] for k in ("UtcTicksLow", "WallKind", "OffsetLow", "TotalOffsetMinutes", "Year")]
    run(hosts, dll, "missing", subset, deps[:1], reject=5)
    run(hosts, dll, "duplicate", subset, [*deps, deps[1]], reject=5)
    reject_changes(hosts, dll, cases, sites, *deps)
    require([digest(p) for p in deps] == [FACADE, CORE], "changed original implementation")
    recovery = run(hosts, dll, "recovery", cases.values(), deps[::-1])
    require(recovery == current, "changed trace after rejection")
    print("PASS 100 pre-dispatch rejections and reverse-order recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
