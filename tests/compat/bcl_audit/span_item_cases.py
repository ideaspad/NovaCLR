"""Check Microsoft .NET 10.0.14 and both NovaCLR hosts on the same linked ReadOnlySpan<int/uint> caller.

python -B tests/compat/bcl_audit/span_item_cases.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
import csv
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework
from span_slice_cases import slice_events


PROGRAM = r"""
using System;
public static class Entry {
    public static int Array(int x) {
        int[] items = [x + 17, ~x];
        ReadOnlySpan<int> s = items;
        ref readonly int r = ref s[x & 1];
        items[x & 1] = x ^ 123;
        return r;
    }
    public static int Slice(int x) {
        ReadOnlySpan<int> s = new int[] {x, x ^ 17, -x, ~x};
        return s.Slice(1, 2)[x & 1];
    }
    public static int Static(int x) {
        ReadOnlySpan<int> s = [int.MinValue, -5, 0, int.MaxValue];
        return s[x & 3];
    }
    public static int Unsigned(int x) {
        ReadOnlySpan<uint> s = [uint.MaxValue, 3, 0x80000001u, 19];
        return (int)s[x & 3];
    }
    public static int StoreProbe(int x) {
        ReadOnlySpan<int> s = [-10, 111, 33, int.MaxValue];
        return s[x & 3] + 1;
    }
    public static int Bounds(int x) {
        ReadOnlySpan<int> s = [3, 7];
        try { return s[x]; }
        catch (IndexOutOfRangeException) { return x ^ 259; }
    }
    public static int Stack(int x) {
        ReadOnlySpan<int> s = stackalloc int[] {x, x ^ 97};
        return s[x & 1];
    }
    static void Row(string name, Converter<int,int> f) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", System.Array.ConvertAll(values, f)));
    }
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        var getter = typeof(ReadOnlySpan<int>).GetProperty("Item").GetMethod;
        Console.Error.WriteLine($"{getter.MetadataToken:X8}");
        Row(nameof(Array), Array);
        Row(nameof(Slice), Slice);
        Row(nameof(Static), Static);
        Row(nameof(Unsigned), Unsigned);
        Row(nameof(StoreProbe), StoreProbe);
        foreach (string name in new[] {nameof(Static), nameof(Unsigned), nameof(StoreProbe)})
            Console.Error.WriteLine(Convert.ToHexString(typeof(Entry).GetMethod(name).GetMethodBody().GetILAsByteArray()));
        Row(nameof(Bounds), Bounds);
        Row(nameof(Stack), Stack);
    }
}
"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def reject_mutations(hosts, fx, out, caller, answers, bodies):
    signed, unsigned, store = map(bytes.fromhex, bodies)
    require(signed[-7] == unsigned[-7] == 0x28 and signed[-2:] == b"\x4a\x2a"
            and unsigned[-2:] == b"\x4b\x2a", "unexpected closed MemberRef sequence")
    require(signed[-6:-2] != unsigned[-6:-2], "element closures missing")
    require(store[-4:] == b"\x4a\x17\x58\x2a", "unexpected store probe")
    # Swap only the closed MemberRef. Keep the caller's local and address
    # source unchanged. The third mutation writes through the readonly result.
    invalid = [
        ("Static", signed, signed[:-7] + unsigned[-7:]),
        ("Unsigned", unsigned, unsigned[:-7] + signed[-7:]),
        ("StoreProbe", store, store[:-4] + b"\x17\x54\x17\x2a"),
    ]
    original = caller.read_bytes()
    lines = {r.split(b"\t")[1].decode(): r for r in answers.read_bytes().splitlines(keepends=True)}
    for name, before, after in invalid:
        require(original.count(before) == 1 and len(before) == len(after), "IL site drift")
        dll = out / (name + ".dll")
        dll.write_bytes(original.replace(before, after))
        rows = out / (name + ".tsv")
        rows.write_bytes(lines[name] + lines["Slice"])
        traces = [out / (name + "." + suffix + ".tsv") for suffix in ("dispatch", "linked")]
        for host, extra in (("priority_plain.exe", []), ("bcl_audit_host.exe", traces)):
            run = subprocess.run([hosts / host, *args(fx), dll, rows, *extra], capture_output=True, timeout=90)
            log = run.stdout + run.stderr
            (out / (name + "." + host + ".log")).write_bytes(log)
            require(run.returncode == 1 and log.count(("Entry::" + name + " input=").encode()) == 5
                    and log.count(b"status=3") == 5 and b"PASS Entry::Slice 5" in log, log)
        for path in traces:
            rows = path.read_text(encoding="utf-8").splitlines()
            require(rows and all("Entry::Slice" in line for line in rows), "rejected method ran")


def run(hosts, runtime, out):
    out.mkdir(parents=True)
    fx = framework(runtime)
    caller = build(out / "caller", "SpanClient", PROGRAM,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=60)
    answers = out / "oracle.tsv"
    answers.write_bytes(oracle.stdout)
    expected, *bodies = oracle.stderr.decode().splitlines()
    trace = [out / "dispatch.tsv", out / "linked.tsv"]
    for host, extra in (("priority_plain.exe", []), ("bcl_audit_host.exe", trace)):
        result = subprocess.run([hosts / host, *args(fx), caller, answers, *extra],
                                capture_output=True, timeout=90)
        log = result.stdout + result.stderr
        (out / (host + ".log")).write_bytes(log)
        require(result.returncode == 0 and b"methods=7 rows=35" in log, log)
    with trace[1].open(encoding="utf-8") as stream:
        rows = list(csv.reader(stream, delimiter="\t"))
    core = digest(fx[1])
    source = digest(caller)
    item = "System.ReadOnlySpan`1::get_Item"
    events = [r for r in rows if r[7] == item and r[-1] in ("enter", "return", "unwind")]
    require(len(events) == 70, "linked get_Item entry/exit count")
    for i, method in enumerate(("Array", "Slice", "Static", "Unsigned", "StoreProbe", "Bounds", "Stack")):
        for case in range(5):
            start = 2 * (i * 5 + case)
            begin, end = events[start:start + 2]
            require(begin[0:2] == ["Entry::" + method, source] and begin[5:8] == [core, expected, item]
                    and begin[-1] == "enter" and begin[:-1] == end[:-1], begin)
            require(end[-1] == ("unwind" if method == "Bounds" and case >= 2 else "return"), end)
    slices = [i for i, r in enumerate(rows) if r[6] == "06001CEA" and r[-1] == "enter"]
    require(len(slices) == 5, "wrong Slice count")
    for i in slices:
        require(rows[i][0] == "Entry::Slice" and
                rows[i:i + 5] == slice_events("Entry::Slice", source, *rows[i][2:5], "06001CEA"),
                "wrong Slice constructor or address service")
    require(sum(r[2] == expected and r[7] == "System.Runtime.CompilerServices.Unsafe::Add" and r[-1] == "service"
                and r[1] == r[5] == core for r in rows) == 32, "wrong managed offset count")
    require(sum(r[7] == "System.ThrowHelper::ThrowIndexOutOfRangeException" and r[-1] == "throw"
                and r[1] == r[5] == core for r in rows) == 3, "wrong throw source")
    with trace[0].open(encoding="utf-8") as stream:
        require(not any(r[2] == "10006" for r in csv.reader(stream, delimiter="\t")), "native SpanItem")
    reject_mutations(hosts, fx, out, caller, answers, bodies)
    print("PASS 35 direct CoreLib indexer entries, 32 returns, 3 caught bounds failures, "
          "15 rejected calls and 15 successful recovery calls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    options = parser.parse_args()
    run(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
