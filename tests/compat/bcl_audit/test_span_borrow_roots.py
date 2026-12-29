"""Check only surviving element borrows and repeated collections on both Windows x64 hosts.

python -B tests/compat/bcl_audit/test_span_borrow_roots.py --hosts DIR --runtime FX --out NEW [--before OLD]
Run from the checkout root with Python 3.11+, SDK 10.0.403, .NET 10.0.14. Use a
pre-batch-24 build for OLD to reproduce the missing Single roots. Errors exit nonzero.
"""
import argparse
from pathlib import Path
import subprocess

from char_byte_tables import ITEM, LENGTH, OWNER, helper_events
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework
from span_slice_cases import TARGETS, slice_events
from span_writable_cases import WRITABLE, writable_events


PROGRAM = r"""
using System;
using System.Threading.Tasks;

public static class Entry
{
    public static int SingleBorrow(int x)
    {
        ReadOnlySpan<float> s = new float[4];
        ref readonly float cell = ref s[2];
        s = ReadOnlySpan<float>.Empty;
        GC.Collect();
        return (int)cell ^ x ^ s.Length;
    }

    public static int WritableBorrow(int x)
    {
        Span<float> s = new float[4];
        ref float cell = ref s[2];
        s = Span<float>.Empty;
        GC.Collect();
        cell = 101f;
        return (int)cell ^ x ^ s.Length;
    }

    public static int TaskBorrow(int x)
    {
        ReadOnlySpan<Task<int>> s = new Task<int>[] { Task.FromResult(7), Task.FromResult(x) };
        ref readonly Task<int> item = ref s[x & 1];
        s = ReadOnlySpan<Task<int>>.Empty;
        GC.Collect();
        return item.Result ^ s.Length;
    }

    public static int ViewReturn(int x)
    {
        string[] a = new string[4];
        a[2] = "yes";
        ReadOnlySpan<string> s = a;
        ref readonly object str = ref ReadOnlySpan<object>.CastUp<string>(s.Slice(1))[1];
        a[2] = null;
        GC.Collect();
        return str == null ? x + 3 : x;
    }

    public static int DefaultItem(int x)
    {
        ReadOnlySpan<Task> s = default;
        try { return s[x] == null ? 0 : 1; }
        catch (IndexOutOfRangeException) { return x ^ 77; }
    }

    public static int Busy(int x)
    {
        float[] a = new float[12];
        for (int j = 0; j < 12; j++) a[j] = j;
        ReadOnlySpan<float> s = new ReadOnlySpan<float>(a, 1, 10).Slice(2, 6);
        int sum = 0;
        for (int i = 0; i < s.Length; i++)
        {
            GC.Collect(i % 3);
            sum += (int)s[i];
        }
        return x ^ sum;
    }

    static void Row(string name, Converter<int, int> fn)
    {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(xs, fn)));
        var method = typeof(Entry).GetMethod(name);
        byte[] body = method.GetMethodBody().GetILAsByteArray();
        Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\t{Convert.ToHexString(body)}");
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        Row(nameof(SingleBorrow), SingleBorrow);
        Row(nameof(WritableBorrow), WritableBorrow);
        Row(nameof(TaskBorrow), TaskBorrow);
        Row(nameof(ViewReturn), ViewReturn);
        Row(nameof(DefaultItem), DefaultItem);
        Row(nameof(Busy), Busy);
    }
}
"""
GC_FAILURES = {"SingleBorrow", "WritableBorrow", "Busy"}
NAMES = ("SingleBorrow", "WritableBorrow", "TaskBorrow", "ViewReturn", "DefaultItem", "Busy")


def check(hosts, out, label, images, dll, rows, bodies):
    results, dispatch, trace = invoke(hosts, out, label, images, dll, rows)
    client = digest(dll)
    managed = []
    for name, values in rows.items():
        old = label == "before"
        expected = [(x, 0) for x in values]
        if old and name in GC_FAILURES:
            expected = [(value, 3) for value, _ in answers(name, values, "reject")]
        require([results[name, x] for x in INPUTS] == expected, f"{label} {name} value or status")
        if old:
            continue
        method, body = bodies[name]
        entry = "Entry::" + name
        lines = [row for row in dispatch if row[4] == entry]
        # Both get_Item implementations can call Unsafe.Add or ThrowHelper.
        # The loop's seventh length test is the failed condition on each input.
        expected = {
            "WritableBorrow": [WRITABLE, "06001E7A"],
            "SingleBorrow": [ITEM, LENGTH],
            "TaskBorrow": [ITEM, LENGTH],
            "ViewReturn": ["06001CE9", ITEM],
            "Busy": ["06001CEA"] + [LENGTH, ITEM] * 6 + [LENGTH],
        }.get(name, [ITEM]) * len(INPUTS)
        found = []
        for i, row in enumerate(lines):
            if row[2] not in ("20000", "20001"):
                continue
            offset = row[1]
            token = row[3]
            found.append(token)
            fault = name == "DefaultItem"
            owner = "System.Span`1::" if token in (WRITABLE, "06001E7A") else OWNER
            target = owner + ("get_Item" if token in (WRITABLE, ITEM) else "get_Length")
            if token in TARGETS:
                target = TARGETS[token][0] + "::Slice"
            require(i and row == [target, offset, "20001" if fault else "20000", token, entry, method],
                    f"{name} linked target")
            raw = lines[i - 1][3]
            il = int(offset[3:], 16)
            require(lines[i - 1] == [entry, offset, "28", raw, entry, method] and raw.startswith("0A") and
                    body[il:il + 5] == b"\x28" + int(raw, 16).to_bytes(4, "little"), f"{name} original IL call")
            root = [entry, client, method, offset, raw, CORE, token, target]
            if token in TARGETS:
                managed.extend(slice_events(entry, client, method, offset, raw, token))
                continue
            if token == WRITABLE:
                managed.extend(writable_events(entry, client, method, offset, raw))
                continue
            managed.append(root + ["enter"])
            if token == ITEM:
                managed.extend(helper_events(entry, fault))
            managed.append(root + ["unwind" if fault else "return"])
        require(found == expected, f"{name} getter order or count")
    require(trace.read_bytes() == "".join("\t".join(row) + "\n" for row in managed).encode(), "event mismatch")
    if label == "before":
        log = (out / "before.priority_plain.log").read_bytes()
        require(log.count(b"invalid invocation reference") == 15, "wrong prior failure")
    print("PASS", label, len(results), "rows", len(managed), "events", flush=True)


def verify(hosts, runtime, out, before):
    fx = framework(runtime)
    out.mkdir(parents=True)
    dll = build(out / "caller", "SpanRoots", PROGRAM, "<OutputType>Exe</OutputType>" + PROJECT)
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                            check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "bodies.tsv").write_bytes(result.stderr)
    rows, bodies = {}, {}
    for line in result.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "reference row")
        rows[name] = list(map(int, values))
    for line in result.stderr.decode("ascii").splitlines():
        name, token, body = line.split("\t")
        require(name not in bodies and token.startswith("06"), "reference method")
        bodies[name] = token, bytes.fromhex(body)
    require(tuple(rows) == tuple(bodies) == NAMES, "reference order")
    if before:
        check(before, out, "before", fx, dll, rows, bodies)
    check(hosts, out, "full", fx, dll, rows, bodies)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("hosts", "runtime", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    verify(args.hosts, args.runtime, args.out, args.before)
