"""Trace String.Length and IsNullOrEmpty on .NET 10.0.14 and reject invalid CoreLib field reads.

python -B tests/compat/bcl_audit/string_length.py --hosts HOSTS --runtime FX --out NEW
Use --baseline before either migration, or --length-only if only the getter has migrated.
"""

import argparse
import hashlib
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from external_cases import build
from migration import require
from scalar_cases import args, framework

SOURCE = r"""using System;
using System.Reflection;

public static class Entry
{
    private static string Pick(int x) => x == 0 ? "" : x == 1 ? "\0" :
        x == -1 ? "\ud800" : x < 0 ? null : "a\U0001f340\0b";

    public static int Count(int x)
    {
        try { return Pick(x).Length; }
        catch (NullReferenceException) { return -1; }
    }

    public static int Empty(int x) => string.IsNullOrEmpty(Pick(x)) ? 1 : 0;

    public static int Twice(int x)
    {
        string value = Pick(x);
        return value == null ? -1 : value.Length * 10 + value.Length;
    }

    private static void Row(string name, Converter<int, int> method)
    {
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(input, method)));
    }

    public static void Main()
    {
        var type = typeof(string);
        Console.Error.WriteLine($"{type.Assembly.Location}");
        Console.Error.WriteLine($"{type.Attributes:D}");
        foreach (var f in type.GetFields(BindingFlags.NonPublic | BindingFlags.Instance))
            Console.Error.WriteLine($"{f.MetadataToken:X8} {f.Attributes:D} {f.Name} {f.FieldType}");
        foreach (var name in new[] { "get_Length", "get_Chars", "IsNullOrEmpty" })
        {
            var m = type.GetMethod(name);
            var il = m.GetMethodBody().GetILAsByteArray();
            Console.Error.WriteLine($"{m.MetadataToken:X8} {m.Attributes:D} {m.MethodImplementationFlags:D} {name} {Convert.ToHexString(il)}");
        }
        Row(nameof(Count), Count);
        Row(nameof(Empty), Empty);
        Row(nameof(Twice), Twice);
    }
}"""


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out, core):
    out.mkdir(parents=True)
    caller = build(out / "caller", "Caller", SOURCE,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out,
                         capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(ref.stdout)
    (out / "metadata.txt").write_bytes(ref.stderr)
    location, *metadata = ref.stderr.decode("utf-8").splitlines()
    require(digest(Path(location)) == digest(core), "oracle CoreLib differs from locked package")
    require("060009E2 2182 0 get_Length 027B820300042A" in metadata, "unexpected getter IL")
    require("060009BC 150 0 IsNullOrEmpty 022C0A026FE209000616FE012A172A" in metadata,
            "unexpected IsNullOrEmpty IL")
    require(ref.stdout.decode("ascii").splitlines() == [
        "Entry\tCount\t0\t1\t1\t-1\t5",
        "Entry\tEmpty\t1\t0\t0\t1\t0",
        "Entry\tTwice\t0\t11\t11\t-1\t55",
    ], "oracle changed")
    return caller


def check_trace(dispatch, managed, caller, core, mode):
    events = managed.read_text(encoding="utf-8").splitlines()
    rows = [row.split("\t") for row in dispatch.read_text(encoding="utf-8").splitlines()]
    # Count has a null receiver on the fourth call. Twice skips both calls on null.
    count = [("Entry::Count", "06000002", "IL_0006")] * 4
    twice = [("Entry::Twice", "06000004", il) for il in ("IL_000B", "IL_0014")] * 4
    empty = [("Entry::Empty", "06000003", "IL_0006")] * 5
    linked = mode in ("linked", "reverse", "restored")
    lone_getter = mode in ("length-only", "invalid-virtual", "invalid-argument")
    sites = []
    if linked or lone_getter:
        sites = count + (empty if linked else []) + twice
    expected = []
    if sites:
        source, target = digest(caller), digest(core)
        for index, (name, token, il) in enumerate(sites):
            prefix = [name, source, token, il]
            if name == "Entry::Empty":
                root = prefix + ["0A00000E", target, "060009BC", "System.String::IsNullOrEmpty"]
                expected.append("\t".join(root + ["enter"]))
                if index - len(count) != 3:  # the fourth argument is null
                    for action in ("enter", "return"):
                        expected.append("\t".join([name, target, "060009BC", "IL_0004", "060009E2", target,
                                                   "060009E2", "System.String::get_Length", action]))
                expected.append("\t".join(root + ["return"]))
            else:
                for action in ("enter", "return"):
                    expected.append("\t".join(prefix + ["0A00000D", target,
                                                        "060009E2", "System.String::get_Length", action]))
    require(events == expected, f"{mode} managed frames")
    native = [row[2] for row in rows if row[2].startswith("1")]
    expected_native = []
    if mode == "baseline":
        expected_native = ["1000D"] * 4 + ["10013"] * 5 + ["1000D"] * 8
    if mode in ("absent", "no-facade"):
        # Count and Twice still exercise standalone getters. Empty requires CoreLib.
        expected_native = ["1000D"] * 12
        require(all(row[4] != "Entry::Empty" for row in rows), f"{mode} dispatched rejected entry")
    if mode == "length-only":
        expected_native = ["10013"] * 5
    require(native == expected_native, f"{mode} native dispatch")
    returns = [(row[4], row[5], row[1]) for row in rows if row[2] == "20000"]
    require(returns == sites, f"{mode} managed returns")


def compare(hosts, out, caller, dependencies, mode):
    trace = [out / f"{mode}.{item}.tsv" for item in ("dispatch", "managed")]
    runs = []
    for name in ("priority_plain", "bcl_audit_host"):
        host = hosts / (name + ".exe")
        extra = trace if name == "bcl_audit_host" else []
        proc = subprocess.run([host, *args(dependencies), caller, out / "oracle.tsv", *extra],
                              cwd=out, capture_output=True, timeout=120)
        (out / f"{mode}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        runs.append((proc.returncode, proc.stdout, proc.stderr))
    require(runs[0] == runs[1], f"{mode} plain and audit differ")
    status, stdout, stderr = runs[0]
    lines = stdout.decode("ascii").splitlines()
    passes = ["PASS Entry::Count 5", "PASS Entry::Empty 5", "PASS Entry::Twice 5"]
    if mode in ("absent", "no-facade", "invalid-virtual", "invalid-argument"):
        if mode in ("absent", "no-facade"):
            diagnostic = f"0x06000003 IL_0006: unbound string signature [{caller.name}!Entry.Empty]".encode()
            require(stderr.count(diagnostic) == 5, f"{mode} wrong unbound declaration")
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                stderr.count(b"Entry::Empty input=") == 5 and stderr.count(b"0x06000003 IL_0006") == 5,
                f"{mode} wrong target or failing entry")
        passes = [passes[0], passes[2]]
    elif mode.startswith("invalid"):
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 15 and
                all(path.stat().st_size == 0 for path in trace), f"{mode} missing pre-execution refusals")
        require(stderr.count(b"Entry::Count input=") == stderr.count(b"Entry::Twice input=") ==
                stderr.count(b"Entry::Empty input=") == 5, f"{mode} wrong failing entries")
        passes = []
    else:
        require(status == 0 and not stderr, f"{mode} execution failed")
    require(lines == passes + ["NovaCLR priority methods=3 rows=15 exceptions=0"], mode)
    image = next((path for path in dependencies if path.name == "System.Private.CoreLib.dll"), None)
    check_trace(*trace, caller, image, mode)
    print(mode, "verified on both hosts", flush=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    legacy = parser.add_mutually_exclusive_group()
    legacy.add_argument("--baseline", action="store_true")
    legacy.add_argument("--length-only", action="store_true")
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    facade, core = framework(options.runtime.resolve())
    caller = prepare(out, core)
    if options.baseline or options.length_only:
        compare(hosts, out, caller, [facade, core], "baseline" if options.baseline else "length-only")
        return
    validate(hosts, out, caller, facade, core)


def validate(hosts, out, caller, facade, core):
    compare(hosts, out, caller, [facade, core], "linked")
    compare(hosts, out, caller, [core, facade], "reverse")
    compare(hosts, out, caller, [], "absent")
    compare(hosts, out, caller, [core], "no-facade")
    compare(hosts, out, caller, [facade], "invalid-missing-core")
    compare(hosts, out, caller, [facade, core, core], "invalid-duplicate-core")
    data = core.read_bytes()
    for mode, before, after in (
        ("invalid-field", bytes.fromhex("027B820300042A"), bytes.fromhex("027B830300042A")),
        # A static method on the same declaring type cannot be called with callvirt.
        ("invalid-virtual", bytes.fromhex("022C0A026FE209000616FE012A172A"),
         bytes.fromhex("022C0A026FBC09000616FE012A172A")),
        ("invalid-layout", b"_stringLength\0", b"_stringLengtx\0"),
    ):
        require(data.count(before) == 1 and len(before) == len(after), "mutation drift")
        altered = out / mode / core.name
        altered.parent.mkdir()
        altered.write_bytes(data.replace(before, after))
        compare(hosts, out, caller, [facade, altered], mode)
    source = caller.read_bytes()
    key = bytes.fromhex("08B03F5F7F11D50A3A")
    require(source.count(key) == 1, "caller AssemblyRef drift")
    altered = out / "invalid-key" / caller.name
    altered.parent.mkdir()
    altered.write_bytes(source.replace(key, key[:-1] + b"\x3B"))
    compare(hosts, out, altered, [facade, core], "invalid-key")
    # An object argument cannot satisfy a String signature.
    string = bytes.fromhex("040001020E")
    require(source.count(string) == 1, "caller signature drift")
    altered = out / "invalid-argument" / caller.name
    altered.parent.mkdir()
    altered.write_bytes(source.replace(string, bytes.fromhex("040001021C")))
    compare(hosts, out, altered, [facade, core], "invalid-argument")
    compare(hosts, out, caller, [facade, core], "restored")


if __name__ == "__main__":
    main()
