"""Run exact Int64 Sum call chains through both NovaCLR hosts.

From the checkout root with Python 3.11+, SDK 10.0.403 and Windows x64
.NET 10.0.14 run sum_int64.py --runtime FX --hosts RELEASE --out NEW
[--avx2 AVX2_HOSTS]. Both directories contain priority_plain.exe and
bcl_audit_host.exe. Enabling --avx2 requires real 256-bit hardware support.
Exit 0 requires results, provenance, cleanup and rejection checks to agree.
"""
import argparse
from collections import Counter
import csv
import json
import os
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))
from linked_events import LinkedEvent, LinkedFrame, parse_events

from external_cases import build
from migration import EVIDENCE, require
from scalar_cases import args, framework
from sum_cases import INPUTS, caller, digest, oracle, run
from sum_il import IMAGES, SDK
from sum_reentry import SLOTS


LENGTHS = (3, 15, 16, 17, 20, 21, 31, 32, 33, 37, 65)
CURSORS = {
    "Cursor": 0, "OpenFault": 1, "MoveFault": 2, "ReadFault": 3,
    "DisposeFault": 4, "Masked": 5, "Reenter": 6, "Fresh": 7, "Collect": 8,
}
CURSOR_SOURCE = r"""
// The receiver does not implement IEnumerator<long>. Its similarly named
// Int32 members must never be selected by the closed long cursor binder.
sealed class Different : IEnumerable<long>, IEnumerator<int>
{
    public IEnumerator<long> GetEnumerator() => new LongCursor(7, 0);
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public int Current => 9;
    object IEnumerator.Current => Current;
    public bool MoveNext() => false;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() { }
}

sealed class LongCursor : IEnumerable<long>, IEnumerator<long>
{
    readonly int first;
    readonly int mode;
    int moves;

    public LongCursor(int x, int behavior)
    {
        first = x;
        mode = behavior;
    }

    public IEnumerator<long> GetEnumerator()
    {
        SumCases.Record(0);
        if (mode == 1) throw new ArgumentException();
        if (mode == 7) return new LongCursor(first, mode);
        return this;
    }

    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

    public bool MoveNext()
    {
        SumCases.Record(1);
        ++moves;
        if ((mode == 2 || mode == 5) && moves == 2) throw new ArgumentException();
        if (mode == 8) GC.Collect();
        return moves <= 3;
    }

    public long Current
    {
        get
        {
            SumCases.Record(2);
            if (mode == 3 && moves == 2) throw new ArgumentException();
            if (mode == 6 && moves == 1)
            {
                var data = new long[2];
                data[0] = ((long)first << 32);
                data[1] = 9;
                return data.Sum();
            }
            return moves == 1 ? ((long)first << 32) : moves == 2 ? 4294967296L : -4294967296L;
        }
    }

    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();

    public void Dispose()
    {
        SumCases.Record(3);
        if (mode == 4 || mode == 5) throw new InvalidOperationException();
    }
}
"""


def source():
    methods = {
        "LongWidth": "return Vector<long>.Count;",
        "DifferentWidth": "return (int)(Enumerable.Sum(new Different()) >> 32);",
        "Empty": "return (int)Enumerable.Sum(new long[0]);",
        "NullSource": """try { return (int)Enumerable.Sum((long[])null); }
        catch (ArgumentNullException e) { return e.HResult; }""",
        "Recovery": """var a = new long[2];
        a[0] = long.MaxValue;
        a[1] = x;
        try { return (int)a.Sum(); }
        catch (OverflowException)
        {
            a[0] = -4294967297L;
            return (int)(a.Sum() >> 32);
        }""",
    }
    for part, shift in (("Low", 0), ("High", 32)):
        methods["Carry" + part] = f"""var a = new long[3];
        a[0] = ((long)x << 31) + 0xfffffff1L;
        a[1] = 0x1234567800000011L;
        a[2] = -0x0102030405060708L;
        long sum = a.Sum();
        return (int)(sum >> {shift}) ^ (int)(a[1] >> {shift});"""
    for length in LENGTHS:
        methods["DenseHigh" + str(length)] = f"""var a = new long[{length}];
        for (int i = 0; i < a.Length; ++i)
            a[i] = ((long)x << 20) + ((long)(i * 265) << 33) - 0x10000003L + i;
        long value = a.Sum();
        return (int)value ^ (int)(value >> 32);"""
        # At width 4, the first two families reverse the scalar overflow
        # decision by grouping the cancellation in a different vector lane.
        for family, first, step, lane in (
            ("Cancel", "long.MaxValue", "(long)x", 5),
            ("Lane", "long.MaxValue", "-(long)x", 4),
            ("Negative", "long.MinValue", "(long)x", 5),
            ("Tail", "long.MaxValue", "0", length - 1),
        ):
            last = "x" if family == "Tail" else f"-({step})"
            store = f"a[{lane}] = {last};" if lane < length else ""
            methods[family + str(length)] = f"""var a = new long[{length}];
        a[0] = {first};
        a[1] = {step};
        {store}
        try {{ return (int)a.Sum(); }}
        catch (OverflowException e) {{ return e.HResult; }}"""
    for name, mode in CURSORS.items():
        methods[name] = f"""trace = 1;
        int result;
        try
        {{
            long sum = Enumerable.Sum(new LongCursor(x, {mode}));
            result = (int)sum ^ (int)(sum >> 32);
        }}
        catch (OverflowException) {{ result = 23; }}
        catch (ArgumentException) {{ result = 41; }}
        catch (InvalidOperationException) {{ result = 67; }}
        return unchecked(result * 113 + trace);"""
    code, names = caller({n: f"""
    public static int {n}(int x)
    {{
        {body}
    }}""" for n, body in methods.items()})
    code = code.replace("public static class SumCases", "using System.Collections;\n"
                        "using System.Collections.Generic;\n" + CURSOR_SOURCE + "\npublic static class SumCases")
    code = code.replace("    public static int Accelerated", """    static int trace;
    public static void Record(int code) => trace = trace * 4 + code;
    public static int Accelerated""")
    code = code.replace("        Console.Error.WriteLine(typeof(Enumerable)", """        if (Vector<long>.Count * 2 != Vector<int>.Count) throw new Exception("vector width");
        Console.Error.WriteLine(typeof(Enumerable)""")
    return "\n".join(line.rstrip() for line in code.splitlines()) + "\n", names


def prepare(out, fx):
    out.mkdir(parents=True)
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "clear hardware overrides")
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumInt64", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    refs = {mode: oracle(out, mode, dll, names, fx / "System.Linq.dll") for mode in ("default", "portable")}
    return dll, refs


def dependencies(fx):
    with (EVIDENCE / "loads.csv").open(encoding="utf8") as stream:
        hashes = {r["file"]: r["sha256"] for r in csv.DictReader(stream)}
    images = [*framework(fx), *(fx / (k + ".dll") for k in (
        "System.Linq", "System.Collections", "System.Memory", "System.Numerics.Vectors",
        "System.Runtime.Intrinsics", "System.Runtime.InteropServices"))]
    for image in images:
        require(digest(image) == hashes[image.name], image.name)
    return images


def hosts_run(folder, hosts, dll, images, data):
    folder.mkdir(parents=True)
    table = folder / "cases.tsv"
    table.write_text("".join("SumCases\t" + n + "\t" + "\t".join(map(str, v)) + "\n"
                             for n, v in data.items()), encoding="ascii")
    traces = [folder / (name + ".tsv") for name in ("dispatch", "managed")]
    params = [*args(images), dll, table]
    plain = run(folder, "plain", [hosts / "priority_plain.exe", *params])
    audit = run(folder, "audit", [hosts / "bcl_audit_host.exe", *params, *traces])
    require((plain.returncode, plain.stdout, plain.stderr) == (audit.returncode, audit.stdout, audit.stderr),
            str(folder) + " hosts disagree")
    return plain, traces


NAME = "System.Linq.Enumerable::Sum"
LINQ = IMAGES["System.Linq.dll"]
CORE = IMAGES["System.Private.CoreLib.dll"]
ROOT = (LINQ, "0600010E", NAME)
OUTER = ("IL_0001", "2B0000CF", LINQ, "06000112", NAME)
SPAN = ("IL_0015", "2B000010", LINQ, "06000113", NAME)
TRY = ("IL_000D", "2B000009", LINQ, "06000062", "System.Linq.Enumerable::TryGetSpan")
VECTOR = ("IL_0068", "2B0000D4", LINQ, "06000114", "System.Linq.Enumerable::SumSignedIntegersVectorized")
NATIVE = ("1002F", "00000053")
FAULTS = {(CORE, "06001711", "IL_0002"): "add_overflow",
          (LINQ, "0600055D", "IL_0005"): "vector_overflow",
          (LINQ, "06000555", "IL_000B"): "null_source"}


def read_rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return [tuple(row) for row in csv.reader(stream, delimiter="\t")]


def validate_callbacks(frame, name, x, dll):
    callbacks = [c for c in frame.children if isinstance(c, LinkedEvent) and c.event == "callback"]
    exits = [c for c in frame.children if isinstance(c, LinkedEvent) and c.event.startswith("callback-")]
    # Each fault is before the matching original IL service returns. The
    # managed finally still disposes an opened cursor unless Open itself failed.
    events = {"OpenFault": "O", "MoveFault": "OMRMD", "ReadFault": "OMRMRD",
              "Masked": "OMRMD"}.get(name, "OMRMRD" if x == 2147483647 else "OMRMRMRMD")
    faults = {"OpenFault": (0,), "MoveFault": (3,), "ReadFault": (4,),
              "Masked": (3, 4), "DisposeFault": (len(events) - 1,)}.get(name, ())
    services = [c for c in frame.children if isinstance(c, LinkedEvent) and c.event == "service"]
    for index, (event, enter, leave, service) in enumerate(zip(events, callbacks, exits, services, strict=True)):
        site, operand, definition, method = SLOTS[event]
        require(service.row[5:7] == (CORE, definition), f"wrong interface service {name} index {index}")
        require(enter.row[1:6] == (LINQ, "06000112", site, operand, dll) and
                enter.row[7] == "LongCursor::" + method and leave.row == enter.row and
                leave.event == ("callback-unwind" if index in faults else "callback-return"),
                f"wrong callback {name}({x}) index {index}")
    return len(callbacks), len(faults)


def frames_in(parent, target):
    return [c for c in parent.children if isinstance(c, LinkedFrame) and c.row[5] == target]


def validate_loaded(data, dispatch, managed, dll, accelerated):
    roots = list(parse_events(managed))
    require(all(isinstance(f, LinkedFrame) and f.row[1] == dll and f.row[5:] == ROOT for f in roots),
            "unrelated Sum root")
    members = {f.row[4] for f in roots}
    require(len(members) == 1 and next(iter(members)).startswith("0A"), "expected exact Int64 Sum MemberRef")
    member = next(iter(members))
    calls = [(r[4], r[5], r[1]) for r in dispatch if r[2:4] == ("28", member)]
    entries = [(r[0], r[2], r[3]) for r in managed if r[5:8] == ROOT and r[-1] == "enter"]
    exits = [(r[4], r[5], r[1], r[2]) for r in dispatch if r[2] in ("20000", "20001")]
    require(calls == entries and all(r[2:4] != NATIVE for r in dispatch), "Sum dispatch or native fallback")
    require(exits == [(f.row[0], f.row[2], f.row[3], "20000" if f.outcome == "return" else "20001")
                      for f in roots], "Sum return/unwind mismatch")
    require(all((r[0], r[3]) == (NAME, ROOT[1]) for r in dispatch if r[2] in ("20000", "20001")),
            "wrong Sum declaration")
    expected = []
    for name in data:
        for i, x in enumerate(INPUTS):
            if name == "Reenter":
                expected.append((name, x, "nested", False))
            if name == "Recovery" and x > 0:
                expected.append((name, x, "scalar", True))
            match = re.search(r"(\d+)$", name)
            vector = bool(accelerated and match and int(match[1]) >= 16)
            if name in CURSORS:
                fail = name in ("OpenFault", "MoveFault", "ReadFault", "Masked", "DisposeFault") or x == 2147483647
                expected.append((name, x, "cursor", fail))
            elif name == "NullSource":
                expected.append((name, x, "null", True))
            else:
                expected.append((name, x, "vector" if vector else "scalar",
                                 match is not None and data[name][i] == -2146233066))
    totals = Counter()
    for root, (name, x, route, fail) in zip(roots, expected, strict=True):
        totals[route] += 1
        totals[root.outcome] += 1
        context = f"{name}({x}) {route}"
        require(root.row[0] == "SumCases::" + name and (root.outcome == "unwind") == fail, context)
        outer, = frames_in(root, LINQ)
        require(outer.row[3:] == OUTER and outer.outcome == root.outcome, context)
        children = frames_in(outer, LINQ)
        if route == "null":
            require(len(children) == 1 and children[0].row[6] == "06000555", context)
        else:
            require(children and children[0].row[3:] == TRY and children[0].outcome == "return", context)
            if route == "cursor":
                require(len(children) == 1, context)
                count, faults = validate_callbacks(outer, name, x, dll)
                totals["callbacks"] += count
                totals["callback_unwinds"] += faults
            else:
                require(len(children) == 2 and children[1].row[3:] == SPAN and
                        children[1].outcome == root.outcome, context)
                sequence = frames_in(children[1], LINQ)
                require([c.row[3:] for c in sequence] == ([VECTOR] if route == "vector" else []), context)
        faults = []
        numeric = Counter()
        for event in root.events():
            row = event.row
            if event.event == "throw":
                reason = FAULTS.get(row[1:4])
                require(reason is not None, context + " unknown throw")
                totals[reason] += 1
                faults.append(reason)
            elif event.event == "enter" and row[5] == CORE:
                require(row[6] in ("06001711", "06001731", "06001740", "06001742", "06000A81", "06000B35"),
                        context + " unexpected numeric method")
                totals[row[6]] += 1
                numeric[row[6]] += 1
            elif event.event == "service" and row[1:5] == (LINQ, "06000113", "IL_00BE", "0A000040"):
                require(row[5] == CORE and row[7] == "System.ReadOnlySpan`1::get_Item", context + " wrong span read")
                numeric["read"] += 1
            elif event.event == "callback-return" and row[7] == "LongCursor::get_Current":
                numeric["read"] += 1
            elif event.event == "callback":
                require(route == "cursor", context + " unexpected callback")
        if route == "vector":
            require(numeric["06001731"] == 1 and numeric["06001742"] == 0 and
                    numeric["06001740"] == int("vector_overflow" not in faults),
                    context + " invalid vector numeric dependencies")
        else:
            require(numeric["06001731"] == 0 and numeric["06001740"] == int(route != "null") and
                    numeric["read"] == numeric["06001742"] == numeric["06001711"],
                    context + " expected one CreateChecked and checked addition per successful read")
        expected_fault = fail and (route != "cursor" or
                                   (name not in ("OpenFault", "MoveFault", "ReadFault", "Masked") and x == 2147483647))
        require(len(faults) == int(expected_fault), context + " missing or extra throw")
        if faults:
            require((faults[0] == "null_source") == (route == "null") and
                    (faults[0] != "vector_overflow" or route == "vector"), context + " wrong fault")
    require(totals["06001742"] and totals["06001711"] >= totals["06001742"] and
            totals["06001731"] == totals["vector"], "missing constrained Int64 calls")
    require(bool(totals["vector_overflow"]) == accelerated and totals["add_overflow"],
            "missing physical overflow")
    return member, dict(totals)


def verify_host(host, data, rejected=(), status=3, diagnostic=None):
    expected_lines = [f"PASS SumCases::{name} {len(INPUTS)}" for name in data if name not in rejected]
    expected_lines.append(f"NovaCLR priority methods={len(data)} rows={len(data) * len(INPUTS)} exceptions=0")
    require(host.returncode == int(bool(rejected)) and host.stdout.decode("ascii").splitlines() == expected_lines,
            "unexpected Nova results: " + host.stderr.decode("utf-8", errors="replace")[:500])
    errors = host.stderr.decode("utf-8").splitlines()
    # Match priority/consumer.c even when the expected result itself is Int32.MinValue.
    expected_errors = [f"SumCases::{name} input={x} expected={v} "
                       f"actual={2147483647 if v == -2147483648 else -2147483648} status={status}"
                       for name in data if name in rejected for x, v in zip(INPUTS, data[name], strict=True)]
    require(errors[::2] == expected_errors and len(errors) == 2 * len(expected_errors), "unexpected rejection")
    if diagnostic is None:
        diagnostic = "operand type mismatch" if status == 3 else "assembly: missing identity"
    require(all(diagnostic in line for line in errors[1::2]), "wrong rejection diagnostic")


def validate_legacy(dispatch, managed, member, data):
    require(not managed, "unexpected managed Sum without LINQ")
    calls = [i for i, row in enumerate(dispatch) if row[2:4] == ("28", member)]
    total = len(INPUTS) * (len(data) - len(CURSORS)) + sum(x > 0 for x in INPUTS)
    require(len(calls) == total == sum(r[2:4] == NATIVE for r in dispatch), "legacy call count")
    for i in calls:
        row = dispatch[i]
        require(dispatch[i + 1] == (*row[:2], *NATIVE, *row[4:]), "legacy site")
    return total


def run_profile(out, hosts, dll, images, data, accelerated):
    result, traces = hosts_run(out, hosts, dll, images, data)
    verify_host(result, data)
    return validate_loaded(data, *(read_rows(p) for p in traces), digest(dll), accelerated)


def run_all(out, fx, hosts, avx):
    images = dependencies(fx)
    dll, refs = prepare(out, fx)
    files = [*images, dll]
    for folder in (hosts, avx):
        if folder:
            files.extend(folder / (k + ".exe") for k in ("priority_plain", "bcl_audit_host"))
    hashes = {str(p): digest(p) for p in files}
    probes = ("Width", "Accelerated", "LongWidth")
    simple = {k: v for k, v in refs["portable"].items() if k not in probes and k != "DifferentWidth"}
    hardware = {name: refs["default"][name] for name in simple}
    width = refs["default"]["LongWidth"][0]
    differences = [(n, x) for n in simple for i, x in enumerate(INPUTS) if simple[n][i] != hardware[n][i]]
    result = dict(rows=len(simple) * len(INPUTS), default_width=width, reference_differences=differences,
                  sha256=hashes)
    member, result["software"] = run_profile(out / "software", hosts, dll, images, simple, False)
    if avx:
        require(width == 4 and refs["default"]["Accelerated"][0],
                "default reference must use 256-bit vectors")
        changed = {(family + str(n), x)
                   for n in LENGTHS if n >= 16 for x in INPUTS if x
                   for family in (("Cancel", "Lane") if x > 0 else ("Negative", "Lane"))}
        require(set(differences) == changed, "unexpected .NET software/vector overflow boundary")
        wide_member, result["avx2"] = run_profile(out / "avx2", avx, dll, images, hardware, True)
        require(wide_member == member, "changed Sum MemberRef")
    for profile, folder in (("portable", hosts), ("default", avx)):
        if folder:
            selected = {k: refs[profile][k] for k in probes}
            observed, _ = hosts_run(out / ("capability-" + profile), folder, dll, images, selected)
            verify_host(observed, selected)
    wrong = {"DifferentWidth": refs["portable"]["DifferentWidth"]}
    observed, traces = hosts_run(out / "wrong-cursor", hosts, dll, images, wrong)
    verify_host(observed, wrong, wrong)
    require(all(not read_rows(p) for p in traces), "wrong-width cursor executed")
    missing = [p for p in images if p.name != "System.Linq.dll"]
    observed, traces = hosts_run(out / "without-linq", hosts, dll, missing, simple)
    verify_host(observed, simple, CURSORS)
    result["legacy_calls"] = validate_legacy(*(read_rows(p) for p in traces), member, simple)
    result["legacy_rejections"] = len(INPUTS) * len(CURSORS)
    for image in ("System.Numerics.Vectors", "System.Private.CoreLib"):
        selected = {"Empty": simple["Empty"]}
        observed, traces = hosts_run(out / ("without-" + image), hosts, dll,
                                     [p for p in images if p.stem != image], selected)
        verify_host(observed, selected, selected, 5)
        require(all(not read_rows(p) for p in traces), "partial execution with an incomplete implementation")
    require(hashes == {str(p): digest(p) for p in files}, "input or executable drift")
    (out / "summary.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({k: v for k, v in result.items() if k not in ("sha256", "reference_differences")}))
    print("Default/software differences", len(differences))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--avx2", type=Path)
    opts = parser.parse_args()
    run_all(opts.out.resolve(), opts.runtime.resolve(), opts.hosts.resolve(),
            opts.avx2.resolve() if opts.avx2 else None)


if __name__ == "__main__":
    main()
