"""Check Decimal identity and signature slots on fresh Windows x64 hosts.

python -B tests/compat/bcl_audit/decimal_identity.py --hosts HOSTS --runtime FX --out NEW --phase prefer
Use baseline for the earlier scalar-only build and removed after deleting legacy sign handlers.
The independent .NET 10.0.14 oracle sees only the original input assemblies.
The modified copies go through the ordinary NovaCLR loading and invocation APIs.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, expected_events, invoke
from decimal_cases import value_dispatch
from external_cases import build
from migration import require
from scalar_cases import reference


ALIAS = ('<ItemGroup><ProjectReference Include="../shadow/Shadow.csproj" '
         'Aliases="shadow"/></ItemGroup>')
SHADOW = "namespace System; public readonly struct Decimal { public readonly long Bits; }"
BRIDGE = """extern alias shadow;
using System;
public static class Bridge {
    public static decimal MathAbs(decimal value) => Math.Abs(value);
    public static decimal Select(int x, decimal one, decimal two) => x < 0 ? two : one;
    public static decimal Borrow(ref decimal value) => value;
    public static shadow::System.Decimal Marker(shadow::System.Decimal value) => value;
}
"""
CLIENT = r"""extern alias shadow;
using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

public static class Entry {
    public static int Direct(int x) => decimal.GetBits(Math.Abs(new decimal(x, 0, 0, true, 2)))[3];
    public static int Foreign(int x) => decimal.GetBits(Bridge.MathAbs(new decimal(x, 0, 0, true, 2)))[0];
    public static int Mixed(int x) => decimal.GetBits(Bridge.Select(x, new decimal(23), new decimal(31)))[0];
    public static int ByRef(int x) {
        decimal n = new decimal(x);
        return decimal.GetBits(Bridge.Borrow(ref n))[0];
    }
    public static shadow::System.Decimal Marker(shadow::System.Decimal value) => value;

    // Locate the actual blob and Assembly row. All edited signatures in this
    // fixture have one-byte lengths. The framework's signature stays intact.
    private static void Blob(string key, Module module, int token) {
        using var file = File.OpenRead(module.FullyQualifiedName);
        using var pe = new PEReader(file);
        var md = pe.GetMetadataReader();
        int rid = token & 0xffffff;
        var handle = token >> 24 == 6
            ? md.GetMethodDefinition(MetadataTokens.MethodDefinitionHandle(rid)).Signature
            : md.GetMemberReference(MetadataTokens.MemberReferenceHandle(rid)).Signature;
        var bytes = md.GetBlobBytes(handle);
        if (bytes.Length >= 128) throw new Exception(key);
        int root = pe.PEHeaders.MetadataStartOffset;
        int pos = root + md.GetHeapMetadataOffset(HeapIndex.Blob) + MetadataTokens.GetHeapOffset(handle) + 1;
        int version = root + md.GetTableMetadataOffset(TableIndex.Assembly) + 4;
        Console.Error.WriteLine($"blob\t{key}\t{pos}\t{Convert.ToHexString(bytes)}\t{version}");
        if (key != "Bridge") return;
        int width = md.GetTableRowSize(TableIndex.TypeRef);
        if (width != 6) throw new Exception("expected small TypeRef table");
        foreach (var h in md.TypeReferences) {
            var tr = md.GetTypeReference(h);
            if (md.GetString(tr.Namespace) != "System" || md.GetString(tr.Name) != "Decimal") continue;
            var assembly = (AssemblyReferenceHandle)tr.ResolutionScope;
            var name = md.GetString(md.GetAssemblyReference(assembly).Name);
            int typeRow = MetadataTokens.GetRowNumber(h);
            int offset = root + md.GetTableMetadataOffset(TableIndex.TypeRef) + (typeRow - 1) * width;
            int scope = (MetadataTokens.GetRowNumber(assembly) << 2) | 2;
            Console.Error.WriteLine($"scope\t{name}\t{offset}\t{scope}\t{typeRow}");
        }
    }

    private static void Site(Type source, string method, Type target, string name) {
        var caller = source.GetMethod(method);
        var il = caller.GetMethodBody().GetILAsByteArray();
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++) {
            if (il[i] != 0x28 || il[i+4] != 0x0a) continue;
            int token = BitConverter.ToInt32(il, i+1);
            var found = caller.Module.ResolveMethod(token);
            if (found.DeclaringType != target || found.Name != name) continue;
            Console.Error.WriteLine($"site\t{method}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{token:X8}\t" +
                                    $"{found.MetadataToken:X8}\t{target.FullName}::{name}");
            Blob(method + "Ref", caller.Module, token);
            Blob(method + "Def", found.Module, found.MetadataToken);
            count++;
        }
        if (count != 1) throw new Exception(method);
    }

    private static void Row(string name, Converter<int, int> fn, Type target, string method) {
        int[] input = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(input, fn)));
        Site(typeof(Entry), name, target, method);
    }

    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        var fake = typeof(shadow::System.Decimal);
        if (fake.FullName != typeof(decimal).FullName || fake == typeof(decimal) ||
            fake.Assembly.GetName().Name != "Shadow") throw new Exception("invalid shadow type");
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        foreach (var owner in new[] {typeof(Entry), typeof(Bridge)}) {
            var marker = owner.GetMethod("Marker");
            if (marker.ReturnType != fake) throw new Exception("wrong marker");
            Blob(owner.Name, marker.Module, marker.MetadataToken);
        }
        Site(typeof(Bridge), "MathAbs", typeof(Math), "Abs");
        Row("Direct", Direct, typeof(Math), "Abs");
        Row("Foreign", Foreign, typeof(Bridge), "MathAbs");
        Row("Mixed", Mixed, typeof(Bridge), "Select");
        Row("ByRef", ByRef, typeof(Bridge), "Borrow");
    }
}
"""


def prepare(out):
    shadow = build(out / "shadow", "Shadow", SHADOW, PROJECT)
    bridge = build(out / "bridge", "Bridge", BRIDGE, PROJECT + ALIAS)
    caller = build(out / "caller", "Identity", CLIENT, "<OutputType>Exe</OutputType>" + PROJECT +
                   ALIAS + reference("Bridge", "bridge"))
    for dll in (bridge, shadow):
        require(digest(caller.with_name(dll.name)) == digest(dll), "oracle dependency drift")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=90, check=True)
    core, *lines = oracle.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "oracle CoreLib mismatch")
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "metadata.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] ==
            ["Direct", "Foreign", "Mixed", "ByRef"], "oracle workload")
    sites, blobs, scopes = {}, {}, {}
    for kind, key, *data in (line.split("\t") for line in lines):
        if kind == "site":
            sites[key] = data
        elif kind == "scope":
            require(key not in scopes, "duplicate Decimal TypeRef")
            scopes[key] = tuple(map(int, data))
        else:
            require(kind == "blob" and key not in blobs, "unexpected metadata")
            blobs[key] = (int(data[0]), bytes.fromhex(data[1]), int(data[2]))
    return caller, bridge, shadow, sites, blobs, scopes, {r[1]: list(map(int, r[2:])) for r in rows}


def variants(out, caller, bridge, core, blobs, scopes):
    # Derive every offset and coded index from the freshly built assemblies.
    # No metadata from one image is used as an address in the other.
    for key, (pos, data, _) in blobs.items():
        owner = core if key in ("DirectDef", "MathAbsDef") else (
            bridge if key in ("Bridge", "MathAbsRef") or key.endswith("Def") else caller)
        require(owner.read_bytes()[pos-1:pos+len(data)] == bytes([len(data)]) + data, key + " blob drift")
    operand = blobs["DirectRef"][1]
    require(operand == blobs["MathAbsRef"][1] == blobs["ForeignRef"][1] == blobs["ForeignDef"][1]
            and len(operand) == 6 and operand[:3] == b"\0\x01\x11" and operand[2:4] == operand[4:]
            and operand[3] & 3 == 1, "expected identical one-byte Decimal TypeRef operands")
    require(blobs["DirectDef"][1] == blobs["MathAbsDef"][1] == bytes.fromhex("0001118204118204"),
            "expected a distinct CoreLib Decimal TypeDef")
    require(blobs["ByRefRef"][1] == blobs["ByRefDef"][1] == operand[:4] + b"\x10" + operand[4:],
            "byref refused for a reason unrelated to slot shape")
    require(set(scopes) == {"System.Runtime", "Shadow"}, "expected two distinct Decimal scopes")
    pos, real, rid = scopes["System.Runtime"]
    _, fake, fake_rid = scopes["Shadow"]
    require(real != fake and operand[3] == (rid << 2 | 1), "incorrect Decimal scope")
    marker = (fake_rid << 2) | 1
    require(marker != operand[3] and marker < 128, "expected a different, one-byte shadow TypeRef")
    mixed = b"\0\x03" + operand[2:4] + b"\x08" + operand[2:]
    require(blobs["MixedRef"][1] == blobs["MixedDef"][1] == mixed, "mixed slot layout")
    changes = {}
    edits = ["case\timage\tfile_offset\told\tnew"]

    def change(label, source, offset, before, after):
        image = bytearray(source.read_bytes())
        require(len(before) == len(after) and before != after and
                image[offset:offset + len(before)] == before, label + " source mismatch")
        image[offset:offset + len(after)] = after
        path = out / (label + ".dll")
        path.write_bytes(image)
        changes[label] = (path, bridge) if source == caller else (caller, path)
        edits.append(f"{label}\t{source.name}\t{offset}\t{before.hex()}\t{after.hex()}")

    for label, owner, slot in (("caller", caller, "MixedRef"), ("target", bridge, "MixedDef")):
        for kind, index in (("return", 3), ("parameter", 8)):
            change(label + "-" + kind, owner, blobs[slot][0] + index,
                   bytes([operand[3]]), bytes([marker]))
    # The MethodDef and MemberRef blobs remain byte-identical. Only the
    # TypeRef ResolutionScope now names a different System.Decimal definition.
    change("shadow-scope", bridge, pos, real.to_bytes(2, "little"), fake.to_bytes(2, "little"))
    change("wrong-version", bridge, blobs["MixedDef"][2], b"\x01\0", b"\x02\0")
    (out / "mutations.tsv").write_text("\n".join(edits) + "\n", encoding="ascii")
    return changes


def check_path(name, route, trace, events, sites, client, library):
    if route == "reject":
        require(not trace and not events, name + " ran before rejection")
        return
    entry = "Entry::" + name
    # The Release caller constructs one five-part Decimal or two Decimal(int)
    # operands before the tested method, then calls GetBits immediately.
    constructors = ([(3, "0A000011", 0), (10, "0A000011", 0)] if name == "Mixed"
                    else [(5, "0A00000D", 4)])
    legacy = "00000012" if route == "legacy" else None
    expected = list(value_dispatch(name, sites[name], constructors, legacy))
    require(trace == expected * len(INPUTS), name + " wrong dispatch sequence")
    if route == "legacy":
        require(not events, name + " unexpected managed dispatch")
        return
    if name == "Mixed":
        frame = [entry, client, *sites[name][:3], library, *sites[name][3:]]
        expected = [frame + [event] for event in ("enter", "return")]
    else:
        expected = expected_events(name, "MathAbs", sites, client, library)
    require(events == expected * 5, name + " wrong linked assembly, signature or call chain")


def verify(hosts, runtime, out, phase):
    require(not out.is_relative_to(runtime), "keep generated assemblies outside the runtime")
    fx = [runtime / name for name in IMAGES]
    for path in fx:
        require(digest(path) == IMAGES[path.name], "wrong runtime " + path.name)
    out.mkdir(parents=True)
    caller, bridge, shadow, sites, blobs, scopes, rows = prepare(out)
    require(sites["Direct"][3:] == sites["MathAbs"][3:] == ["06000636", "System.Math::Abs"],
            "wrong Math.Abs target")
    changes = variants(out, caller, bridge, fx[1], blobs, scopes)
    files = [Path(__file__), hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe",
             *fx, caller, bridge, shadow, *sorted(out.glob("*.dll")),
             out / "oracle.tsv", out / "metadata.tsv", out / "mutations.tsv"]
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    route = "reject" if phase == "baseline" else "managed"
    jobs = [("direct", "Direct", "legacy" if phase == "baseline" else "managed", caller, bridge),
            ("foreign", "Foreign", route, caller, bridge), ("mixed", "Mixed", route, caller, bridge),
            ("byref", "ByRef", "reject", caller, bridge)]
    jobs += [(label, "Mixed", "reject", *images) for label, images in changes.items()]
    jobs.append(("restored", "Mixed", route, caller, bridge))
    summary = ["phase\tcase\tentry\troute\trows_per_host\tmanaged_events"]
    for label, name, expected, client, library in jobs:
        actual, trace, managed = invoke(hosts, out, label, [library, shadow, *fx], client, {name: rows[name]})
        events = [s.split("\t") for s in managed.read_text().splitlines()]
        require([actual[name, x] for x in INPUTS] == answers(name, rows[name], expected),
                f"{label} incorrect status or output, see {out}")
        check_path(name, expected, trace, events, sites, hashes[client], hashes[library])
        summary.append(f"{phase}\t{label}\t{name}\t{expected}\t5\t{len(events)}")
        print(f"PASS {phase} {label} {expected}, 5 rows per host", flush=True)
    for suffix in ("priority_plain.log", "bcl_audit_host.log", "dispatch.tsv", "managed.tsv"):
        require((out / ("mixed." + suffix)).read_bytes() == (out / ("restored." + suffix)).read_bytes(),
                "restored run differs")
    require(all(digest(path) == sha for path, sha in hashes.items()), "input drift")
    (out / "summary.tsv").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), default="prefer")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.phase)
