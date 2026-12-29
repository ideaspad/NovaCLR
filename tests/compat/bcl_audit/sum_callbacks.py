"""Public Sum callback differential via sum_public.c.

From MSVC x64 Developer PowerShell at the checkout root:
python -B tests/compat/bcl_audit/sum_callbacks.py --build RELEASE --runtime FX --out NEW
Requires novaclr.lib, Python 3.11+, SDK 10.0.403 and .NET 10.0.14. Exit zero
requires all result, callback order, recovery and ABI checks. The order records
user code effects only, not the provenance of the Enumerable.Sum implementation.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from sum_il import PATCH, SDK
from sum_public import INPUTS, capture, digest, match, observe
import sum_public
from sum_trace import checked_images


HERE = Path(__file__).resolve().parent
MOVE = "if (first == 1 && moves == 2) throw new ArgumentException();"
DISPOSE = "if (first != 0) throw new InvalidOperationException();"
GC = "SumPublic.Collect();"
REENTER = "if (moves == 1) return Enumerable.Sum(new Plain(first));"
CASES = {
    "Plain": {},
    "OpenFault": dict(start="if (first == 1) throw new ArgumentException();"),
    "MoveFault": dict(move=MOVE),
    "ReadFault": dict(read=MOVE),
    "DisposeFault": dict(close=DISPOSE),
    "MoveMasked": dict(move=MOVE, close=DISPOSE),
    "ReadMasked": dict(read=MOVE, close=DISPOSE),
    "NestedRead": dict(read=REENTER),
    "NestedCaught": dict(read="""if (moves == 1)
            {
                try { return Enumerable.Sum(new Plain(first)); }
                catch (OverflowException) { return first - 1; }
            }"""),
    "NestedDispose": dict(close="_ = Enumerable.Sum(new Plain(0));"),
    "CollectSelf": dict(start=GC, move=GC, read=GC, close=GC),
    "CollectFresh": dict(start=GC, move=GC, read=GC, close=GC, fresh=True),
}
ERRORS = {"System.ArgumentException": -2147024809, "System.InvalidOperationException": -2146233079,
          "System.OverflowException": -2146233066}


def cursor(name, start="", move="", read="", close="", fresh=False):
    # Keep each scenario in its own TypeDef. A rejected callback body should
    # not prevent the unrelated cursors from being exercised.
    receiver = f"new {name}(first)" if fresh else "this"
    return f"""sealed class {name} : IEnumerable<int>, IEnumerator<int>
{{
    readonly int first;
    int moves;
    public {name}(int x) => first = x;

    public IEnumerator<int> GetEnumerator()
    {{
        SumPublic.Record(0);
        {start}
        return {receiver};
    }}
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();

    public bool MoveNext()
    {{
        SumPublic.Record(1);
        ++moves;
        {move}
        return moves <= 2;
    }}

    public int Current
    {{
        get
        {{
            SumPublic.Record(2);
            {read}
            return moves == 1 ? first : 1;
        }}
    }}
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose()
    {{
        SumPublic.Record(3);
        {close}
    }}
}}"""


def source():
    code = (HERE / "SumCallbacks.cs.in").read_text(encoding="utf-8")
    names = ["Control"]
    methods = []
    classes = []
    for name, hooks in CASES.items():
        classes.append(cursor(name, **hooks))
        names.extend([name + part for part in ("Value", "Order", "Recover")])
        methods.append(f"""public static int {name}Value(int x)
    {{
        trace = 1;
        return Enumerable.Sum(new {name}(x));
    }}

    public static int {name}Order(int x)
    {{
        trace = 1;
        try {{ _ = Enumerable.Sum(new {name}(x)); }}
        catch (Exception) {{ }}
        return trace;
    }}

    public static int {name}Recover(int x)
    {{
        trace = 1;
        try {{ return Enumerable.Sum(new {name}(x)); }}
        catch (Exception)
        {{
            trace = 1;
            return Enumerable.Sum(new {name}(0));
        }}
    }}""")
    calls = "\n        ".join(f"Probe(nameof({n}), {n});" for n in names)
    code = code.replace("/* CURSORS */", "\n\n".join(classes))
    code = code.replace("/* METHODS */", "\n\n    ".join(methods))
    return code.replace("/* CALLS */", calls), names


def decode(value):
    # O = GetEnumerator, M = MoveNext, R = Current, D = Dispose.
    events = ""
    while value >= 4:
        value, code = divmod(value, 4)
        events = "OMRD"[code] + events
    return events if value == 1 else "invalid"


def reference(out, dll, runtime, names):
    rows, info = capture(out, "reference", ["dotnet", "exec", "--fx-version", PATCH, dll])
    require(len(info) == 3 and info[0] == PATCH and
            Path(info[1]).samefile(runtime / "System.Linq.dll") and
            Path(info[2]).samefile(runtime / "System.Private.CoreLib.dll"), info)
    answers = {name: [] for name in names}
    for (method, x), row in zip(((n, i) for n in names for i in INPUTS), rows, strict=True):
        name, raw, kind, value = row.split("\t")
        require(name == method and int(raw) == x, row)
        require(kind == "ok" or (name.endswith("Value") and ERRORS.get(kind) == int(value)), row)
        answers[name].append((kind, int(value)))
    # Reject a fixture that no longer exercises the intended exception paths.
    for scenario, x, outcome, order in (
        ("Plain", 2147483647, "OverflowException", "OMRMRD"),
        ("OpenFault", 1, "ArgumentException", "O"),
        ("MoveFault", 1, "ArgumentException", "OMRMD"),
        ("ReadFault", 1, "ArgumentException", "OMRMRD"),
        ("DisposeFault", 1, "InvalidOperationException", "OMRMRMD"),
        ("DisposeFault", 2147483647, "InvalidOperationException", "OMRMRD"),
        ("MoveMasked", 1, "InvalidOperationException", "OMRMD"),
        ("ReadMasked", 1, "InvalidOperationException", "OMRMRD"),
        ("NestedRead", 2147483647, "OverflowException", "OMR" + "OMRMRD" + "D"),
        ("NestedCaught", 2147483647, "ok", "OMR" + "OMRMRD" + "MRMD"),
        ("NestedDispose", 2147483647, "OverflowException", "OMRMRD" + "OMRMRMD"),
        ("CollectSelf", 0, "ok", "OMRMRMD"),
        ("CollectFresh", 0, "ok", "OMRMRMD"),
    ):
        i = INPUTS.index(x)
        require(answers[scenario + "Value"][i][0].split(".")[-1] == outcome and
                decode(answers[scenario + "Order"][i][1]) == order, f"fixture drift {scenario}({x})")
    return answers


def compare(out, answers, records, hashes):
    checks, failures = Counter(), Counter()
    first = {}
    with (out / "comparison.tsv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("method", "action", "input", "reference", "status", "actual", "diagnostic",
                         "expected_order", "actual_order", "pass"))
        for _, name, action, i, status, data, diag in records:
            batch = action == "batch"
            expected = answers[name] if batch else [answers[name][i]]
            ok = match(expected, status, data, diag, batch)
            if action == "single" and i == 0:
                first[name] = status, data, diag
            if action == "retry":
                ok &= first[name] == (status, data, diag)
            scenario = name.removesuffix("Value").removesuffix("Order").removesuffix("Recover")
            checks[scenario] += 1
            failures[scenario] += int(not ok)
            want = got = ""
            if name.endswith("Order"):
                want = ",".join(decode(v) for _, v in expected)
                if status == 0:
                    got = ",".join(map(decode, data))
            writer.writerow((name, action, "all" if batch else INPUTS[i], expected, status, data,
                             diag, want, got, int(ok)))
    report = {n: dict(checks=checks[n], failed=failures[n]) for n in ("Control", *CASES)}
    require(all(checks[n] == (8 if n == "Control" else 24) for n in report), "incomplete host rows")
    (out / "summary.json").write_text(json.dumps(dict(results=report, sha256=hashes), indent=2),
                                      encoding="utf-8")
    print(json.dumps(report))
    return int(any(failures.values()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("build", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    runtime = args.runtime.resolve()
    images = checked_images(runtime)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumCallbacks", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    lib = args.build.resolve() / "novaclr.lib"
    files = [dll, lib, *images]
    hashes = {p.name: digest(p) for p in files}
    answers = reference(out, dll, runtime, names)
    exe = out / "callbacks.exe"
    subprocess.run(["cl", "/nologo", "/std:c11", "/W4", "/WX", "/MD", "/Idocs/contracts",
                    f"/Fo{out / 'callbacks.obj'}", f"/Fe{exe}", sum_public.HERE / "sum_public.c", lib],
                   check=True, timeout=240)
    hashes[exe.name] = digest(exe)
    records = list(observe(out, exe, dll, images, names, False))
    require(hashes == {p.name: digest(p) for p in [*files, exe]}, "input drift")
    return compare(out, answers, records, hashes)


if __name__ == "__main__":
    raise SystemExit(main())
