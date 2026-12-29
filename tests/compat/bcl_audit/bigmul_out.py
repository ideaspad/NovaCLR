"""Direct Math.BigMul(ulong, ulong, out ulong) on Windows x64, .NET 10.0.14.

python -B tests/compat/bcl_audit/bigmul_out.py --hosts HOSTS --runtime FX --out NEW --phase removed
The baseline and prefer phases check older host pairs without changing archived BigMul assertions.
"""
import argparse
from pathlib import Path
import subprocess

from bigmul_cases import CONTROL
from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import framework


MAX = (1 << 64) - 1
TOP = 1 << 63
# Observe each independent word of the product through the public Int32 ABI.
# The last group also reuses an operand's local slot for the out parameter.
GROUPS = {
    "Boundary": [(0, MAX), (1, MAX), (MAX, MAX), (TOP, TOP), (TOP, 2)],
    "Carry": [(0xFFFFFFFF, 0xFFFFFFFF), (1 << 32, 1 << 32), (TOP - 1, TOP + 1),
              (0xFEDCBA9876543210, 0x0123456789ABCDEF), (0xFFFFFFFF00000001, 0x100000001)],
    "Alias": [(MAX, 0), (MAX, 1), (TOP + 1, MAX - 1), (0x0123456789ABCDEF, 0xFEDCBA9876543210),
              (0xAAAAAAAABBBBBBBB, 0xCCCCCCCCDDDDDDDD)],
}
TARGET = "0600063E"
OWNER = "System.Math::BigMul"
# The pinned CoreLib uses the software branch after the capability probe.
PROBE = "System.Runtime.Intrinsics.X86.Bmi2+X64::get_IsSupported"
FALLBACK = "System.Math::<BigMul>g__SoftwareFallback|49_0"
ORACLE = r"""
    static void Row(string name, Converter<int,int> test) {
        int[] x = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(x, test)));
        var caller = test.Method;
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++) {
            if (il[i] != 0x28 || il[i+4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var m = caller.Module.ResolveMethod(raw);
            var p = m.GetParameters();
            if (m.DeclaringType != typeof(Math) || m.Name != "BigMul" || !m.IsStatic ||
                m.IsGenericMethod || p.Length != 3 || !p[2].IsOut || p[2].IsIn ||
                m.GetMethodBody() == null) throw new Exception(name);
            var sig = Convert.ToHexString(caller.Module.ResolveSignature(raw));
            if (sig != Convert.ToHexString(m.Module.ResolveSignature(m.MetadataToken)))
                throw new Exception("caller and target signatures differ");
            Console.Error.WriteLine($"{name}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{m.MetadataToken:X8}\t{sig}");
            count++;
        }
        if (count != 1) throw new Exception(name);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out):
    source = ["using System;", "public static class Entry {"]
    expected = {}
    for group, pairs in GROUPS.items():
        a, b = (choose([f"0x{value:016X}UL" for value in column]) for column in zip(*pairs, strict=True))
        low, arg = ("a", "a") if group == "Alias" else ("low", "ulong low")
        for i, expr in enumerate([low, low + " >> 32", "high", "high >> 32"]):
            name = f"{group}Word{i}"
            source.append(f"    public static int {name}(int x) {{ ulong a = {a}, b = {b}; "
                          f"ulong high = Math.BigMul(a, b, out {arg}); return unchecked((int)({expr})); }}")
            expected[name] = [((left * right >> (32 * i)) + (1 << 31)) % (1 << 32) - (1 << 31)
                              for left, right in pairs]
    # The signed overload is still a different, native operation in this migration.
    source.append("    public static int SignedOut(int x) { long high = Math.BigMul((long)x, (long)x - 1, "
                  "out long low); return unchecked((int)(high ^ low)); }")
    names = [*expected, "SignedOut"]
    source.append(ORACLE)
    source.extend(f"        Row(nameof({name}), {name});" for name in names)
    caller = build(out / "caller", "BigMulOut", "\n".join([*source, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "oracle.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, f"reference failed, see {out / 'oracle.log'}")
    core, *metadata = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong reference CoreLib")
    table = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require(len(table) == len(names) and [r[1] for r in table if len(r) == 7 and r[0] == "Entry"] == names,
            "wrong oracle inventory")
    rows = {name: list(map(int, values)) for _, name, *values in table}
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) and list(sites) == names, "wrong call site inventory")
    for name, site in sites.items():
        require(site[0].startswith("06") and site[2].startswith("0A"), name + " token kind")
        if name in expected:
            require(site[3:] == [TARGET, "00030B0B0B100B"], name + " wrong unsigned target")
            require(rows[name] == expected[name], name + " .NET differs from exact 128-bit product")
        else:
            require(site[3:] == ["0600063F", "00030A0A0A100A"], "wrong signed control")
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    return caller, sites, rows


def witness(name, site, route, client):
    if route == "reject":
        return [], []
    entry = "Entry::" + name
    method, offset, raw, target, _ = site
    call = [entry, offset, "28", raw, entry, method]
    if route == "legacy":
        key = "SignedOut" if name == "SignedOut" else "UnsignedOut"
        return [call, [entry, offset, "100E5", CONTROL[key][0], entry, method]], []
    root = [entry, client, method, offset, raw, CORE, target, OWNER]
    probe = [entry, CORE, target, "IL_0000", "060077FE", CORE, "060077FE", PROBE]
    software = [entry, CORE, target, "IL_001B", "06000699", CORE, "06000699", FALLBACK]
    return [call, [OWNER, offset, "20000", target, entry, method]], [
        root + ["enter"], probe + ["service"], software + ["enter"], software + ["return"], root + ["return"]
    ]


def verify(hosts, runtime, out, phase):
    facade, core = framework(runtime)
    out.mkdir(parents=True)
    caller, sites, rows = prepare(out)
    paths = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", facade, core, caller,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    hashes = {path: digest(path) for path in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    full = "legacy" if phase == "baseline" else "managed"
    absent = "reject" if phase == "removed" else "legacy"
    jobs = [("full", [facade, core], full), ("bare", [], absent),
            ("no-core", [facade], "legacy" if phase == "baseline" else "reject"),
            ("no-facade", [core], absent), ("reverse", [core, facade], full)]
    summary = ["phase\tcase\tunsigned_route\tunsigned_passed\tunsigned_status5\tsigned_control\tmanaged_events"]
    for label, images, route in jobs:
        observed, dispatch, managed = invoke(hosts, out, label, images, caller, rows)
        calls, events = [], []
        for name, values in rows.items():
            mode = "legacy" if name == "SignedOut" else route
            actual = [observed[name, x] for x in INPUTS]
            require(actual == answers(name, values, mode), f"{label}/{name}: {actual}, see {out}")
            pairs, chain = witness(name, sites[name], mode, hashes[caller])
            calls.extend(pairs * len(INPUTS))
            events.extend(chain * len(INPUTS))
        require(dispatch == calls, label + " unexpected dispatch or native operation")
        require([line.split("\t") for line in managed.read_text().splitlines()] == events,
                label + " incorrect CoreLib entry, service, software call or return")
        passed = len(calls) // 2 - len(INPUTS)
        refused = len(observed) - len(INPUTS) - passed
        summary.append(f"{phase}\t{label}\t{route}\t{passed}\t{refused}\t{len(INPUTS)}\t{len(events)}")
        print(f"PASS {phase} BigMul out {label}: {passed} unsigned matched, {refused} refused, "
              f"{len(INPUTS)} signed controls, {len(events)} events")
    require(all(digest(path) == value for path, value in hashes.items()), "input changed during run")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--phase", required=True, choices=("baseline", "prefer", "removed"))
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.phase)
