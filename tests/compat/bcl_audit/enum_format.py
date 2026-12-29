"""Verify System.Enum formatting (ToString / Format) via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/enum_format.py --hosts HOSTS --runtime FX --out NEW
Pass --source PATH for an external EnumFormat.cs fixture and --baseline OLD for
optional pre-migration baseline hosts (e.g. frozenNY19).
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from external_cases import build
from joint_pe import Image
from linked_events import parse_events
from migration import require

NAMES = (
    "AllSByte", "AllByte", "AllShort", "AllUShort", "AllInt", "AllUInt", "AllLong", "AllULong",
    "FlagsSmall", "FlagsUnicodeAndInt", "FlagsWide", "LargeEnums", "EmptyAndNested",
    "ProvidersAndBoxed", "FormatStaticAll", "CacheAndGc",
    "ErrorFormat", "ErrorNull", "ErrorArgument", "ErrorStringArg",
)
NON_I32_METHODS = (
    "AllSByte", "AllByte", "AllShort", "AllUShort", "AllUInt", "AllLong", "AllULong",
    "FlagsSmall", "FlagsWide", "LargeEnums", "EmptyAndNested", "ProvidersAndBoxed", "FormatStaticAll",
)
REQUIRED_ENUM_ROOTS = {
    "06000501": "System.Enum::ToString",
    "06000502": "System.Enum::ToString",
    "06000503": "System.Enum::ToString",
    "06000504": "System.Enum::ToString",
    "0600050B": "System.Enum::Format",
}
REQUIRED_NESTED_IL = {
    "06000509", "0600050A", "06000511", "06000514", "06000515", "06000516",
    "0600053F", "060002E3", "0600A2A5", "0600A2A9", "06001E99", "06001ED8",
    "060086AC", "06001F58", "06004BFD", "06000953", "06000954",
}
INTRINSIC_PREFIXES = (
    "System.Runtime.CompilerServices.Unsafe::",
    "System.Runtime.CompilerServices.RuntimeHelpers::",
    "System.Runtime.InteropServices.MemoryMarshal::",
    "System.Runtime.Intrinsics.",
    "System.Threading.Interlocked::",
)
REFUSAL_SOURCE = r"""#nullable disable
using System;

public enum RefLong : long { Zero = 0, One = 1 }
public enum RefByte : sbyte { Zero = 0, One = 1 }

public static class Entry
{
    private static int Fold(string s)
    {
        int h = s.Length;
        for (int i = 0; i < s.Length; i++) h = unchecked(h * 131 + s[i]);
        return h;
    }

    public static int BadHasFlag(int x) => ((Enum)(RefLong)x).HasFlag((RefLong)1) ? 1 : 0;

    public static int BadUnbox(int x) => (int)(RefLong)(object)(RefLong)x;

    public static int BadJoin(int x)
    {
        object o = x == 0 ? (object)(RefLong)1 : (object)(RefByte)1;
        return o.ToString().Length;
    }

    // The previous iteration's box is read before the local is overwritten.
    public static int BadLocalJoin(int x)
    {
        object o = null;
        for (int i = 0; i < 2; i++)
        {
            if (o != null) return 43;
            o = (RefLong)x;
        }
        return 42;
    }

    public static int Recovery(int x) => Fold(((RefLong)(x & 1)).ToString("G"));

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Converter<int, int>[] methods = [BadHasFlag, BadUnbox, BadJoin, BadLocalJoin, Recovery];
        foreach (var m in methods)
            Console.WriteLine($"Entry\t{m.Method.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, m)));
    }
}
"""
ENUMS_DRIVER = r"""
public static class Driver
{
    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var t = typeof(EnumCases);
        foreach (var m in t.GetMethods(System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.DeclaredOnly))
        {
            var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), m);
            Console.WriteLine("EnumCases\t" + m.Name + "\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
        }
    }
}
"""
PROJECT = "<OutputType>Exe</OutputType><ImplicitUsings>disable</ImplicitUsings><Nullable>disable</Nullable><LangVersion>14</LangVersion><PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>"


def run_oracle(dll, expected_names):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(dll)],
                          capture_output=True, text=True, check=True, timeout=120)
    if proc.stderr.strip():
        core_path = proc.stderr.strip().splitlines()[0]
        if Path(core_path).is_file():
            require(digest(Path(core_path)) == CORE, "oracle loaded wrong CoreLib")
    rows = [line.split("\t") for line in proc.stdout.splitlines() if line.strip()]
    oracle = {r[1]: list(map(int, r[2:])) for r in rows}
    if expected_names is not None:
        require(list(oracle) == list(expected_names), f"oracle methods mismatch: {list(oracle)}")
    return oracle, proc.stdout


def verified_vcalls(core, managed_path):
    """Collect and PE-verify every same-image virtual/constrained call in managed.tsv."""
    rows = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    vcalls = set()
    for r in rows:
        if len(r) == 9 and r[8] in ("enter", "return", "unwind") and r[1] == r[5] == CORE:
            if r[4].startswith("06") and r[4] != r[6]:
                vcalls.add(tuple(r[1:8]))
    for src, caller, site, operand, tgt, impl, full_name in sorted(vcalls):
        require(src == tgt == CORE, "non-CoreLib local virtual call")
        raw = bytes.fromhex(core.site(caller, site, operand)[0])
        slot = core.method(operand)
        target = core.method(impl)
        # callvirt (0x6f) with optional constrained. (0xfe16 + 4-byte token)
        ok_prefix = raw[:-4] == b"\x6f" or (len(raw) == 11 and raw[:2] == b"\xfe\x16" and raw[6] == 0x6f)
        name_ok = slot.name == target.name or target.name == f"{slot.owner}.{slot.name}"
        require(ok_prefix and name_ok and slot.signature == target.signature and
                (slot.flags & 0x40) != 0 and target.ordinary_il() and target.full_name == full_name,
                f"invalid virtual call edge: {caller} {site} {operand} -> {impl} ({full_name})")
    return vcalls, rows


def audit_managed(core, managed_path, dispatch_path, label):
    vcalls, rows = verified_vcalls(core, managed_path)
    frames = list(parse_events(rows, virtual_calls=vcalls))
    roots = Counter((f.row[6], f.row[7]) for f in frames)
    outcomes = Counter(f.outcome for f in frames)
    events = Counter()
    entered = set()
    services = Counter()
    for f in frames:
        for e in f.events():
            events[e.event] += 1
            if e.event == "enter":
                entered.add(e.row[6])
            elif e.event == "service":
                services[e.row[6], e.row[7]] += 1
    for tok, name in REQUIRED_ENUM_ROOTS.items():
        require(roots[tok, name] > 0, f"{label}: missing enum root {tok} {name}")
    missing_il = REQUIRED_NESTED_IL - entered
    require(not missing_il, f"{label}: missing nested CoreLib IL methods: {sorted(missing_il)}")
    require(events["enter"] == events["return"] + events["unwind"], f"{label}: unbalanced enter/exit")
    require(outcomes["unwind"] == 20 and events["throw"] == 20,
            f"{label}: expected 20 unwinds and 20 throws, got {outcomes['unwind']}/{events['throw']}")
    # Verify cache hits: Find called more often than Replace
    finds = sum(1 for f in frames for e in f.events() if e.event == "enter" and e.row[6] == "06000953")
    replaces = sum(1 for f in frames for e in f.events() if e.event == "enter" and e.row[6] == "06000954")
    require(finds > replaces > 0, f"{label}: expected cache reuse (finds={finds}, replaces={replaces})")
    # Verify every service is a genuine VM boundary (QCall/InternalCall/Delegate/Intrinsic/SR.GetResourceString)
    for (tok, name), _ in services.items():
        m = core.method(tok)
        genuine = (m.rva == 0 or tok == "06001F56" or name.startswith(INTRINSIC_PREFIXES))
        require(genuine, f"{label}: non-boundary method executed as service: {tok} {name} (rva={m.rva:#x})")
    drows = [line.split("\t") for line in dispatch_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    legacy = [r for r in drows if r[2] == "1009F"]
    require(not legacy, f"{label}: unexpected legacy 1009F enum dispatch: {len(legacy)}")
    enum_roots = sum(roots[t, n] for t, n in REQUIRED_ENUM_ROOTS.items())
    print(f"PASS {label}: {len(frames)} total roots ({enum_roots} enum roots, 5/5 entries), "
          f"{len(entered)} distinct CoreLib IL methods, {events['enter']} enters, "
          f"{events['return']} returns, {events['unwind']} unwinds, {events['throw']} throws, "
          f"{len(services)} genuine VM services ({events['service']} calls), "
          f"cache finds={finds} > replaces={replaces}, 0 legacy 1009F", flush=True)


def run_refusals(hosts, fx, out, caller, oracle, core):
    def expect_refuse(label, names, libraries, app, expected_oracle, expected_status=5):
        actual, traces, frames = capture(hosts, libraries, out, app, label, names, expected_oracle)
        require(not traces and not frames and all(code == expected_status for _, code in actual.values()),
                f"{label}: expected pre-exec status={expected_status} with 0 traces/frames, got {actual}")
        print(f"PASS refusal {label}: {len(actual)} rows status={expected_status}, 0 traces, 0 frames", flush=True)

    # 1. Missing CoreLib for non-Int32 enum formatting
    expect_refuse("no-core", NON_I32_METHODS, [fx[0]], caller, oracle)

    # 2. Tampered CoreLib IL on System.Enum::ToString (06000501) and System.Enum::Format (0600050B)
    runtime_bytes = fx[1].read_bytes()
    clone = out / "tampered-core.dll"
    try:
        for label, rid, target_methods in (
            ("tamper-tostring", 0x0501, ("AllSByte", "AllLong")),
            ("tamper-format", 0x050B, ("FormatStaticAll",)),
        ):
            m = core.method(f"06{rid:06X}")
            header = core.offset(m.rva)
            size = 1 if (runtime_bytes[header] & 3) == 2 else 4 * (core.u16(header) >> 12)
            pos = header + size
            patched = bytearray(runtime_bytes)
            patched[pos] ^= 0x01
            clone.write_bytes(bytes(patched))
            expect_refuse(label, target_methods, [fx[0], clone], caller, oracle)
    finally:
        clone.unlink(missing_ok=True)

    # A proven non-Int32 enum round trip is valid. Keep the unsupported
    # consumers separate from that positive case and test recovery again in
    # the same process after the refusals.
    methods = ("BadHasFlag", "BadUnbox", "BadJoin", "BadLocalJoin", "Recovery")
    refusal_dll = build(out / "refusal_app", "EnumFormatRefusal", REFUSAL_SOURCE, PROJECT)
    expected, _ = run_oracle(refusal_dll, methods)
    require(expected["BadUnbox"] == list(INPUTS), "unexpected reference enum round trip")
    controls = {
        "BadHasFlag": ("06000002", "IL_000E", "unsupported use of boxed enum storage"),
        "BadJoin": ("06000004", "IL_0012", "ambiguous boxed enum storage at join"),
        "BadLocalJoin": ("06000005", "IL_0018", "ambiguous boxed enum storage at join"),
    }
    groups = [(f"isolated_{name}", (name,)) for name in methods[:-1]]
    groups.append(("refusal_recovery", methods))
    records = {}
    for label, names in groups:
        table = out / f"{label}.tsv"
        table.write_text("".join(f"Entry\t{n}\t" + "\t".join(map(str, expected[n])) + "\n"
                                 for n in names), encoding="ascii")
        dispatch = out / f"{label}.dispatch.tsv"
        managed = out / f"{label}.managed.tsv"
        outputs = []
        for host in ("priority_plain", "bcl_audit_host"):
            extra = [dispatch, managed] if host == "bcl_audit_host" else []
            proc = subprocess.run(
                [hosts / (host + ".exe"), "--load", fx[0], "--load", fx[1], refusal_dll, table, *extra],
                capture_output=True, timeout=120,
            )
            (out / f"{label}.{host}.log").write_bytes(proc.stdout + proc.stderr)
            outputs.append((proc.returncode, proc.stdout, proc.stderr))
        require(outputs[0] == outputs[1], f"{label}: host disagreement")
        records[label] = (*outputs[0], dispatch, managed)

    for label, names in groups:
        code, stdout, stderr, dispatch, managed = records[label]
        accepted = [n for n in names if n not in controls]
        rejected = [n for n in names if n in controls]
        rows = len(names) * len(INPUTS)
        success = [f"PASS Entry::{n} {len(INPUTS)}" for n in accepted]
        success.append(f"NovaCLR priority methods={len(names)} rows={rows} exceptions=0")
        require(code == int(bool(rejected)) and stdout.decode().splitlines() == success,
                f"{label}: exact success set or exit mismatch: rc={code}, stdout={stdout!r}, stderr={stderr[:500]!r}")
        errors = []
        for name in rejected:
            token, site, reason = controls[name]
            for arg, value in zip(INPUTS, expected[name], strict=True):
                errors.append(f"Entry::{name} input={arg} expected={value} actual=-2147483648 status=5")
                errors.append(f"  invoke: 0x{token} {site}: {reason} [EnumFormatRefusal.dll!Entry.{name}]")
        require(stderr.decode().splitlines() == errors, f"{label}: wrong refusal diagnostics: {stderr[:500]!r}")
        if "Recovery" not in names:
            require(not dispatch.read_bytes() and not managed.read_bytes(),
                    f"{label}: standalone control unexpectedly dispatched")
            print(f"PASS {label}: {len(INPUTS)} rows, status={5 if rejected else 0}, zero traces/frames",
                  flush=True)
            continue

        trace = [line.split("\t") for line in dispatch.read_text(encoding="utf-8").splitlines()]
        require(all(len(r) == 6 and r[2] != "1009F" and r[4] == "Entry::Recovery" for r in trace),
                f"{label}: unexpected dispatch or legacy formatting")
        vcalls, events = verified_vcalls(core, managed)
        frames = list(parse_events(events, virtual_calls=vcalls))
        require(all(f.row[0] == "Entry::Recovery" for f in frames) and
                sum(f.row[6] == "06000502" for f in frames) == len(INPUTS),
                f"{label}: recovery missing Enum.ToString(string) roots or a refused case executed")
        print(f"PASS {label}: BadHasFlag, BadJoin and BadLocalJoin refused before execution, BadUnbox and Recovery "
              f"matched .NET in one context ({len(frames)} frames)", flush=True)


def run_enums_regression(hosts, fx, out, core):
    src = (ROOT / "tests/compat/priority/Enums.cs").read_text(encoding="utf-8")
    dll = build(out / "enums_reg", "EnumsReg", src + ENUMS_DRIVER, PROJECT)
    oracle, tsv_text = run_oracle(dll, None)
    require(len(oracle) == 32, f"expected 32 Enums.cs methods, got {len(oracle)}")
    tsv = out / "enums_reg.tsv"
    tsv.write_text(tsv_text, encoding="utf-8")
    for mode, load_args in (("corelib", ["--load", str(fx[0]), "--load", str(fx[1])]), ("bare", [])):
        outputs = []
        for host in ("priority_plain", "bcl_audit_host"):
            extra = [out / f"enums_{mode}.dispatch.tsv", out / f"enums_{mode}.managed.tsv"] if host == "bcl_audit_host" else []
            proc = subprocess.run(
                [str(hosts / (host + ".exe")), *load_args, str(dll), str(tsv), *map(str, extra)],
                capture_output=True, timeout=180,
            )
            log = proc.stdout + proc.stderr
            (out / f"enums_{mode}.{host}.log").write_bytes(log)
            require(proc.returncode == 0 and b"methods=32 rows=160 exceptions=0" in log,
                    f"Enums.cs {mode} {host} failed (rc={proc.returncode})")
            outputs.append(log)
        require(outputs[0] == outputs[1], f"Enums.cs {mode} host disagreement")
        if mode == "corelib":
            vcalls, rows = verified_vcalls(core, out / "enums_corelib.managed.tsv")
            frames = list(parse_events(rows, virtual_calls=vcalls))
            drows = [l.split("\t") for l in (out / "enums_corelib.dispatch.tsv").read_text(encoding="utf-8").splitlines() if l.strip()]
            bad_leg = [r for r in drows if r[2] == "1009F" and r[4] in ("EnumCases::Format", "EnumCases::Text", "EnumCases::WrongFormat")]
            require(not bad_leg and len(frames) > 0, "Enums.cs corelib fell back to legacy 1009F")
            print(f"PASS Enums.cs corelib: 32/32 methods (160/160 rows), {len(frames)} managed frames, 0 legacy Format/Text/WrongFormat", flush=True)
        else:
            bare_m = (out / "enums_bare.managed.tsv").read_text(encoding="utf-8").strip()
            require(not bare_m, "Enums.cs bare-load unexpectedly emitted managed events")
            print("PASS Enums.cs bare-load: 32/32 methods (160/160 rows), 0 managed events", flush=True)


def verify(hosts, runtime, out, source, baseline):
    out.mkdir(parents=True)
    fx = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    require([digest(p) for p in fx] == [IMAGES["System.Runtime.dll"], CORE], "unexpected .NET 10.0.14 framework images")
    caller = build(out / "caller", "EnumFormat", source.read_text(encoding="utf-8"), PROJECT)
    oracle, tsv_text = run_oracle(caller, NAMES)
    (out / "oracle.tsv").write_text(tsv_text, encoding="utf-8")
    with closing(Image(fx[1], CORE)) as core:
        if baseline:
            vals, traces, frames = capture(baseline, fx, out, caller, "baseline", NON_I32_METHODS, oracle)
            require(not traces and not frames and all(code == 5 for _, code in vals.values()),
                    "expected baseline frozenNY19 to refuse non-Int32 enum formatting with status=5")
            print(f"PASS baseline repro: {len(vals)} non-Int32 rows refused status=5 (0 traces, 0 frames)", flush=True)
        # Forward and reverse dependency load order
        for label, libs in (("forward", fx), ("reverse", fx[::-1])):
            cases_path = out / f"{label}.tsv"
            cases_path.write_text(
                "".join(f"Entry\t{n}\t" + "\t".join(map(str, oracle[n])) + "\n" for n in NAMES),
                encoding="ascii",
            )
            dispatch_path = out / f"{label}.dispatch.tsv"
            managed_path = out / f"{label}.managed.tsv"
            outputs = []
            for host in ("priority_plain", "bcl_audit_host"):
                extra = [dispatch_path, managed_path] if host == "bcl_audit_host" else []
                proc = subprocess.run(
                    [str(hosts / (host + ".exe")), "--load", str(libs[0]), "--load", str(libs[1]),
                     str(caller), str(cases_path), *map(str, extra)],
                    capture_output=True, timeout=240,
                )
                log = proc.stdout + proc.stderr
                (out / f"{label}.{host}.log").write_bytes(log)
                require(proc.returncode == 0 and b"methods=20 rows=100 exceptions=0" in log and b"sentinel overwritten" not in log,
                        f"{label} {host} failed:\n{log.decode('utf-8', 'replace')[-2000:]}")
                outputs.append(log)
            require(outputs[0] == outputs[1], f"{label}: priority_plain and bcl_audit_host logs differ")
            audit_managed(core, managed_path, dispatch_path, label)
        # Verify forward and reverse managed traces match byte-for-byte
        require((out / "forward.managed.tsv").read_bytes() == (out / "reverse.managed.tsv").read_bytes(),
                "forward and reverse managed.tsv differ")
        require((out / "forward.dispatch.tsv").read_bytes() == (out / "reverse.dispatch.tsv").read_bytes(),
                "forward and reverse dispatch.tsv differ")
        run_refusals(hosts, fx, out, caller, oracle, core)
        run_enums_regression(hosts, fx, out, core)
    print(f"ALL CHECKS PASSED -> {out}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("EnumFormat.cs"), type=Path)
    parser.add_argument("--baseline", type=Path)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.source.resolve(),
           opts.baseline.resolve() if opts.baseline else None)
