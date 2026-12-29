"""Compare caller filters with managed cleanup during public Int32 Sum.

Run python -B tests/compat/bcl_audit/sum_filter.py --build RELEASE --runtime FX --out NEW
at the source root in MSVC x64 Developer PowerShell, with Python 3.11+, SDK
10.0.403 and .NET 10.0.14. Exit zero requires both the selected handler and
the ordered user events to agree, including batches and same-handle retries.
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from sum_callbacks import GC, DISPOSE, cursor
from sum_il import PATCH, SDK
import sum_public
from sum_public import INPUTS, capture, digest, observe
from sum_trace import checked_images


HERE = Path(__file__).resolve().parent
STEP = "if (moves == 2 && first < 0) return -1;"
CHECKED = "if (moves == 2) return checked(first + (first < 0 ? -1 : 1));"
INNER = "if (moves == 1) return Enumerable.Sum(new Inner(first));"
MASKED = "if (moves == 1) return Enumerable.Sum(new InnerMasked(first));"
CASES = {
    "Control": None,
    "Reduction": dict(read=STEP),
    "Getter": dict(read=CHECKED),
    "ReplaceReduction": dict(read=STEP, close=DISPOSE),
    "ReplaceGetter": dict(read=CHECKED, close=DISPOSE),
    "CollectGetter": dict(start=GC, move=GC, read=GC + " " + CHECKED, close=GC, fresh=True),
    "Nested": dict(start=GC, move=GC, read=GC + " " + INNER, close=GC, fresh=True),
    "NestedReplace": dict(start=GC, move=GC, read=GC + " " + MASKED, close=GC, fresh=True),
}
# D is Dispose, I marks that the preceding D belongs to the inner enumerator.
# R rejects, F accepts overflow before cleanup, V tests the replacement exception.
# H and K handle overflow and replacement respectively, B is fallback, T is finally.
EVENTS = "?DIRFHVKBT"


def methods(name, hooks):
    call = "ControlSource(x)" if hooks is None else f"Enumerable.Sum(new {name}(x))"
    test = "CollectAndAccept" if hooks and hooks.get("fresh") else "Accept"
    return f"""static int Run{name}(int x)
    {{
        trace = closes = 0;
        try {{ return {call}; }}
        catch (OverflowException) when ({test}(3, -1)) {{ return -71; }}
        catch (OverflowException ex) when ({test}(4, 0))
        {{
            Mark(5);
            return ex.HResult;
        }}
        catch (InvalidOperationException ex) when ({test}(6, 1))
        {{
            Mark(7);
            return ex.HResult;
        }}
        catch (Exception) {{ Mark(8); return -77; }}
        finally {{ Mark(9); }}
    }}

    public static int {name}Value(int x) => Run{name}(x);
    public static int {name}Order(int x)
    {{
        _ = Run{name}(x);
        return trace;
    }}"""


def source():
    code = (HERE / "SumFilter.cs.in").read_text(encoding="utf-8")
    types = [cursor(n, **h) for n, h in CASES.items() if h is not None]
    for name, dispose in (("Inner", ""), ("InnerMasked", DISPOSE)):
        types.append(cursor(name, start=GC, move=GC, read=GC + " " + STEP, fresh=True,
                            close="SumPublic.Mark(2); " + GC + " " + dispose))
    names = [n + suffix for n in CASES for suffix in ("Value", "Order")]
    calls = "\n        ".join(f"Probe(nameof({n}), {n});" for n in names)
    code = code.replace("/* CURSORS */", "\n\n".join(types))
    code = code.replace("/* METHODS */", "\n\n    ".join(methods(n, h) for n, h in CASES.items()))
    return code.replace("/* CALLS */", calls), names


def decode(value):
    return "".join(EVENTS[int(c)] for c in str(value)) if value > 0 else "invalid"


def reference(out, dll, runtime, names):
    rows, info = capture(out, "reference", ["dotnet", "exec", "--fx-version", PATCH, dll])
    require(len(info) == 3 and info[0] == PATCH and
            Path(info[1]).samefile(runtime / "System.Linq.dll") and
            Path(info[2]).samefile(runtime / "System.Private.CoreLib.dll"), info)
    answers = {name: [] for name in names}
    for (method, x), row in zip(((n, i) for n in names for i in INPUTS), rows, strict=True):
        name, raw, value = row.split("\t")
        require(name == method and int(raw) == x, row)
        answers[name].append(int(value))
    # Neither the final exception type alone nor an ordinary successful sum
    # distinguishes the two phases. Require search, unwind and handler events.
    for name in CASES:
        order = answers[name + "Order"]
        require(decode(order[0]) == ("DIDT" if name.startswith("Nested") else "DT"), name)
        for x in (-2147483648, 2147483647):
            i = INPUTS.index(x)
            expected = "RFDHT"
            if name.startswith("Replace"):
                expected = "RFDVKT"
            elif name == "Nested":
                expected = "RFDIDHT"
            elif name == "NestedReplace":
                expected = "RFDIVDKT"
            require(decode(order[i]) == expected, f"{name}({x}) {decode(order[i])} expected {expected}")
            result = -2146233079 if "K" in expected else -2146233066
            require(answers[name + "Value"][i] == result, f"{name}({x}) handler")
    return answers


def compare(out, records, answers, hashes):
    checks, errors = Counter(), Counter()
    with (out / "comparison.tsv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("method", "action", "input", "reference", "actual", "expected_order",
                         "actual_order", "status", "diagnostic", "pass"))
        for _, name, action, i, status, data, diagnostic in records:
            batch = action == "batch"
            expected = answers[name] if batch else [answers[name][i]]
            ok = status == 0 and data == expected
            checks[name] += 1
            errors[name] += int(not ok)
            want = got = ""
            if name.endswith("Order"):
                want = ",".join(map(decode, expected))
                if status == 0:
                    got = ",".join(map(decode, data))
            writer.writerow((name, action, "all" if batch else INPUTS[i], expected, data, want,
                             got, status, diagnostic, int(ok)))
    require(checks == {name: 8 for name in answers}, "incomplete ABI results")
    report = {name: dict(checks=checks[name], failed=errors[name]) for name in answers}
    (out / "summary.json").write_text(json.dumps(dict(results=report, sha256=hashes), indent=2),
                                      encoding="utf-8")
    print(json.dumps(report))
    return int(any(errors.values()))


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
    dll = build(out / "caller", "SumFilter", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    lib = args.build.resolve() / "novaclr.lib"
    files = [dll, lib, *images]
    hashes = {p.name: digest(p) for p in files}
    answers = reference(out, dll, runtime, names)
    exe = out / "filter.exe"
    subprocess.run(["cl", "/nologo", "/std:c11", "/W4", "/WX", "/MD", "/Idocs/contracts",
                    f"/Fo{out / 'filter.obj'}", f"/Fe{exe}", sum_public.HERE / "sum_public.c", lib],
                   check=True, timeout=240)
    hashes[exe.name] = digest(exe)
    records = list(observe(out, exe, dll, images, names, False))
    require(hashes == {p.name: digest(p) for p in [*files, exe]}, "input drift")
    return compare(out, records, answers, hashes)


if __name__ == "__main__":
    raise SystemExit(main())
