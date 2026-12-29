"""Compare integer LINQ terminals and deferred queries with .NET 10.0.14."""
import argparse
from collections import Counter
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from migration import require
from single_predicate import prepare
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import LINQ, dependencies, hosts_run, read_rows, verify_host


USER_STREAM = r"""
public sealed class UserStream : IEnumerable<int>, IEnumerator<int>
{
    public int Limit, Seed, Pos, Opens, Moves, Reads, Closes;
    public IEnumerator<int> GetEnumerator() { ++Opens; Pos = 0; return this; }
    IEnumerator IEnumerable.GetEnumerator() => GetEnumerator();
    public bool MoveNext() { ++Moves; if (Pos >= Limit) return false; ++Pos; return true; }
    public int Current { get { ++Reads; return unchecked((Seed & 255) + Pos * 3); } }
    object IEnumerator.Current => Current;
    public void Reset() => throw new NotSupportedException();
    public void Dispose() { ++Closes; }
}
"""

def source():
    methods = {
        "MinArray": "public static int MinArray(int x) => new int[] { x, -5, 17, 2 }.Min();",
        "MaxArray": "public static int MaxArray(int x) => new int[] { x, -5, 17, 2 }.Max();",
        "MinNullParam": """public static int MinNullParam(int x) {
            IEnumerable<int> s = null;
            try { return s.Min(); }
            catch (ArgumentNullException e) { return e.ParamName == "source" ? unchecked(100 + x) : -1; }
        }""",
        "MinEmptyMsg": """public static int MinEmptyMsg(int x) {
            try { return new int[0].Min(); }
            catch (InvalidOperationException e) { return unchecked(e.Message.Length + x); }
        }""",
        "Agg2": "public static int Agg2(int x) => new int[] { x, 3, 5 }.Aggregate((a, b) => unchecked(a * 10 + b));",
        "Agg3": "public static int Agg3(int x) => new int[] { x, 3, 5 }.Aggregate(7, (a, b) => unchecked(a * 2 + b));",
        "Agg4": "public static int Agg4(int x) => new int[] { x, 3, 5 }.Aggregate(7, (a, b) => unchecked(a * 2 + b), a => unchecked(a * 3));",
        "AggEmpty": """public static int AggEmpty(int x) {
            try { return new int[0].Aggregate((a, b) => a + b); }
            catch (InvalidOperationException e) { return unchecked(e.Message.Length + x); }
        }""",
        "AggNullFunc": """public static int AggNullFunc(int x) {
            try { return new int[] { x }.Aggregate((Func<int, int, int>)null); }
            catch (ArgumentNullException e) { return e.ParamName == "func" ? unchecked(200 + x) : -1; }
        }""",
        "ReverseArr": "public static int ReverseArr(int x) => new int[] { x, 10, 20 }.Reverse().Aggregate(0, (a, b) => unchecked(a * 100 + b));",
        "ReverseEnum": """public static int ReverseEnum(int x) {
            IEnumerable<int> s = new int[] { x, 10, 20 };
            return s.Reverse().Aggregate(0, (a, b) => unchecked(a * 100 + b));
        }""",
        "SkipWhileBasic": "public static int SkipWhileBasic(int x) => new int[] { 1, 2, x & 15, 9 }.SkipWhile(v => v < 5).Sum();",
        "SkipWhileIdx": "public static int SkipWhileIdx(int x) => new int[] { 10, 20, x & 15, 40 }.SkipWhile((v, i) => i < 2).Sum();",
        "TakeWhileBasic": "public static int TakeWhileBasic(int x) => new int[] { 1, 2, x & 15, 9 }.TakeWhile(v => v < 5).Sum();",
        "TakeWhileIdx": "public static int TakeWhileIdx(int x) => new int[] { 10, 20, x & 15, 40 }.TakeWhile((v, i) => i < 2).Sum();",
        "MinUserStream": """public static int MinUserStream(int x) {
            var u = new UserStream { Limit = 3, Seed = x };
            return unchecked(u.Min() + u.Opens * 100 + u.Moves * 1000 + u.Closes * 10000);
        }""",
        "AggUserStream": """public static int AggUserStream(int x) {
            var u = new UserStream { Limit = 3, Seed = x };
            return unchecked(u.Aggregate(1, (a, b) => unchecked(a + b)) + u.Opens * 100 + u.Closes * 10000);
        }""",
        "SkipWhileUserStream": """public static int SkipWhileUserStream(int x) {
            var u = new UserStream { Limit = 4, Seed = x };
            return unchecked(u.SkipWhile(v => v < (x & 255) + 6).Sum() + u.Closes * 10000);
        }""",
    }
    code, names = caller(methods)
    return "using System.Collections;\nusing System.Collections.Generic;\n" + code + USER_STREAM, names

TARGETS = {
    "MinArray": ["Min"], "MaxArray": ["Max"],
    "MinNullParam": ["Min"], "MinEmptyMsg": ["Min"],
    "Agg2": ["Aggregate"], "Agg3": ["Aggregate"], "Agg4": ["Aggregate"],
    "AggNullFunc": ["Aggregate"], "AggEmpty": ["Aggregate"],
    "ReverseArr": ["Reverse", "Aggregate"], "ReverseEnum": ["Reverse", "Aggregate"],
    "SkipWhileBasic": ["SkipWhile"], "SkipWhileIdx": ["SkipWhile"],
    "TakeWhileBasic": ["TakeWhile"], "TakeWhileIdx": ["TakeWhile"],
    "MinUserStream": ["Min"], "AggUserStream": ["Aggregate"], "SkipWhileUserStream": ["SkipWhile"],
}
FAULTS = {"MinNullParam", "MinEmptyMsg", "AggNullFunc", "AggEmpty"}


def check_paths(cases, dispatch, managed, caller_hash):
    rows = read_rows(dispatch)
    require(rows and not any(r[2] == "1002F" for r in rows), "legacy LINQ path")
    actual = Counter()
    for case, origin, _, _, _, target, _, name, event in read_rows(managed):
        if origin != caller_hash or target != LINQ:
            continue
        operation = name.removeprefix("System.Linq.Enumerable::")
        if operation in ("Min", "Max", "Aggregate", "SkipWhile", "TakeWhile", "Reverse"):
            actual[case, operation, event] += 1
    expected = Counter()
    for case in cases:
        for op in TARGETS[case]:
            expected["SumCases::" + case, op, "enter"] += len(INPUTS)
            expected["SumCases::" + case, op, "unwind" if case in FAULTS else "return"] += len(INPUTS)
    require(actual == expected, f"IL entry/exit mismatch: missing {expected - actual}, unexpected {actual - expected}")


def check(out, fx, hosts):
    dll, names = prepare(out, source, "IntegerLinqExtra")
    reference = oracle(out, "reference", dll, names, fx / "System.Linq.dll")
    cases = {name: row for name, row in reference.items() if name not in PROBES}
    require(cases.keys() == TARGETS.keys(), "test inventory")
    images = dependencies(fx)
    result, paths = hosts_run(out / "normal", hosts, dll, images, cases)
    verify_host(result, cases)
    check_paths(cases, *paths, digest(dll))
    sample = {name: cases[name] for name in ("MinArray", "Agg2", "ReverseArr")}
    partial = [p for p in images if p.name != "System.Private.CoreLib.dll"]
    rejected, paths = hosts_run(out / "no-core", hosts, dll, partial, sample)
    verify_host(rejected, sample, sample, 5)
    require(not any(map(read_rows, paths)), "ran without CoreLib")
    reversed_cases = dict(reversed(tuple(cases.items())))
    result, paths = hosts_run(out / "reverse", hosts, dll, images, reversed_cases)
    verify_host(result, reversed_cases)
    check_paths(cases, *paths, digest(dll))
    print(f"PASS LINQ integer operations, {len(cases) * len(INPUTS)} inputs in both orders, missing CoreLib rejected")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
