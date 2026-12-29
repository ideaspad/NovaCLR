"""Compare actual ExceptionDispatchInfo.Throw instructions with Microsoft JIT positions."""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = ("Direct", "RelayThrow", "Guard", "Through", "Static", "Identity", "Offset")

ORIGIN = r'''using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Origin
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int x)
    {
        if (x == int.MaxValue) return 17;
        if (x == -1) return 1 / unchecked(x + 1);
        throw null;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Guard(int x)
    {
        if (x == int.MaxValue) return 17;
        Edi.Throw(null);
        return 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Bounce(Edi info)
    {
        info.Throw();
        return 19;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Wrap(Exception ex)
    {
        Edi.Throw(ex);
        return 20;
    }
}
'''

RELAY = r'''using System;
using System.Runtime.CompilerServices;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;
public static class Relay
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int Raise(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        return callback(x);
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    public static int RaiseAgain(Edi info) => Origin.Bounce(info);
}
'''

ENTRY = r'''using System;
using System.Diagnostics;
using System.Reflection;
using Edi = System.Runtime.ExceptionServices.ExceptionDispatchInfo;

public static class Entry
{
    public static int Direct(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        try { return callback(x); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            if (e.Source != "LayerOrigin" || e.TargetSite != callback.Method) return -1;
            var first = t.GetFrame(0);
            if (first.GetMethod() != callback.Method || first.GetMethod().Module != callback.Method.Module) return -2;
            return (t.FrameCount * 100) + first.GetILOffset();
        }
    }

    public static int RelayThrow(int x)
    {
        var callback = new Func<int, int>(Origin.Raise);
        try { return callback(x); }
        catch (Exception e)
        {
            try { Relay.RaiseAgain(Edi.Capture(e)); }
            catch (Exception again)
            {
                var t = new StackTrace(again);
                if (again != e || e.Source != "LayerOrigin" || e.TargetSite != callback.Method) return -1;
                if (t.GetFrame(2).GetMethod().Name != "Throw") return -2;
                return t.FrameCount * 100 + t.GetFrame(2).GetILOffset();
            }
        }
        return -3;
    }

    public static int Guard(int x)
    {
        var callback = new Func<int, int>(Origin.Guard);
        try { return callback(x); }
        catch (ArgumentNullException ex)
        {
            var t = new StackTrace(ex);
            if (ex.ParamName != "source" || t.GetFrame(3).GetMethod() != callback.Method) return -1;
            return t.FrameCount * 100 + t.GetFrame(2).GetILOffset();
        }
    }

    public static int Through(int x)
    {
        var callback = new Func<Edi, int>(Origin.Bounce);
        var ex = new InvalidOperationException();
        try { return callback(Edi.Capture(ex)); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            if (e != ex || t.GetFrame(1).GetMethod() != callback.Method) return -1;
            return t.FrameCount * 100 + t.GetFrame(0).GetILOffset();
        }
    }

    public static int Static(int x)
    {
        var callback = new Func<Exception, int>(Origin.Wrap);
        var ex = new InvalidOperationException();
        try { return callback(ex); }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            if (e != ex || t.GetFrame(2).GetMethod() != callback.Method) return -1;
            return t.FrameCount * 100 + t.GetFrame(1).GetILOffset();
        }
    }

    private static int Inspect(int x, int kind)
    {
        var ex = new InvalidOperationException();
        try
        {
            if (x < 0) Edi.Throw(ex);
            else Edi.Capture(ex).Throw();
        }
        catch (Exception e)
        {
            var t = new StackTrace(e);
            var frame = t.GetFrame(x < 0 ? 1 : 0);
            if (kind == 0)
            {
                if (e != ex || frame.GetMethod().Module.Name != "System.Private.CoreLib.dll") return -1;
                if (frame.GetMethod().Name != "Throw" || e.Source != "System.Private.CoreLib") return -2;
                return t.FrameCount;
            }
            if (!frame.HasILOffset()) return -1;
            return frame.GetILOffset();
        }
        return -3;
    }

    public static int Identity(int x) => Inspect(x, 0);
    public static int Offset(int x) => Inspect(x, 1);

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
                    Convert.ToHexString(m.GetMethodBody().GetILAsByteArray())));
            }
        }
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", values));
    }
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception();
        var core = typeof(Edi).Module;
        foreach (var field in typeof(Edi).GetFields(BindingFlags.Instance | BindingFlags.NonPublic))
            Console.Error.WriteLine(string.Join("\t","Field",field.Name,field.FieldType.FullName,
                field.MetadataToken.ToString("X8"), field.Attributes,
                Convert.ToHexString(core.ResolveSignature(field.MetadataToken))));
        var method = typeof(Exception).GetMethod("RestoreDispatchState", BindingFlags.Instance | BindingFlags.NonPublic);
        Console.Error.WriteLine(string.Join("\t","Restore",method.Name,method.MetadataToken.ToString("X8"),
            method.Attributes, Convert.ToHexString(core.ResolveSignature(method.MetadataToken)),
            Convert.ToHexString(method.GetMethodBody().GetILAsByteArray())));
        AppDomain.CurrentDomain.FirstChanceException += (_, data) => last = data.Exception;
        Write(nameof(Direct), Direct);
        Write(nameof(RelayThrow), RelayThrow);
        Write(nameof(Guard), Guard);
        Write(nameof(Through), Through);
        Write(nameof(Static), Static);
        Write(nameof(Identity), Identity);
        Write(nameof(Offset), Offset);
    }
}
'''



def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    images = []
    for name, code in [("Origin", ORIGIN), ("Relay", RELAY), ("Entry", ENTRY)]:
        output = "<OutputType>Exe</OutputType>" if name == "Entry" else ""
        project = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType>" + output + "</PropertyGroup>"
        if images:
            dep = images[-1].stem.removeprefix("Layer")
            project += f'<ItemGroup><ProjectReference Include="../{dep}/Layer{dep}.csproj" /></ItemGroup>'
        images.append(build(out / name, "Layer" + name, code, project))
    for dll in images[:-1]:
        require(dll.read_bytes() == images[-1].with_name(dll.name).read_bytes(), dll)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", images[-1]],
                            capture_output=True, timeout=120)
    (out / "calls.tsv").write_bytes(oracle.stdout)
    (out / "raw.tsv").write_bytes(oracle.stderr)
    require(oracle.returncode == 0, oracle.stderr[-512:])
    return images


def records(out):
    frames = {}
    for row in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        columns = row.split("\t")
        if columns[0] in ("Field", "Restore"):
            continue
        case, x, index, module, mvid, owner, method, token, offset, code = columns
        stack = frames.setdefault((case, int(x)), [])
        require(int(index) == len(stack) and bool(mvid), row)
        stack.append((module, owner, method, token, int(offset), bytes.fromhex(code)))
    return frames


def positions(out, fx):
    frames = records(out)
    case_rows = (out / "calls.tsv").read_text(encoding="utf-8").splitlines()
    expected = ["PASS Entry::Identity 5", "NovaCLR priority methods=7 rows=35 exceptions=0"]
    bodies = {}
    for method, line in zip(METHODS, case_rows, strict=True):
        entry, name, *answers = line.split("\t")
        require((entry, name) == ("Entry", method), line)
        for x, value in zip(INPUTS, map(int, answers), strict=True):
            trace = frames.get((name, x), [])
            if not trace:
                require(name in METHODS[:3] and x == INPUTS[-1] and value == 17, line)
                continue
            if name == "Identity":
                require(len(trace) == value and value == (3 if x < 0 else 2), line)
                continue
            at = {"Direct": 0, "RelayThrow": 2, "Guard": 2, "Through": 0, "Static": 1,
                  "Offset": int(x < 0)}[name]
            module, owner, target, token, reference, il = trace[at]
            tag = 0 if name == "Offset" else len(trace) * 100
            require(value == tag + reference, (name, value, trace))
            if name == "Direct":
                require((module, owner, target) == ("LayerOrigin.dll", "Origin", "Raise"), trace)
                require(il[-1] == 0x7A and il[-4] == 0x5B, il)
                actual = len(il) - (4 if x == -1 else 1)
            else:
                require(module == "System.Private.CoreLib.dll" and target == "Throw" and
                        owner == "System.Runtime.ExceptionServices.ExceptionDispatchInfo", trace)
                static = name in {"Guard", "Static"} or (name == "Offset" and x < 0)
                require(bodies.setdefault(static, (token, il)) == (token, il), trace)
                if static:
                    require(il[0:2] == b"\x02\x28" and il[-6] == 0x6F and il[-1] == 0x2A, il)
                    actual = 1 if name == "Guard" else len(il) - 6
                else:
                    require(il[-1] == 0x7A, il)
                    actual = len(il) - 1
            require(actual != reference, (name, actual))
            expected.append(f"Entry::{name} input={x} expected={value} actual={tag + actual} status=0")
    core = fx[1].read_bytes()
    require(len(bodies) == 2 and len(expected) == 29, expected)
    for _, il in bodies.values():
        require(core.count(il) == 1, "missing or ambiguous dispatch method")
    return expected, bodies

def check_events(out, images):
    digests = {p.stem.removeprefix("Layer"): hashlib.sha256(p.read_bytes()).hexdigest() for p in images}
    require(len(set(digests.values())) == 3, images)
    stack = []
    seen = []
    entered = 0
    for row in (out / "managed.tsv").read_text(encoding="ascii").splitlines():
        root, source, caller, site, member, dest, target, name, event = row.split("\t")
        edge = root, source, caller, site, member, dest, target, name
        require(dest == digests[name.split("::")[0]], row)
        if event == "enter":
            expected = (stack[-1][5], stack[-1][6]) if stack else (digests["Entry"], caller)
            require((source, caller) == expected and caller.startswith("06") and member.startswith("0A"), row)
            stack.append(edge)
            entered += 1
        elif event == "throw":
            require(stack and stack[-1][5:] == edge[5:] and (source, caller) == (dest, target) and
                    member == "00000000", row)
            seen.append((root, name, caller, site))
        else:
            require(event in ("unwind", "return") and stack and stack.pop() == edge, row)
    require(not stack and entered == 33, entered)
    expected = []
    for method in METHODS[:2]:
        for x in INPUTS[:-1]:
            site = "IL_0013" if x == -1 else "IL_0016"
            expected.append(("Entry::" + method, "Origin::Raise", "06000001", site))
            if method == "RelayThrow":
                expected.append(("Entry::RelayThrow", "Origin::Bounce", "06000003", "IL_0001"))
    expected.extend([("Entry::Guard", "Origin::Guard", "06000002", "IL_000C")] * 4)
    expected.extend([("Entry::Through", "Origin::Bounce", "06000003", "IL_0001")] * 5)
    expected.extend([("Entry::Static", "Origin::Wrap", "06000004", "IL_0001")] * 5)
    require(seen == expected, seen)


def controls(out, hosts, fx, images, bodies):
    # Only the two NovaCLR processes see these private variants. Deliberately
    # altered images do not count as executions of the Microsoft release.
    plain, audit = (hosts / (n + ".exe") for n in ("priority_plain", "bcl_audit_host"))
    root = out / "controls"
    root.mkdir()
    cases = root / "offset.tsv"
    cases.write_bytes(next(row for row in (out / "calls.tsv").read_bytes().splitlines(keepends=True)
                           if row.split()[1] == b"Offset"))
    offsets = list(map(int, cases.read_text(encoding="utf-8").split()[2:]))
    instance_token, instance = bodies[False]
    wrapper_token, wrapper = bodies[True]
    require(instance[0:2] == b"\x02\x7B" and instance[6:8] == b"\x02\x7C" and instance[12] == 0x6F and
            instance[17:23] == instance[:6] and instance[23:] == b"\x7A", instance)
    require(wrapper[6] == 0x6F and wrapper[11:] == b"\x2A", wrapper)
    core = fx[1].read_bytes()
    # Keep the exception on the stack with dup. This changes the offset of
    # throw without changing the EDI state, the signature or the method size.
    shorter = instance[:6] + b"\x25" + instance[6:17] + b"\x7A" + b"\x00" * 5
    variants = [
        ("dup", instance, shorter, 0, None),
        ("wrong-field", instance, instance[:2] + instance[8:12] + instance[6:], 1, "invalid dispatch exception field"),
        ("wrong-method", instance, instance[:13] + wrapper[7:11] + instance[17:], 12, "invalid dispatch restore owner"),
        ("no-restore", instance, instance[:12] + b"\x26\x26\x00\x00\x00" + instance[17:], 12,
         "unsupported dispatch IL opcode"),
        ("bad-capture", wrapper, wrapper[:2] + wrapper[7:11] + wrapper[6:], 1, "invalid dispatch capture call"),
    ]
    for name, original, replacement, location, refusal in variants:
        require(len(replacement) == len(original), name)
        folder = root / name
        folder.mkdir()
        altered = folder / fx[1].name
        altered.write_bytes(core.replace(original, replacement))
        rc, log = run_hosts(plain, audit, [*images[:2], fx[0], altered], images[-1], cases, folder)
        expected = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        diagnostic = None
        for x, value in zip(INPUTS, offsets, strict=True):
            prefix = f"Entry::Offset input={x} expected={value}"
            if refusal and (original == instance or x < 0):
                token = wrapper_token if original == wrapper else instance_token
                expected.append(prefix + " actual=-2147483648 status=5")
                diagnostic = (f"  invoke: 0x{token} IL_{location:04X}: {refusal} "
                              "[System.Private.CoreLib.dll!System.Runtime.ExceptionServices.ExceptionDispatchInfo.Throw]")
            else:
                cursor = len(wrapper) - 6 if x < 0 else shorter.index(0x7A) if name == "dup" else len(instance) - 1
                expected.append(f"{prefix} actual={cursor} status=0")
            # The host queries the persistent diagnostic on every mismatch.
            # The valid instance after a bad wrapper still returns status 0.
            if diagnostic:
                expected.append(diagnostic)
        require((rc, log) == (1, expected), (name, log))


def verify(hosts, runtime, out, images):
    plain, audit = (hosts / (n + ".exe") for n in ("priority_plain", "bcl_audit_host"))
    fx = framework(runtime)
    cases = out / "calls.tsv"
    files = [plain, audit, *fx, *images, cases, out / "raw.tsv"]
    digests = {p: hashlib.sha256(p.read_bytes()).hexdigest() for p in files}
    (out / "inputs.sha256").write_text("".join(
        f"{value}  {p.name}\n" for p, value in digests.items()), encoding="utf-8")
    expected, bodies = positions(out, fx)
    result = run_hosts(plain, audit, [*images[:2], *fx], images[-1], cases, out)
    require(result == (1, expected), result)
    check_events(out, images)
    controls(out, hosts, fx, images, bodies)
    require(all(hashlib.sha256(p.read_bytes()).hexdigest() == value for p, value in digests.items()), "input drift")
    print("Both hosts: 8 exact values, 27 instruction vs JIT offset differences, 5 body controls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
