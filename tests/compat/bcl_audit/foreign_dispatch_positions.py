"""TASK-030. Validate throw sites and module identity through two libraries.

python -B tests/compat/bcl_audit/foreign_dispatch_positions.py --hosts HOSTS --runtime FX --out NEW
Windows x64, .NET 10.0.14, SDK 10.0.403. JIT offsets and actual IL
instruction locations are reported separately. No synthetic builtin offset.
"""

import argparse
from collections import defaultdict
import hashlib
from pathlib import Path
import subprocess

from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework


INPUTS = (0, 1, -1, -2147483648, 2147483647)
LAYERS = ("Origin", "Relay", "Entry")
POSITIONS = {"Head": 0, "Second": 1, "ThirdLast": -3, "Caller": -2, "Last": -1,
             "NewStart": 0, "NewBeforeEnd": -2, "NewEnd": -1}

ORIGIN = r"""using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Hit(int x)
    {
        if (x == int.MaxValue) return 17;
        if (x == -1) return 1 / unchecked(x + 1);
        if (x < 0) return checked(-x);
        throw null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Fire(Edi saved)
    {
        saved.Throw();
        return -1;
    }

    public static int Reset(Exception e) => throw e;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Checked(int x)
    {
        if (x == 0) return (int)checked((uint)x - 1u);
        if (x == 1) return checked(int.MaxValue + x);
        if (x == -1) return checked((sbyte)(x - 128));
        if (x == int.MinValue) return checked(x * 2);
        return checked((byte)x);
    }

    public static int Add(int x) => x + 1;
}"""

RELAY = r"""using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Hit(int x)
    {
        try { return Origin.Hit(x); }
        catch (Exception ex)
        {
            if (x == 1)
            {
                Exception same = ex;
                throw same;
            }
            if (x < 0) Edi.Capture(ex).Throw();
            throw;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Carry(int x)
    {
        try { return Origin.Hit(x); }
        catch (Exception e) { return Origin.Fire(Edi.Capture(e)); }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Replay(int x)
    {
        try { return Origin.Hit(x); }
        catch (Exception e)
        {
            var saved = Edi.Capture(e);
            try { return Origin.Reset(e); }
            catch (Exception nested)
            {
                if (nested != saved.SourceException) return -7;
                if (x > 0) throw;
                if (x == 0) return Origin.Fire(saved);
            }
            throw;
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Checked(int x) => Origin.Checked(x);
}"""

ENTRY = r"""using System;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;
public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    private static int Hit(int x)
    {
        try { return Relay.Hit(x); }
        catch (Exception) { throw; }
    }

    private static int Point(int x, int index)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            var position = index < 0 ? trace.FrameCount + index : index;
            return trace.GetFrame(position).GetILOffset();
        }
    }

    public static int Head(int x) => Point(x, 0);
    public static int Second(int x) => Point(x, 1);
    public static int ThirdLast(int x) => Point(x, -3);
    public static int Caller(int x) => Point(x, -2);
    public static int Last(int x) => Point(x, -1);

    public static int Site(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            if (x == int.MinValue)
                return e.TargetSite.Name == "ThrowOverflowException" && e.Source == "System.Private.CoreLib" &&
                       e.TargetSite == trace.GetFrame(0).GetMethod() ? trace.FrameCount * 10 + 4 : -4;
            if (e.TargetSite != trace.GetFrame(0).GetMethod()) return -1;
            if (e.TargetSite.Name != "Hit" || e.TargetSite.MetadataToken != 0x06000001) return -2;
            var app = trace.GetFrame(trace.FrameCount - 2).GetMethod();
            if (app == e.TargetSite || app.MetadataToken != e.TargetSite.MetadataToken) return -3;
            return trace.FrameCount * 10 + (e.Source == "LayerOrigin" ? 1 : e.Source == "LayerRelay" ? 2 : 3);
        }
    }

    public static int Names(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var trace = new StackTrace(e);
            var root = e.TargetSite.Module;
            string expected = x == int.MinValue ? "System.Private.CoreLib.dll" :
                              x == 1 ? "LayerRelay.dll" : "LayerOrigin.dll";
            if (root.Name != expected) return -1;
            if (root.ScopeName != root.Name || root.MetadataToken != 1) return -2;
            if (root != trace.GetFrame(0).GetMethod().Module) return -3;
            var caller = trace.GetFrame(trace.FrameCount - 2).GetMethod().Module;
            if (caller == root || caller.Name != "LayerEntry.dll") return -4;
            if (x < 0)
            {
                int j = x == int.MinValue ? 1 : 0;
                if (trace.GetFrame(j + 2).GetMethod().Module.Name != "System.Private.CoreLib.dll") return -5;
                if (trace.GetFrame(j + 1).GetMethod().Module != trace.GetFrame(j + 3).GetMethod().Module) return -6;
            }
            return trace.FrameCount;
        }
    }

    public static int Ids(int x)
    {
        try { return Relay.Carry(x); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            int i = x == int.MinValue ? 1 : 0;
            var a = t.GetFrame(i).GetMethod().Module;
            var b = t.GetFrame(i + 1).GetMethod().Module;
            var c = t.GetFrame(i + 3).GetMethod().Module;
            var d = t.GetFrame(i + 4).GetMethod().Module;
            if (a.ModuleVersionId != c.ModuleVersionId || b.ModuleVersionId != d.ModuleVersionId) return -1;
            if (a.ModuleVersionId == b.ModuleVersionId) return -2;
            if (!ReferenceEquals(a, c) || !ReferenceEquals(b, d) || ReferenceEquals(a, b)) return -3;
            if (t.GetFrame(0).GetMethod().Module != e.TargetSite.Module || c == d || d == t.GetFrame(i + 5).GetMethod().Module) return -4;
            return t.FrameCount;
        }
    }

    public static int AssemblyName(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var m = e.TargetSite.Module;
            var a = m.Assembly;
            if (a.GetName().Name != e.Source) return -1;
            if (a.ManifestModule != m || a.GetModule(m.Name) != m) return -2;
            return new StackTrace(e).FrameCount;
        }
    }

    public static int SourceText(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            var first = DiagnosticMethodInfo.Create(t.GetFrame(0));
            if (first.Name != e.TargetSite.Name) return -1;
            string expected = x == int.MinValue ? "Internal.Runtime.CompilerHelpers.ThrowHelpers" :
                              x == 1 ? "Relay" : "Origin";
            if (first.DeclaringTypeName != expected) return -2;
            if (!first.DeclaringAssemblyName.StartsWith(e.Source + ",")) return -3;
            return t.FrameCount;
        }
    }

    private static int Review(int x, int index)
    {
        try { return Relay.Replay(x); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            if (index == 99) return t.FrameCount * 100 + (e.TargetSite.Name == "Hit" ? 1 :
                e.TargetSite.Name == "Reset" ? 2 : 3) + (e.Source == "LayerOrigin" ? 10 : 20);
            return t.GetFrame(index < 0 ? t.FrameCount + index : index).GetILOffset();
        }
    }

    public static int NewOrigin(int x) => Review(x, 99);
    public static int NewStart(int x) => Review(x, 0);
    public static int NewBeforeEnd(int x) => Review(x, -2);
    public static int NewEnd(int x) => Review(x, -1);

    public static int NoResolve(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            return e.TargetSite.Module.ResolveMethod(e.TargetSite.MetadataToken) == e.TargetSite ? 1 : 0;
        }
    }

    public static int NoPrepare(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            RuntimeHelpers.PrepareMethod(e.TargetSite.MethodHandle);
            return 1;
        }
    }

    public static int NoModuleHandle(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            RuntimeHelpers.RunModuleConstructor(e.TargetSite.Module.ModuleHandle);
            return 1;
        }
    }

    public static int Arithmetic(int x)
    {
        try { return Relay.Checked(x); }
        catch (OverflowException e)
        {
            var t = new StackTrace(e);
            if (e.TargetSite.Name != "ThrowOverflowException" || e.Source != "System.Private.CoreLib") return -1;
            if (e.TargetSite != t.GetFrame(0).GetMethod()) return -2;
            if (t.GetFrame(1).GetMethod().Name != "Checked" ||
                t.GetFrame(1).GetMethod().Module.Name != "LayerOrigin.dll") return -3;
            if (e.StackTrace.Contains("ThrowOverflowException") || !e.StackTrace.Contains("Origin.Checked(")) return -4;
            return t.FrameCount;
        }
    }

    public static int Lookup(int x)
    {
        try { return Hit(x); }
        catch (Exception e)
        {
            var a = Assembly.Load(e.Source);
            var m = e.TargetSite.Module;
            if (a != m.Assembly || a.ManifestModule != m) return -1;
            if (a.GetModule("LayerEntry.dll") != null) return -2;
            return new StackTrace(e).FrameCount;
        }
    }

    public static int DelegateSite(int x)
    {
        var fn = new Func<int, int>(Origin.Add);
        try { return Hit(x); }
        catch (Exception e)
        {
            if (fn.Method.Module.Name != "LayerOrigin.dll") return -1;
            if (fn.Method.MetadataToken != 0x06000005 || fn.Method == e.TargetSite) return -2;
            return fn.Method.Module == e.TargetSite.Module ? 1 : 2;
        }
    }

    public static int NoDelegatePrepare(int x)
    {
        var fn = new Func<int, int>(Origin.Add);
        // Queue Entry.ThirdLast, which uses the same MethodDef RID as
        // Origin.Add. Its verified body cannot prepare a foreign method.
        if (x == int.MaxValue) return ThirdLast(x);
        RuntimeHelpers.PrepareMethod(fn.Method.MethodHandle);
        return 1;
    }

    private static Exception last;
    private static void Write(string name, Converter<int, int> action)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        int[] values = new int[inputs.Length];
        for(int i = 0; i < inputs.Length; i++)
        {
            last = null;
            values[i] = action(inputs[i]);
            if (last == null) continue;
            int pos = 0;
            foreach (var f in new StackTrace(last).GetFrames())
            {
                var m = f.GetMethod();
                Console.Error.WriteLine(string.Join("\t", name, inputs[i], pos++, m.Module.Name,
                    m.Module.ModuleVersionId, m.DeclaringType.FullName, m.Name,
                    m.MetadataToken.ToString("X8"), f.GetILOffset(),
                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray()), m.Attributes.ToString(),
                    Convert.ToHexString(m.Module.ResolveSignature(m.MetadataToken)), last.StackTrace.Split(Environment.NewLine)[0]));
            }
        }
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", values));
    }

    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Head), Head);
        Write(nameof(Second), Second);
        Write(nameof(ThirdLast), ThirdLast);
        Write(nameof(Caller), Caller);
        Write(nameof(Last), Last);
        Write(nameof(Site), Site);
        Write(nameof(Names), Names);
        Write(nameof(Ids), Ids);
        Write(nameof(AssemblyName), AssemblyName);
        Write(nameof(SourceText), SourceText);
        Write(nameof(NewOrigin), NewOrigin);
        Write(nameof(NewStart), NewStart);
        Write(nameof(NewBeforeEnd), NewBeforeEnd);
        Write(nameof(NewEnd), NewEnd);
        Write(nameof(Arithmetic), Arithmetic);
        Write(nameof(Lookup), Lookup);
        Write(nameof(DelegateSite), DelegateSite);
        Write(nameof(NoResolve), NoResolve);
        Write(nameof(NoPrepare), NoPrepare);
        Write(nameof(NoModuleHandle), NoModuleHandle);
        Write(nameof(NoDelegatePrepare), NoDelegatePrepare);
    }
}"""


def prepare(out):
    # One SDK invocation builds the whole dependency chain.
    out.mkdir(parents=True)
    parent = None
    for name, source in zip(LAYERS, (ORIGIN, RELAY, ENTRY), strict=True):
        folder = out / name
        folder.mkdir()
        output = "<OutputType>Exe</OutputType>" if name == "Entry" else ""
        refs = (f'<ItemGroup><ProjectReference Include="../{parent}/Layer{parent}.csproj" /></ItemGroup>'
                if parent else "")
        project = (f'<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
                   f'<LangVersion>14.0</LangVersion><DebugType>none</DebugType>{output}</PropertyGroup>'
                   f'{refs}</Project>')
        (folder / f"Layer{name}.csproj").write_text(project, encoding="utf8")
        (folder / f"{name}.cs").write_text(source + "\n", encoding="utf8")
        parent = name
    subprocess.run(["dotnet", "build", out / "Entry/LayerEntry.csproj", "-c", "Release", "-m:1", "--nologo",
                    "-p:UseSharedCompilation=false"], check=True, timeout=240)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()



def frame_offsets(out, raw):
    # Use the reference stack for module, token, frame order and the IL
    # bytes. The JIT may point at the beginning of an expression. Check
    # the operator inside it, including the retained bare-rethrow site.
    traces = defaultdict(list)
    modules, bodies = {}, {}
    for row in raw.decode().splitlines():
        case, x, i, module, mvid, owner, name, token, jit, body, flags, sig, text = row.split("\t")
        trace = traces[case, int(x)]
        require(len(trace) == int(i), row)
        require(modules.setdefault(module, mvid) == mvid, row)
        key = f"{owner}::{name}"
        entry = (module, token, bytes.fromhex(body))
        require(bodies.setdefault(key, entry) == entry, row)
        trace.append((key, int(jit)))
        if key.endswith("::ThrowOverflowException"):
            require(module == "System.Private.CoreLib.dll" and sig == "000001" and
                    flags == "Assembly, Static, HideBySig" and "Origin." in text and
                    "ThrowOverflowException" not in text, row)
    require(len(modules) == len(set(modules.values())) == 4, modules)
    for layer in LAYERS:
        require(bodies[layer + "::Hit"][:2] == (f"Layer{layer}.dll", "06000001"), layer)
    sites = {}
    proof = []
    for case, index in POSITIONS.items():
        for x in INPUTS[:-1]:
            key, jit = traces[case, x][index]
            module, token, body = bodies[key]
            if module == "System.Private.CoreLib.dll":
                require(case == "Head" and x == INPUTS[3] and key.endswith("::ThrowOverflowException"),
                        (case, x, key))
                # This helper was not interpreted. Its real caller is
                # still at sub.ovf, visible to Second in the same input.
                il = -1
            elif key == "Origin::Hit":
                location = {-1: (19, 0x5B), INPUTS[3]: (27, 0xDA)}.get(x, (30, 0x7A))
                il, op = location
            elif key == "Origin::Reset":
                il, op = 1, 0x7A
            elif key == "Relay::Hit" and x == 1:
                il, op = 15, 0x7A
            elif key == "Relay::Hit" and case == "ThirdLast" and x < 0:
                il, op = 26, 0x6F
            elif key == "Relay::Replay":
                il, op = 49 if x == 0 else 18, 0x28
            else:
                require(key in ("Entry::Hit", "Relay::Hit", "Entry::Point", "Entry::Review"), key)
                il, op = 1, 0x28
            if il >= 0:
                require(body[il] == op, (case, x, body.hex(), il, op))
            sites[case, x] = (jit, il)
            proof.append(f"{case}\t{x}\t{module}\t{token}\t{key}\t{jit}\t{il}\n")
    (out / "sites.tsv").write_text("".join(proof), encoding="utf8")
    return sites, bodies


def verify_events(out, dlls, bodies, cases):
    # Linked observations are evidence of execution, not fabricated CoreLib
    # entries. A bare rethrow's IL is observable here, while the stack
    # continues to report the original throwing / calling instruction.
    images = {p.name: digest(p) for p in dlls}
    observed = defaultdict(list)
    for line in (out / "managed.tsv").read_text(encoding="utf8").splitlines():
        root, source, caller, pos, member, image, target, name, event = line.split("\t")
        if event not in ("throw", "rethrow"):
            continue
        module, token, body = bodies[name]
        il = int(pos.removeprefix("IL_"), 16)
        require(caller == target == token and source == image == images[module] and member == "00000000", line)
        if name == "Origin::Checked":
            require(body[il] in (0xDB, 0xD6, 0xB3, 0xD8, 0xB4), line)
        elif event == "rethrow":
            require(body[il:il + 2] == b"\xFE\x1A", line)
        else:
            require(body[il] in (0x7A, 0x5B, 0xDA, 0x6F), line)
        observed[root.removeprefix("Entry::")].append((name, il, event))
    require(set(observed) == set(cases), list(observed))
    for case in cases:
        if case == "Arithmetic":
            require(observed[case] == [("Origin::Checked", il, "throw") for il in (6, 18, 31, 43, 46)],
                    observed[case])
            continue
        expected = []
        for n, il in enumerate([30, 30, 19, 27]):
            expected.append(("Origin::Hit", il, "throw"))
            if case.startswith("New"):
                expected.append(("Origin::Reset", 1, "throw"))
                if n:
                    expected.append(("Relay::Replay", 43 if n == 1 else 59, "rethrow"))
                else:
                    expected.append(("Origin::Fire", 1, "throw"))
            elif case == "Ids":
                expected.append(("Origin::Fire", 1, "throw"))
            else:
                expected.append(("Relay::Hit", (31, 15, 26, 26)[n], "throw" if n else "rethrow"))
        require(observed[case] == expected, (case, observed[case], expected))
    return sum(map(len, observed.values()))


def verify(hosts, runtime, out):
    fx = framework(runtime)
    dlls = [out / t / "bin/Release/net10.0" / f"Layer{t}.dll" for t in LAYERS]
    plain, audit = [hosts / f"{name}.exe" for name in ("priority_plain", "bcl_audit_host")]
    images = [*dlls[:2], *fx]
    inputs = [*dlls, *fx, plain, audit]
    hashes = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="utf8")
    ref = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", dlls[-1]],
                         capture_output=True, timeout=90, check=True)
    (out / "raw.tsv").write_bytes(ref.stderr)
    calls = out / "calls.tsv"
    (out / "oracle.tsv").write_bytes(ref.stdout)
    codes = {"NoResolve": 5, "NoPrepare": 3, "NoModuleHandle": 5, "NoDelegatePrepare": 5}
    positive, negative = [], []
    for row in ref.stdout.splitlines(keepends=True):
        (negative if row.split()[1].decode() in codes else positive).append(row)
    calls.write_bytes(b"".join(positive))
    sites, bodies = frame_offsets(out, ref.stderr)
    cases = {}
    for line in calls.read_text(encoding="utf8").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in cases and len(values) == len(INPUTS), line)
        cases[name] = list(map(int, values))
    expected = {"Site": [41, 32, 61, 74, 17], "Names": [4, 3, 6, 7, 17], "Ids": [6, 6, 6, 7, 17],
                "AssemblyName": [4, 3, 6, 7, 17], "SourceText": [4, 3, 6, 7, 17],
                "NewOrigin": [611, 312, 312, 312, 17], "Arithmetic": [4] * 5,
                "Lookup": [4, 3, 6, 7, 17], "DelegateSite": [1, 2, 1, 2, 17]}
    require({k: v for k, v in cases.items() if k not in POSITIONS} == expected, cases)
    differences = []
    for case in POSITIONS:
        require(cases[case][-1] == 17, cases[case])
        for x, expected_value in zip(INPUTS[:-1], cases[case][:-1], strict=True):
            jit, il = sites[case, x]
            require(jit == expected_value, (case, jit, expected_value))
            if jit != il:
                differences.append(f"Entry::{case} input={x} expected={jit} actual={il} status=0")
    status, log = run_hosts(plain, audit, images, dlls[-1], calls, out)
    require(status == int(bool(differences)), log)
    require([line for line in log if " status=" in line] == differences, log)
    for case in expected:
        require(f"PASS Entry::{case} 5" in log, log)
    count = verify_events(out, dlls, bodies, cases)
    bad = out / "negative"
    bad.mkdir()
    refusals = bad / "cases.tsv"
    refusals.write_bytes(b"".join(negative))
    require([row.split() for row in refusals.read_text(encoding="utf8").splitlines()] ==
            [["Entry", case, "1", "1", "1", "1", "17"] for case in codes], negative)
    status, log = run_hosts(plain, audit, images, dlls[-1], refusals, bad)
    # TargetSite.MethodHandle fails the existing typed verifier. A delegate
    # MethodInfo reaches the runtime and its foreign MethodDef must stay foreign.
    failures = [f"Entry::{case} input={x} expected={17 if x == INPUTS[-1] else 1} actual=-2147483648 status={code}"
                for case, code in codes.items() for x in (INPUTS if code == 3 else INPUTS[:-1])]
    require(status == 1 and [row for row in log if " status=" in row] == failures, log)
    for reason in ("metadata query for foreign image", "operand type mismatch", "foreign module", "foreign method"):
        require(any(reason in line for line in log), (reason, log))
    # Imported Origin.Add and the queued Entry.ThirdLast share RID 5.
    # The four foreign handles must stop before PrepareMethod (IL_0027).
    rows = [line.split("\t") for line in (bad / "dispatch.tsv").read_text(encoding="utf8").splitlines()]
    preparations = [(il, op, token) for root, il, op, token, _, _ in rows if root == "Entry::NoDelegatePrepare"]
    require(preparations.count(("IL_0016", "28", "06000005")) == 1, preparations)
    require(sum(il == "IL_0022" and op == "6F" for il, op, _ in preparations) == 4, preparations)
    require(not any(il == "IL_0027" for il, _, _ in preparations), preparations)
    require(not any(row[0] == "Entry::NoPrepare" for row in rows), "verifier allowed method handle")
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    unknown = sum(il == -1 for _, il in sites.values())
    print(f"Both hosts matched {len(cases)*5-len(differences)}/{len(cases)*5} raw .NET values")
    print(f"Checked {len(sites)-unknown} IL sites, {unknown} unavailable builtin, "
          f"{len(differences)} raw offset differences, {count} linked fault events, {len(failures)} rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    prepare(args.out)
    verify(args.hosts, args.runtime, args.out)

