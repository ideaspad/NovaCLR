"""TASK-035: List<int> enumerators and inactive backing slots across explicit GC.

python -B tests/compat/bcl_audit/list_gc.py --hosts HOSTS --runtime FX --out NEW
Use the x64 plain and audit hosts, .NET 10 SDK and 10.0.14 runtime directory.
NEW must be absent. Exit zero requires both output and trace checks to pass.
This observes enumerator behavior in the current int-list store, not physical
reclamation of an official List<T> instance or tracing of reference elements.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from list_add import COLLECTIONS
from migration import require


CS = r"""
using System;
using System.Collections.Generic;

public static class Entry {
    public static int DroppedOwner(int x) {
        var a = new List<int>(9);
        a.Add(x); a.Add(0); a.Add(~x); a.Add(937);
        a.RemoveAt(3);
        var e = a.GetEnumerator();
        a = null;
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || !e.MoveNext() || e.Current != x) return -1;
        var copy = e;
        if (!e.MoveNext() || e.Current != 0) return -2;
        before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || copy.Current != x || e.Current != 0) return -3;
        if (!e.MoveNext() || e.Current != ~x || e.MoveNext() || e.Current != 0) return -4;
        if (!copy.MoveNext() || copy.Current != 0 || !copy.MoveNext() || copy.Current != ~x ||
            copy.MoveNext() || copy.Current != 0) return -5;
        return 701;
    }

    public static int Reallocated(int x) {
        var a = new List<int>(4);
        a.Add(123); a.Add(~x); a.Add(x); a.RemoveAt(0);
        var e = a.GetEnumerator();
        if (!e.MoveNext() || e.Current != ~x) return -1;
        a.Capacity = 15;
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || a.Capacity != 15 || a.Count != 2) return -2;
        if (e.Current != ~x || !e.MoveNext() || e.Current != x || e.MoveNext()) return -3;
        return 702;
    }

    public static int Invalidated(int x) {
        var a = new List<int>(7);
        a.Add(x); a.Add(~x);
        var e = a.GetEnumerator();
        if (!e.MoveNext() || e.Current != x) return -1;
        var copy = e;
        a.Clear();
        a.Add(413);
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || e.Current != x || copy.Current != x) return -2;
        try { e.MoveNext(); return -3; } catch (InvalidOperationException) {}
        try { copy.MoveNext(); return -4; } catch (InvalidOperationException) {}
        var fresh = a.GetEnumerator();
        if (!fresh.MoveNext() || fresh.Current != 413 || fresh.MoveNext()) return -5;
        return 703;
    }

    public static int EmptyPrefix(int x) {
        var a = new List<int>(11);
        a.Add(x); a.Add(93); a.Clear();
        var e = a.GetEnumerator();
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || a.Count != 0 || a.Capacity != 11) return -1;
        if (e.MoveNext() || e.Current != 0 || e.MoveNext()) return -2;
        return 704;
    }

    public static int SeparateOwners(int x) {
        var a = new List<int>(4);
        var b = new List<int>(4);
        a.Add(x); a.Add(~x);
        b.Add(~x); b.Add(x);
        var stillValid = a.GetEnumerator();
        var stale = b.GetEnumerator();
        if (!stillValid.MoveNext() || !stale.MoveNext()) return -1;
        // Restore the same length, capacity and values with a different version.
        b.Add(57);
        b.RemoveAt(2);
        a = null;
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before || stillValid.Current != x || stale.Current != ~x) return -2;
        try { stale.MoveNext(); return -3; } catch (InvalidOperationException) {}
        var fresh = b.GetEnumerator();
        if (!fresh.MoveNext() || fresh.Current != ~x) return -4;
        if (!stillValid.MoveNext() || stillValid.Current != ~x || stillValid.MoveNext()) return -5;
        if (!fresh.MoveNext() || fresh.Current != x || fresh.MoveNext()) return -6;
        return 705;
    }

    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Module.FullyQualifiedName);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] {
            DroppedOwner, Reallocated, Invalidated, EmptyPrefix, SeparateOwners
        })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""

# N constructor, A Add, R RemoveAt, L Clear, S set_Capacity, E GetEnumerator,
# M MoveNext, C Current, n CollectionCount, G Collect.
SEQUENCES = {
    "DroppedOwner": "NAAAAREnGnMCMCnGnCCMCMCMCMCMC",
    "Reallocated": "NAAAREMCSnGnCMCM",
    "Invalidated": "NAAEMCLAnGnCCMMEMCM",
    "EmptyPrefix": "NAALEnGnMCM",
    "SeparateOwners": "NNAAAAEEMMARnGnCCMEMCMCMMCM",
}
NAMES = tuple(SEQUENCES)


def check_trace(traces, frames, caller_hash):
    list_ops = {2: "N", 6: "S", 11: "A", 16: "R", 18: "L", 29: "E", 30: "C", 31: "M"}
    services = {("100B8", f"{op:08X}"): event for op, event in list_ops.items()}
    services.update({("1007D", "00000000"): "n", ("10079", "00000000"): "G"})
    observed = {f"Entry::{name}": "" for name in NAMES}
    for index, row in enumerate(traces):
        event = services.get(tuple(row[2:4]))
        if event:
            require(index > 0, "orphan service")
            site = traces[index - 1]
            opcode = "73" if event == "N" else "6F" if event in "SARLE" else "28"
            require(site[:2] == row[:2] and site[4:] == row[4:] and row[0] == row[4] and
                    site[2] == opcode and site[3].startswith("0A"),
                    "unpaired dispatch " + str(row))
            observed[row[0]] += event
    for name, sequence in SEQUENCES.items():
        require(observed["Entry::" + name] == sequence * len(INPUTS), "dispatch drift " + name)

    # Capacity and Count in the two observer cases must enter and return from CoreLib.
    want = []
    for name, readers in (("Reallocated", ("Capacity", "Count")), ("EmptyPrefix", ("Count", "Capacity"))):
        for _ in INPUTS:
            for reader in readers:
                token = "0600A443" if reader == "Capacity" else "0600A445"
                want.append(("Entry::" + name, caller_hash, CORE, token,
                             "System.Collections.Generic.List`1::get_" + reader))
    require(all(f.outcome == "return" and not f.children for f in frames) and
            [f.row[:2] + f.row[5:] for f in frames] == want, "unexpected reader path")


def verify(hosts, runtime, out):
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(path) == images[path.name] for path in fx), "framework drift")
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType><OutputPath>bin/Release/</OutputPath>" + PROJECT
    caller = build(out / "caller", "ListGc", CS, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "oracle.log").write_bytes(ref.stderr)
    ref.check_returncode()
    require(digest(Path(ref.stderr.decode().strip())) == CORE, "unexpected reference runtime")
    expected = {name: [701 + index] * len(INPUTS) for index, name in enumerate(NAMES)}
    require(ref.stdout.decode().splitlines() == [
        f"Entry\t{name}\t" + "\t".join(map(str, values)) for name, values in expected.items()
    ], "reference assertions failed")
    inputs = [Path(__file__), caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    (out / "inputs.sha256").write_text("".join(f"{digest(p)}  {p.name}\n" for p in inputs), encoding="utf-8")
    actual, traces, frames = capture(hosts, fx, out, caller, "list_gc", NAMES, expected)
    for name, results in expected.items():
        for x, answer in zip(INPUTS, results, strict=True):
            require(actual[name, x] == (answer, 0), f"{name} {x}: {actual[name, x]}")
    check_trace(traces, frames, digest(caller))
    collects = sum(seq.count("G") for seq in SEQUENCES.values()) * len(INPUTS)
    print(f"PASS List<int> differential: {len(actual)} rows, {collects} collections, "
          f"{len(frames)} CoreLib reader returns")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
