"""Compare sliced UTF-16 reads with .NET 10 and require linked CoreLib get_Item."""

import argparse
import csv
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework
from span_item_cases import digest


PROGRAM = r"""
using System;
using System.Runtime.InteropServices;

public static class Entry {
    public static int Text(int x) {
        ReadOnlySpan<char> all = "A\0\uD800\uFFFF\uDC00Z".AsSpan(1, 5);
        return all.Slice(0, 4)[x & 3];
    }

    public static int Pair(int x) {
        ReadOnlySpan<char> all = "XY\U0001F600Z".AsSpan(1, 4);
        return all.Slice(1)[x & 1];
    }

    public static int Array(int x) {
        char[] data = new char[3];
        data[1] = 'Z';
        data[2] = 'Q';
        ReadOnlySpan<char> all = data;
        ref readonly char c = ref all.Slice(1, 2)[x & 1];
        data[1 + (x & 1)] = (char)x;
        return c;
    }

    public static int Bounds(int x) {
        ReadOnlySpan<char> all = "1234".AsSpan(1, 2);
        try { return all[x]; }
        catch (IndexOutOfRangeException) { return x ^ 257; }
    }

    public static int Empty(int x) {
        ReadOnlySpan<char> all = "A\0Z".AsSpan(1, 1);
        try { return all.Slice(1, 0)[x]; }
        catch (IndexOutOfRangeException) { return x ^ 91; }
    }

    public static int Subslice(int x) {
        ReadOnlySpan<char> all = "AB\uFFFFZ".AsSpan(1, 2);
        try { return all.Slice(x, 1)[0]; }
        catch (ArgumentOutOfRangeException) { return x ^ 739; }
    }

    public static int Recover(int x) {
        ReadOnlySpan<char> all = "XY".AsSpan(0, 2);
        try { return all[x == 0 ? 2 : 0]; }
        catch (IndexOutOfRangeException) { return x ^ 41; }
    }

    public static int Memory(int x) {
        string text = (x & 1) == 0 ? "a\0\uD800X" : "b\uDC00\uFFFFZ";
        ReadOnlyMemory<char> memory = text.AsMemory();
        int unit = memory.Slice(1, 2).Span[x & 1];
        return object.ReferenceEquals(text, memory.ToString()) ? unit : -1;
    }

    public static int Trimmed(int x) {
        ReadOnlyMemory<char> memory = "\u00A0 X\0\u3000".AsMemory().Trim();
        try { return memory.Span[x]; }
        catch (IndexOutOfRangeException) { return x ^ 83; }
    }

    public static int OffsetArray(int x) {
        char[] data = new char[9];
        data[3] = 'X';
        data[4] = 'Y';
        ReadOnlySpan<char> outer = new ReadOnlySpan<char>(data, 1, 6);
        ReadOnlySpan<char> middle = outer.Slice(1, 4);
        ref readonly char cell = ref middle.Slice(1, 2)[x & 1];
        data[3 + (x & 1)] = (char)(x ^ 0xFFFF);
        return cell;
    }

    public static int FromWritable(int x) {
        char[] data = new char[9];
        Span<char> window = data.AsSpan(1, 7);
        ReadOnlySpan<char> middle = window[1..^1];
        ref readonly char cell = ref middle[1..^1][^1];
        data[5] = (char)(x ^ 0xD800);
        return cell;
    }

    public static int ArrayMemory(int x) {
        char[] data = new char[11];
        ReadOnlyMemory<char> memory = new ReadOnlyMemory<char>(data, 1, 9);
        ReadOnlyMemory<char> part = memory.Slice(1, 6).Slice(1, 4);
        ref readonly char cell = ref part.Span.Slice(1, 2)[x & 1];
        data[4 + (x & 1)] = (char)(x ^ 0xABCD);
        string text = "retained";
        int start = 99, length = 77;
        bool found = MemoryMarshal.TryGetString(part, out text, out start, out length);
        return found || text != null || start != 0 || length != 0 ? -1 : cell;
    }

    public static int StringMemory(int x) {
        string text = (x & 1) == 0 ? "xab!\uD83D\uDE00?cdz" : "xab!\0\uFFFF?cdz";
        ReadOnlyMemory<char> memory = text.AsMemory(1, 8).Slice(1, 6).Slice(1, 4);
        ReadOnlySpan<char> view = memory.Span[1..^1];
        int unit = view[x & 1];
        bool found = MemoryMarshal.TryGetString(memory, out string owner, out int start, out int length);
        return found && object.ReferenceEquals(text, owner) && start == 3 && length == 4 ? unit : -1;
    }

    public static int NarrowBounds(int x) {
        char[] data = new char[10];
        data[3] = 'L';
        data[4] = 'M';
        data[5] = 'R';
        ReadOnlyMemory<char> memory = data;
        ReadOnlySpan<char> view = memory.Slice(1, 8).Slice(2, 3).Span.Slice(1, 1);
        try { return view[x]; }
        catch (IndexOutOfRangeException) { return x ^ 89; }
    }

    public static int InteriorEmpty(int x) {
        ReadOnlySpan<char> view = "0123456789".AsMemory(1, 7).Slice(2, 3).Slice(1, 0).Span;
        try { return view[x & 1]; }
        catch (IndexOutOfRangeException) { return x ^ 67; }
    }

    public static int SliceBounds(int x) {
        ReadOnlyMemory<char> part = "0123456789".AsMemory(1, 7).Slice(2, 3);
        try { return part.Slice(x, 2).Span[1]; }
        catch (ArgumentOutOfRangeException) { return x ^ 247; }
    }

    public static int RangeBounds(int x) {
        ReadOnlySpan<char> view = "0123456789".AsMemory(1, 7).Slice(2, 3).Span;
        try { return view[x..^1][0]; }
        catch (ArgumentOutOfRangeException) { return x ^ 613; }
    }

    static void Row(string name, Converter<int,int> f) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", System.Array.ConvertAll(values, f)));
    }

    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        var getter = typeof(ReadOnlySpan<char>).GetProperty("Item").GetMethod;
        Console.Error.WriteLine($"{getter.MetadataToken:X8}");
        Row(nameof(Text), Text);
        Row(nameof(Pair), Pair);
        Row(nameof(Array), Array);
        Row(nameof(Bounds), Bounds);
        Row(nameof(Empty), Empty);
        Row(nameof(Subslice), Subslice);
        Row(nameof(Recover), Recover);
        Row(nameof(Memory), Memory);
        Row(nameof(Trimmed), Trimmed);
        Row(nameof(OffsetArray), OffsetArray);
        Row(nameof(FromWritable), FromWritable);
        Row(nameof(ArrayMemory), ArrayMemory);
        Row(nameof(StringMemory), StringMemory);
        Row(nameof(NarrowBounds), NarrowBounds);
        Row(nameof(InteriorEmpty), InteriorEmpty);
        Row(nameof(SliceBounds), SliceBounds);
        Row(nameof(RangeBounds), RangeBounds);
    }
}
"""


def run(hosts, runtime, out):
    out.mkdir(parents=True)
    fx = framework(runtime)
    caller = build(out / "caller", "CharSpanClient", PROGRAM,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=60)
    answers = out / "oracle.tsv"
    answers.write_bytes(oracle.stdout)
    expected = oracle.stderr.decode().strip()
    trace = [out / "dispatch.tsv", out / "linked.tsv"]
    for host, extra in (("priority_plain.exe", []), ("bcl_audit_host.exe", trace)):
        result = subprocess.run([hosts / host, *args(fx), caller, answers, *extra],
                                capture_output=True, timeout=90)
        log = result.stdout + result.stderr
        (out / (host + ".log")).write_bytes(log)
        require(result.returncode == 0 and b"methods=17 rows=85" in log, log)

    with trace[1].open(encoding="utf-8") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    core, source = digest(fx[1]), digest(caller)
    item = "System.ReadOnlySpan`1::get_Item"
    events = [row for row in rows if row[7] == item]
    # Failed Slice calls must never reach the indexer. Recover starts out of
    # bounds and then returns a valid code unit on the same method handle.
    exits = {
        "Text": "RRRRR", "Pair": "RRRRR", "Array": "RRRRR",
        "Bounds": "RRUUU", "Empty": "UUUUU", "Subslice": "RR", "Recover": "URRRR",
        "Memory": "RRRRR", "Trimmed": "RRUUU",
        "OffsetArray": "RRRRR",
        "FromWritable": "RRRRR",
        "ArrayMemory": "RRRRR",
        "StringMemory": "RRRRR",
        "NarrowBounds": "RUUUU",
        "InteriorEmpty": "UUUUU",
        "SliceBounds": "RR",
        "RangeBounds": "RR",
    }
    require(len(events) == 152, "missing CoreLib indexer events")
    cursor = 0
    for name, outcomes in exits.items():
        for outcome in outcomes:
            begin, end = events[cursor:cursor + 2]
            require(begin[:2] == ["Entry::" + name, source] and begin[5:8] == [core, expected, item]
                    and begin[-1] == "enter" and begin[:-1] == end[:-1], begin)
            require(end[-1] == ("return" if outcome == "R" else "unwind"), end)
            cursor += 2
    require(cursor == len(events), "unexpected get_Item events")
    require(sum(row[7] == "System.Runtime.CompilerServices.Unsafe::Add" and row[-1] == "service"
                and row[1] == row[5] == core and row[2] == expected for row in rows) == 55,
            "incorrect borrowed element offsets")
    require(sum(row[7] == "System.ThrowHelper::ThrowIndexOutOfRangeException" and row[-1] == "throw"
                and row[1] == row[5] == core for row in rows) == 21, "incorrect bounds exception source")
    with trace[0].open(encoding="utf-8") as stream:
        dispatch = list(csv.reader(stream, delimiter="\t"))
    require(not any(row[2:4] == ["10094", "00000007"] for row in dispatch), "native CharSpan.Item")
    # Match each recorded MemberRef at the caller's IL offset to its CoreLib
    # MethodDef and the observed normal or exceptional return.
    calls = [dispatch[i - 1:i + 1] for i, row in enumerate(dispatch) if row[0] == item]
    require(len(calls) * 2 == len(events), "missing indexer dispatch")
    for (call, target), event in zip(calls, events[1::2]):
        name, _, token, offset, member = event[:5]
        outcome = "20000" if event[-1] == "return" else "20001"
        require(call == [name, offset, "28", member, name, token]
                and target == [item, offset, outcome, expected, name, token], event)
    print("PASS 85 cases, 55 CoreLib char returns, 21 index exceptions and 9 rejected slices")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    options = parser.parse_args()
    run(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
