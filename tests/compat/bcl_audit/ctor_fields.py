"""TASK-027: virtual construction, hidden instance fields and GC on Windows x64.

python -B tests/compat/bcl_audit/ctor_fields.py --hosts HOSTS --runtime FX --out NEW
HOSTS contains priority_plain.exe and bcl_audit_host.exe. FX is the .NET 10.0.14
implementation directory. Requires the .NET 10 SDK and a fresh output path.
Exit zero requires the Microsoft oracle and both NovaCLR hosts to agree.
Collections are observed via CollectionCount. This does not measure reclamation.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, digest
from decimal_scale import capture
from external_cases import build
from migration import require


CS = r"""
using System;

public sealed class Cell {
    public int Value;
    public Cell(int value) { Value = value; }
}

public class Parent {
    public int Data;
    public Cell Link;
    public readonly int Snapshot;

    public Parent(int x) {
        Data = x;
        Link = new Cell(~x);
        Snapshot = Read();
    }

    public virtual int Read() => Data;
}

public sealed class Child : Parent {
    public new int Data = 17;
    public new Cell Link = new Cell(31);
    public int Stage;

    public Child(int x) : this(x, ~x) { Stage += 5; }

    private Child(int x, int y) : base(x) {
        Stage = Stage * 3 + 2;
        Data = y;
        Link.Value = x;
    }

    public override int Read() {
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -11;
        if (Stage != 0) return Data;
        if (Data != 17 || Link.Value != 31 || base.Link.Value != ~base.Read()) return -12;
        Stage = 1;
        return 73;
    }
}

public static class Entry {
    public static int Construction(int x) {
        var child = new Child(x);
        Parent parent = child;
        if (child.Snapshot != 73 || child.Stage != 10) return -1;
        if (parent.Data != x || child.Data != ~x || parent.Read() != ~x) return -2;
        if (parent.Link == child.Link || parent.Link.Value != ~x || child.Link.Value != x) return -3;
        return 801;
    }

    public static int HiddenFields(int x) {
        var child = new Child(x);
        Parent parent = child;
        parent.Data = ~x;
        child.Data = x;
        parent.Link.Value = x;
        child.Link.Value = ~x;
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -1;
        if (child.Data != x || parent.Data != ~x) return -2;
        if (child.Link.Value != ~x || parent.Link.Value != x) return -3;
        parent.Link = child.Link;
        child.Link = new Cell(x);
        parent.Data = x;
        child.Data = ~x;
        before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -4;
        if (child.Data != ~x || parent.Data != x) return -5;
        if (child.Link.Value != x || parent.Link.Value != ~x) return -6;
        return 802;
    }

    public static int NullRecovery(int x) {
        var child = new Child(x);
        Parent parent = child;
        parent.Link = null;
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -1;
        try { parent.Link.Value = ~x; return -2; } catch (NullReferenceException) {}
        if (child.Link.Value != x) return -3;
        parent.Link = new Cell(~x);
        if (parent.Link.Value != ~x || child.Link.Value != x) return -4;
        return 803;
    }

    private static int ThroughAddresses(ref int left, ref int right, int x) {
        int before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -1;
        if (left != x || right != ~x) return -2;
        left = ~x;
        right = x;
        before = GC.CollectionCount(0);
        GC.Collect();
        if (GC.CollectionCount(0) <= before) return -3;
        if (left != ~x || right != x) return -4;
        return 804;
    }

    public static int FieldAddresses(int x) {
        var child = new Child(x);
        Parent parent = child;
        return ThroughAddresses(ref parent.Data, ref child.Data, x);
    }

    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Module.FullyQualifiedName);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int,int>[] { Construction, HiddenFields, NullRecovery, FieldAddresses })
            Console.WriteLine($"Entry\t{run.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, run)));
    }
}
"""


def check_trace(traces):
    # In this fixture MethodDef 3 is Parent.Read, FieldDefs 2 and 5 are
    # Parent.Data and Child.Data. Check the callers as well as the operands.
    operations = {
        ("73", "06000004"): "new Child",
        ("28", "06000005"): "this",
        ("28", "06000002"): "base",
        ("6F", "06000003"): "virtual",
        ("28", "06000003"): "direct",
        ("7C", "04000002"): "&Parent.Data",
        ("7C", "04000005"): "&Child.Data",
    }
    services = {"1007D": "count", "10079": "collect"}
    observed = []
    for index, row in enumerate(traces):
        method, offset, opcode, operand, entry, _ = row
        action = operations.get((opcode, operand))
        if opcode in services:
            site = traces[index - 1]
            require(index > 0 and site[:3] == [method, offset, "28"] and site[3].startswith("0A")
                    and site[4:] == row[4:] and operand == "00000000", f"orphan service {row}")
            action = services[opcode]
        if action:
            observed.append((entry, method, action))

    def collection(owner):
        return [(owner, "count"), (owner, "collect"), (owner, "count")]

    expected = []
    for name, suffix in (
        ("Construction", [("Entry::Construction", "virtual")] + collection("Child::Read")),
        ("HiddenFields", collection("Entry::HiddenFields") * 2),
        ("NullRecovery", collection("Entry::NullRecovery")),
        ("FieldAddresses", [("Entry::FieldAddresses", "&Parent.Data"),
                            ("Entry::FieldAddresses", "&Child.Data")] + collection("Entry::ThroughAddresses") * 2),
    ):
        entry = "Entry::" + name
        chain = [(entry, "new Child"), ("Child::.ctor", "this"), ("Child::.ctor", "base"),
                 ("Parent::.ctor", "virtual")] + collection("Child::Read") + [("Child::Read", "direct")]
        expected.extend([(entry, owner, action) for owner, action in chain + suffix] * len(INPUTS))
    require(observed == expected, "unexpected constructor, virtual dispatch, address or GC sequence")
    return sum(action == "collect" for _, _, action in observed)


def verify(hosts, runtime, out):
    fx = [runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "framework drift")
    out.mkdir(parents=True)
    project = "<OutputType>Exe</OutputType>" + PROJECT
    caller = build(out / "caller", "CtorFields", CS, project)
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "oracle.log").write_bytes(ref.stderr)
    ref.check_returncode()
    require(digest(Path(ref.stderr.decode().strip())) == CORE, "reference runtime drift")
    expected = {"Construction": [801] * len(INPUTS), "HiddenFields": [802] * len(INPUTS),
                "NullRecovery": [803] * len(INPUTS), "FieldAddresses": [804] * len(INPUTS)}
    require(ref.stdout.decode().splitlines() == [
        f"Entry\t{name}\t" + "\t".join(map(str, values)) for name, values in expected.items()
    ], "reference assertions failed")
    inputs = [Path(__file__), caller, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    (out / "inputs.sha256").write_text("".join(f"{digest(p)}  {p.name}\n" for p in inputs), encoding="utf-8")
    actual, traces, frames = capture(hosts, fx, out, caller, "ctor_fields", tuple(expected), expected)
    for name, results in expected.items():
        for x, answer in zip(INPUTS, results, strict=True):
            require(actual[name, x] == (answer, 0), f"{name} {x}: {actual[name, x]}")
    require(not frames, "unexpected linked framework path")
    collections = check_trace(traces)
    print(f"PASS constructor fields: {len(actual)} rows, {collections} audited collections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
