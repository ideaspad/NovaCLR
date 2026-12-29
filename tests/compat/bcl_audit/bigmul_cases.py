"""Check migrated BigMul overloads on Windows x64 .NET 10.0.14.

python -B tests/compat/bcl_audit/bigmul_cases.py --hosts HOSTS --runtime FX --out NEW --phase aliases
Use signed, aliases-prefer and aliases for the three Int32/UInt32 wrapper stages.
Add --recovery EXE on aliases for same-handle checks (bigmul_alias_recovery.c).
Use baseline or prefer for the uint migration's earlier stages. The original phase
checks its historical removal build, where the ulong out overload was still native.
The removed phase checks the unsigned migration. The signed phase also requires
the Int32 overload to run IL and reject missing dependencies.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework, reference

BRIDGE = """namespace Outer;
public static class Library {
    public static ulong Wide(uint a, uint b) => System.Math.BigMul(a, b);
}
"""
# The wrappers shared legacy IDs with Math.BigMul. Match the actual owners too.
WIDE = "UInt64(UInt32,UInt32)"
SIGNED_WIDE = "Int64(Int32,Int32)"
SIGNED = ("Signed", "SignedLow", "SignedSquareHigh", "SignedOffsetLow", "SignedOffsetHigh")
SIGNED_ALIASES = ("IntLow", "IntHigh", "IntSquareHigh")
UNSIGNED_ALIASES = ("AliasLow", "AliasHigh", "UIntSquareHigh")
ALIASES = SIGNED_ALIASES + UNSIGNED_ALIASES
CONTROL = {
    **dict.fromkeys(UNSIGNED_ALIASES, ("00000509", "System.UInt32::BigMul", WIDE)),
    **dict.fromkeys(SIGNED_ALIASES, ("00000508", "System.Int32::BigMul", SIGNED_WIDE)),
    **dict.fromkeys(SIGNED, ("00000508", "System.Math::BigMul", SIGNED_WIDE)),
    "SignedOut": ("0000290A", "System.Math::BigMul", "Int64(Int64,Int64,Int64&)"),
    "UnsignedOut": ("0000290B", "System.Math::BigMul", "UInt64(UInt64,UInt64,UInt64&)"),
}
CONTROL_TOKENS = {
    **dict.fromkeys(UNSIGNED_ALIASES, "060027DE"), **dict.fromkeys(SIGNED_ALIASES, "06001658"),
    **dict.fromkeys(SIGNED, "0600063B"),
    "SignedOut": "0600063F", "UnsignedOut": "0600063E",
}
ORACLE = r"""
    static void Site(Type type, string name)
    {
        var caller = type.GetMethod(name);
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int token = BitConverter.ToInt32(il, i + 1);
            var m = (System.Reflection.MethodInfo)caller.Module.ResolveMethod(token);
            var args = m.GetParameters();
            if (!m.IsStatic || m.IsGenericMethod || (args.Length == 3 && !args[2].IsOut))
                throw new Exception(name);
            if (m.Name == "BigMul" && (m.DeclaringType == typeof(int) || m.DeclaringType == typeof(uint)))
            {
                bool signed = m.DeclaringType == typeof(int);
                string signature = signed ? "00020A0808" : "00020B0909";
                string body = signed ? "0203283B0600062A" : "0203283A0600062A";
                if (m.Module != typeof(Math).Module ||
                    Convert.ToHexString(caller.Module.ResolveSignature(token)) != signature ||
                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()) != body)
                    throw new Exception(name + " wrapper changed");
            }
            var types = string.Join(",", Array.ConvertAll(args, p => p.ParameterType.Name));
            Console.Error.WriteLine($"{name}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                $"{m.MetadataToken:X8}\t{m.DeclaringType.FullName}::{m.Name}\t{m.ReturnType.Name}({types})");
            count++;
        }
        if (count != 1) throw new Exception(name);
    }
    static void Row(string name, Converter<int,int> test)
    {
        int[] x = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(x, test)));
        Site(typeof(Entry), name);
    }
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        Site(typeof(Outer.Library), "Wide");
"""


def prepare(out):
    bridge = build(out / "bridge", "BigMulBridge", BRIDGE, PROJECT)
    project = "<OutputType>Exe</OutputType>" + PROJECT + reference("BigMulBridge", "bridge")
    direct, via = {}, {}
    for key, operands in (("Max", "(uint)x, uint.MaxValue"), ("Square", "(uint)x, (uint)x"),
                          ("Pair", "(uint)(~x), 0x80000001u"), ("Offset", "(uint)(x+0x13579bdf), (uint)(x-0x2468ace)")):
        for half, shift in (("Lo", ""), ("Hi", " >> 32")):
            direct[key + half] = f"return (int)(Math.BigMul({operands}){shift});"
            if key in ("Max", "Offset"):
                via["Via" + key + half] = f"return (int)(Outer.Library.Wide({operands}){shift});"
    methods = {**direct, **via,
               "AliasLow": "return (int)uint.BigMul((uint)x, uint.MaxValue);",
               "AliasHigh": "return (int)(uint.BigMul((uint)x, uint.MaxValue) >> 32);",
               "UIntSquareHigh": "return (int)(uint.BigMul((uint)x, (uint)x) >> 32);",
               "IntLow": "return (int)int.BigMul(x, ~x);",
               "IntHigh": "return (int)(int.BigMul(x, ~x) >> 32);",
               "IntSquareHigh": "return (int)(int.BigMul(x, x) >> 32);",
               "Signed": "return (int)(Math.BigMul(x, ~x) >> 32);",
               "SignedLow": "return (int)Math.BigMul(x, ~x);",
               "SignedSquareHigh": "return (int)(Math.BigMul(x, x) >> 32);",
               "SignedOffsetLow": "return (int)Math.BigMul(x + 37, x - 0x3456789);",
               "SignedOffsetHigh": "return (int)(Math.BigMul(x + 37, x - 0x3456789) >> 32);",
               "SignedOut": "long h=Math.BigMul((long)x,(long)x-1,out long l);return (int)(h^l);",
               "UnsignedOut": "ulong h=Math.BigMul((ulong)x,(ulong)x-1,out ulong l);return (int)(h^l);"}
    code = ["using System;", "public static class Entry {"]
    code.extend(f"    public static int {n}(int x) {{ unchecked {{ {body} }} }}" for n, body in methods.items())
    code.append(ORACLE)
    code.extend(f"        Row(nameof({n}), {n});" for n in methods)
    caller = build(out / "caller", "BigMulClient", "\n".join([*code, "    }", "}"]), project)
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "bridge copy drift")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=90, check=True)
    core_path, *metadata = oracle.stderr.decode("utf-8").splitlines()
    require(digest(Path(core_path)) == CORE, "different oracle CoreLib")
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_text("\n".join(metadata) + "\n", encoding="ascii")
    table = [r.split("\t") for r in oracle.stdout.decode("ascii").splitlines()]
    require(len(table) == 25 and [r[1] for r in table if len(r) == 7 and r[0] == "Entry"] == list(methods),
            "oracle inventory")
    sites = {name: site for name, *site in (line.split("\t") for line in metadata)}
    require(len(metadata) == len(sites) == 26, "callsite inventory")
    for name, site in sites.items():
        if name in CONTROL:
            require(site[3:] == [CONTROL_TOKENS[name], *CONTROL[name][1:]], "wrong control " + name)
        elif name in via:
            require(site[3:] == [sites["Wide"][0], "Outer.Library::Wide", WIDE], "wrong bridge " + name)
        else:
            require(site[3:] == ["0600063A", "System.Math::BigMul", WIDE], "wrong target " + name)
    return caller, bridge, sites, {n: list(map(int, v)) for _, n, *v in table}


def verify(hosts, runtime, out, phase, recovery=None):
    facade, core = framework(runtime)
    out.mkdir(parents=True)
    caller, bridge, sites, rows = prepare(out)
    files = [hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe", facade, core, caller, bridge,
             out / "oracle.tsv", out / "sites.tsv", Path(__file__)]
    if recovery:
        require(phase == "aliases", "recovery requires removal of both wrapper bindings")
        files.append(recovery)
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    # A loaded facade commits prefer to resolution. A missing implementation then fails closed.
    full = "legacy" if phase == "baseline" else "managed"
    wrappers = phase in ("aliases-prefer", "aliases")
    absent = "reject" if wrappers or phase in ("original", "removed", "signed") else "legacy"
    jobs = [
        ("full", [bridge, facade, core], full),
        ("bare", [], absent),
        ("bridge-only", [bridge], absent),
        ("no-facade", [bridge, core], absent),
        ("no-core", [bridge, facade], "legacy" if phase == "baseline" else "reject"),
        ("no-bridge", [facade, core], full),
    ]
    summary = ["phase\tcase\tdirect\tbridge\tcontrol\tunsigned_out\tsigned\taliases\tpassed\trejected5\tmanaged_events"]
    for label, images, direct in jobs:
        foreign = "managed" if label == "full" and phase != "baseline" else "reject"
        unsigned_out = direct if wrappers or phase in ("removed", "signed") else "legacy"
        signed = direct if wrappers or phase == "signed" else "legacy"
        aliases = direct if phase == "aliases" or (wrappers and facade in images) else "legacy"
        observed, trace, managed = invoke(hosts, out, label, images, caller, rows)
        dispatch, events = [], []
        for name, wanted in rows.items():
            via = name.startswith("Via")
            if name == "UnsignedOut":
                route = unsigned_out
            elif name in SIGNED:
                route = signed
            elif name in ALIASES:
                route = aliases
            elif name in CONTROL:
                route = "legacy"
            else:
                route = foreign if via else direct
            actual = [observed[name, x] for x in INPUTS]
            require(actual == answers(name, wanted, route), f"{label}/{name}: {actual}, see {out}")
            if route == "reject":
                continue
            entry = "Entry::" + name
            token, offset, operand, target, owner, _ = sites[name]
            call = [entry, offset, "28", operand, entry, token]
            if route == "legacy":
                operation = CONTROL[name][0] if name in CONTROL else "00000509"
                reply = [entry, offset, "100E5", operation, entry, token]
            else:
                reply = [owner, offset, "20000", target, entry, token]
                frames = [[entry, hashes[caller], token, offset, operand, hashes[bridge] if via else CORE,
                           target, owner]]
                if via:
                    nested = sites["Wide"]
                    frames.append([entry, hashes[bridge], *nested[:3], CORE, *nested[3:5]])
                elif name in ALIASES:
                    child = "0600063B" if name in SIGNED_ALIASES else "0600063A"
                    frames.append([entry, CORE, target, "IL_0002", child, CORE, child, "System.Math::BigMul"])
                chain = [row + ["enter"] for row in frames]
                if name == "UnsignedOut":
                    # The VM probes the ISA. CoreLib then executes the software multiply and writes the out slot.
                    chain.append([entry, CORE, target, "IL_0000", "060077FE", CORE, "060077FE",
                                  "System.Runtime.Intrinsics.X86.Bmi2+X64::get_IsSupported", "service"])
                    software = [entry, CORE, target, "IL_001B", "06000699", CORE, "06000699",
                                "System.Math::<BigMul>g__SoftwareFallback|49_0"]
                    chain.extend([software + ["enter"], software + ["return"]])
                chain.extend(row + ["return"] for row in reversed(frames))
                events.extend(chain * len(INPUTS))
            dispatch.extend([call, reply] * len(INPUTS))
        require(trace == dispatch, label + " wrong dispatch, including wrappers and overloads")
        require([line.split("\t") for line in managed.read_text().splitlines()] == events,
                label + " wrong managed chain")
        passed = len(dispatch) // 2
        rejected = len(observed) - passed
        summary.append(f"{phase}\t{label}\t{direct}\t{foreign}\tlegacy\t{unsigned_out}\t"
                       f"{signed}\t{aliases}\t{passed}\t{rejected}\t{len(events)}")
        print(f"PASS {phase} BigMul {label}: {passed} matched, {rejected} rejected, {len(events)} events")
    if recovery:
        args = [recovery, caller, facade, core]
        for name in (*ALIASES, "Signed", "MaxLo", "SignedOut"):
            args.extend([name, *sites[name][:2], *map(str, rows[name])])
        proc = subprocess.run(args, capture_output=True, timeout=180)
        (out / "recovery.log").write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and b"PASS accepted=144 rejected=288 stale=9" in proc.stdout,
                f"recovery mismatch, see {out / 'recovery.log'}")
    require(all(digest(path) == h for path, h in hashes.items()), "inputs changed during execution")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--phase", required=True, choices=("baseline", "prefer", "original", "removed", "signed",
                                                          "aliases-prefer", "aliases"))
    parser.add_argument("--recovery", type=Path)
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.phase,
           options.recovery.resolve() if options.recovery else None)

