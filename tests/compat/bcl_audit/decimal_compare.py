"""Compare .NET 10.0.14 x64 Decimal operators against both NovaCLR hosts.

Run decimal_compare.py --hosts HOSTS --runtime FX --out NEW --recovery EXE.
Compile decimal_recovery.c against the same Release library for phase removed.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_scale import LIMIT, decimal, matrix, table
from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import reference
import scale_proof as proof

OPS = {"Less": ("<", "060003F1", "0000000D"), "Greater": (">", "060003F3", "0000000F")}
BRIDGE = """public static class Bridge {
    public static bool Less(decimal a, decimal b) => a < b;
    public static bool Greater(decimal a, decimal b) => a > b;
}"""
ORACLE = r"""
    static void Site(Type owner, string name, Type targetType, string op) {
        var method = owner.GetMethod(name);
        var il = method.GetMethodBody().GetILAsByteArray();
        // Entry converts bool to int with ldc.i4.0, cgt.un. Bridge returns bool directly.
        int i = il.Length - (owner == typeof(Entry) ? 9 : 6);
        if (il[i] != 0x28 || il[i+4] != 0x0a || il[^1] != 0x2a) throw new Exception(name);
        int raw = BitConverter.ToInt32(il, i+1);
        var target = (System.Reflection.MethodInfo)method.Module.ResolveMethod(raw);
        if (!target.IsStatic || target.DeclaringType != targetType || target.Name != op ||
            target.ReturnType != typeof(bool) || target.GetParameters().Length != 2 ||
            Array.Exists(target.GetParameters(), p => p.ParameterType != typeof(decimal)))
            throw new Exception(name);
        Console.Error.WriteLine($"{name}\t{method.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                $"{target.MetadataToken:X8}\t{targetType.FullName}::{op}");
        if (name != "LessEdges") return;
        using var pe = new PEReader(System.IO.File.OpenRead(method.Module.FullyQualifiedName));
        var md = pe.GetMetadataReader();
        var signature = md.GetMemberReference(MetadataTokens.MemberReferenceHandle(raw & 0xffffff)).Signature;
        var offset = pe.PEHeaders.MetadataStartOffset + md.GetHeapMetadataOffset(HeapIndex.Blob)
                     + MetadataTokens.GetHeapOffset(signature);
        Console.Error.WriteLine($"blob\t{offset}\t{Convert.ToHexString(md.GetBlobBytes(signature))}");
        foreach (var h in md.TypeReferences) {
            var t = md.GetTypeReference(h);
            if (md.GetString(t.Namespace) == "System" && md.GetString(t.Name) == "Guid")
                Console.Error.WriteLine($"guid\t{(MetadataTokens.GetRowNumber(h)<<2)|1}");
        }
        foreach (var h in md.AssemblyReferences) {
            var assembly = md.GetString(md.GetAssemblyReference(h).Name);
            if (assembly != "System.Runtime" && assembly != "CompareBridge") continue;
            var row = md.GetTableMetadataOffset(TableIndex.AssemblyRef)
                      + (MetadataTokens.GetRowNumber(h)-1) * md.GetTableRowSize(TableIndex.AssemblyRef);
            Console.Error.WriteLine($"{assembly}\t{pe.PEHeaders.MetadataStartOffset+row}");
        }
        using var core = new PEReader(System.IO.File.OpenRead(target.Module.FullyQualifiedName));
        var version = core.PEHeaders.MetadataStartOffset +
                      core.GetMetadataReader().GetTableMetadataOffset(TableIndex.Assembly) + 4;
        Console.Error.WriteLine($"version\t{version}");
    }
    static void Row(string name, Converter<int,int> func, Type owner, string op) {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(values, func)));
        Site(typeof(Entry), name, owner, op);
    }
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        Console.Error.WriteLine(typeof(decimal).Assembly.Location);
        Site(typeof(Bridge), "Less", typeof(decimal), "op_LessThan");
        Site(typeof(Bridge), "Greater", typeof(decimal), "op_GreaterThan");
"""


def operands():
    zero, minus = decimal(0, 0, False), decimal(0, 28, True)
    high, low = decimal(LIMIT, 0, False), decimal(LIMIT, 0, True)
    right = decimal(1, 28, False)
    edges = [(zero, minus), (low, high), (right, minus), (high, high), (low, right)]
    groups = {"Edges": edges, "Reverse": [(b, a) for a, b in edges]}
    for label, x, (a, lo, hi), _ in matrix():
        if label != "Zeros":
            pairs = groups.setdefault(label, [])
            require(x == INPUTS[len(pairs)], "matrix input order")
            pairs.append((a, lo if "Neg" in label else hi))
    return {prefix + op + label: (op, pairs) for label, pairs in groups.items()
            for op in OPS for prefix in ("", "Foreign")}


def prepare(out, cases):
    bridge = build(out / "bridge", "CompareBridge", BRIDGE, PROJECT)
    lines = ["using System;", "using System.Reflection.Metadata;", "using System.Reflection.Metadata.Ecma335;",
             "using System.Reflection.PortableExecutable;", "public static class Entry {",
             "    public static Guid Marker(Guid value) => value;"]
    checks = []
    for name, (op, pairs) in cases.items():
        left, right = map(choose, zip(*pairs))
        if name.startswith("Foreign"):
            expr, owner, target = f"Bridge.{op}({left}, {right})", "Bridge", op
        else:
            expr, owner, target = f"({left}) {OPS[op][0]} ({right})", "decimal", f"op_{op}Than"
        lines.append(f"    public static int {name}(int x) => {expr} ? 1 : 0;")
        checks.append(f'        Row(nameof({name}), {name}, typeof({owner}), "{target}");')
    caller = build(out / "caller", "DecimalCompare", "\n".join([*lines, ORACLE, *checks, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT + reference("CompareBridge", "bridge"))
    require(digest(caller.with_name(bridge.name)) == digest(bridge), "oracle dependency drift")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            check=True, timeout=90, capture_output=True)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    core, *metadata = oracle.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "unexpected oracle CoreLib")
    sites = {k: fields for k, *fields in (line.split("\t") for line in metadata)}
    blob = sites.pop("blob")
    offsets = {key: int(sites.pop(key)[0]) for key in ("version", "guid", "System.Runtime", "CompareBridge")}
    rows = proof.rows(out / "oracle.tsv")
    require([r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(cases) == list(sites)[2:]
            and len(rows) == len(metadata)-7 == len(cases) == 120, "fixture inventory")
    for name, (op, _) in cases.items():
        if name.startswith("Foreign"):
            require(sites[name][3:] == [sites[op][0], "Bridge::" + op], name + " target")
            name = op
        require(sites[name][3:] == [OPS[op][1], f"System.Decimal::op_{op}Than"], name + " target")
    return caller, bridge, sites, {r[1]: list(map(int, r[2:])) for r in rows}, blob, offsets


def mutations(out, caller, core, blob, offsets):
    def change(label, source, offset, before, after):
        data = bytearray(source.read_bytes())
        require(data[offset:offset+len(before)] == before and len(before) == len(after), label + " drift")
        data[offset:offset+len(before)] = after
        target = out / (label + ".dll")
        target.write_bytes(data)
        return target

    # Alter the return and each parameter separately, with no change to the target name.
    offset, signature = int(blob[0]), bytes.fromhex(blob[1])
    width = (len(signature) - 3) // 2
    require(width in (2, 3) and signature[:4] == b"\0\2\2\x11" and signature[3:3+width] == signature[3+width:],
            "expected two Decimal TypeRef operands")
    guid = offsets["guid"]
    require(guid < 128 and guid != signature[4], "expected a distinct small Guid TypeRef")
    for name, slot, new in (("result", 2, 8), ("left", 3, 0x12), ("right", 3+width, 0x12)):
        updated = bytearray(signature)
        updated[slot] = new
        yield name, change(name, caller, offset+1, signature, updated), core
    # Preserve heap positions even if Guid's compressed coded index is shorter.
    # The remaining byte is a zero-length blob, outside the new signature.
    original = bytes([len(signature)]) + signature
    for name, slot in (("left-guid", 3), ("right-guid", 3+width)):
        updated = signature[:slot] + bytes([0x11, guid]) + signature[slot+width:]
        encoded = (bytes([len(updated)]) + updated).ljust(len(original), b"\0")
        yield name, change(name, caller, offset, original, encoded), core
    yield "version", change("version", caller, offsets["System.Runtime"], b"\x0a\0", b"\x0b\0"), core
    yield "bridge-version", change("bridge-version", caller, offsets["CompareBridge"], b"\1\0", b"\2\0"), core
    yield "wrong-core", caller, change("wrong-core", core, offsets["version"], b"\x0a\0", b"\x0b\0")


def check_wrong_core(hosts, out, facade, wrong, caller):
    # A modified ReadyToRun image loses the framework image loader path.
    # Rejection precedes invocation, so count neither rows nor comparison hits.
    results = []
    dispatch, managed = out / "wrong-core.dispatch.tsv", out / "wrong-core.managed.tsv"
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [dispatch, managed] if host == "bcl_audit_host" else []
        result = subprocess.run([hosts / (host + ".exe"), "--load", facade, "--load", wrong,
                                 caller, out / "oracle.tsv", *traces], capture_output=True, timeout=90)
        log = result.stdout + result.stderr
        (out / ("wrong-core." + host + ".log")).write_bytes(log)
        require(result.returncode == 1 and b"load failed status=3 handle=ffffffffffffffff" in log
                and b"MethodDef RVA inconsistent with method flags" in log, host + " wrong CoreLib result")
        results.append(log)
    require(results[0] == results[1] and not any(p.exists() and p.stat().st_size for p in (dispatch, managed)),
            "wrong CoreLib host mismatch or execution")


def metadata(out, caller, core):
    # Reuse the independent PE reader and path verifier from the Clamp evidence.
    project = "<OutputType>Exe</OutputType><ImplicitUsings>enable</ImplicitUsings>" + PROJECT
    source = ROOT / "tests/compat/bcl_audit/DecimalSites.cs"
    reader = build(out / "reader", "DecimalSites", source.read_text(encoding="utf-8"), project)
    raw = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", reader,
                                   caller, core, *sorted(proof.METHODS)], timeout=90)
    (out / "metadata.jsonl").write_bytes(raw)
    methods = {r["token"]: r for r in map(json.loads, raw.splitlines()) if r["kind"] == "core"}
    require(methods.keys() == proof.METHODS, "CoreLib method inventory")
    return {"core": methods}


def check_managed(cases, sites, client, library, events, meta, hits):
    frames = list(proof.parse_events(events))
    require(len(frames) == len(cases) * 5, "missing comparison frames")
    for frame, (name, x) in zip(frames, ((n, i) for n in cases for i in range(5))):
        op, pairs = cases[name]
        entry = "Entry::" + name
        source, site = client, sites[name]
        if name.startswith("Foreign"):
            require(isinstance(frame, proof.LinkedFrame) and frame.outcome == "return"
                    and frame.row == (entry, client, *site[:3], library, *site[3:])
                    and len(frame.children) == 1, name + " wrapper mismatch")
            frame, source, site = frame.children[0], library, sites[op]
        require(isinstance(frame, proof.LinkedFrame)
                and frame.row == (entry, source, *site[:3], CORE, *site[3:]),
                name + " wrong direct site or image")
        # comparison uses the two Math.Clamp offsets only to select the operator.
        expected = proof.comparison(0x12 if op == "Less" else 0x1D,
                                    *map(proof.number, pairs[x]), Counter())
        proof.inspect_node(meta, frame, expected, entry, f"{name}/{INPUTS[x]}", hits, root=True)


def verify(hosts, fx, out, phase, recovery):
    require(not out.is_relative_to(fx), "do not write to the runtime")
    facade, core = [fx / name for name in IMAGES]
    require(all(digest(fx / name) == sha for name, sha in IMAGES.items()), "runtime drift")
    out.mkdir(parents=True)
    proof.imports(ROOT)
    cases = operands()
    caller, bridge, sites, rows, blob, offsets = prepare(out, cases)
    meta = metadata(out, caller, core) if phase != "baseline" else None
    direct = {n: row for n, row in rows.items() if not n.startswith("Foreign")}
    foreign = {n: row for n, row in rows.items() if n.startswith("Foreign")}
    sample = {name: rows[name] for name in ("LessEdges", "GreaterEdges")}
    jobs = [("direct", [facade, core], caller, direct, "legacy" if phase == "baseline" else "managed"),
            ("foreign", [bridge, facade, core], caller, foreign, "reject" if phase == "baseline" else "managed"),
            ("absent", [], caller, sample, "reject" if phase == "removed" else "legacy")]
    if phase == "removed":
        jobs.extend([("no-core", [facade], caller, sample, "reject"),
                     ("no-facade", [core], caller, sample, "reject"),
                     ("duplicate", [facade, core, core], caller, sample, "reject"),
                     ("no-bridge", [facade, core], caller, foreign, "reject")])
        for label, client, library in mutations(out, caller, core, blob, offsets):
            if label == "wrong-core":
                check_wrong_core(hosts, out, facade, library, caller)
                continue
            if label == "bridge-version":
                selected = {"Foreign" + n: rows["Foreign" + n] for n in sample}
                jobs.append((label, [bridge, facade, library], client, selected, "reject"))
                continue
            selected = sample if label == "version" else {"LessEdges": rows["LessEdges"]}
            jobs.append((label, [facade, library], client, selected, "reject"))
        jobs.append(("restored", [core, facade], caller, sample, "managed"))
    files = [Path(__file__), caller, bridge, facade, core, hosts / "priority_plain.exe",
             hosts / "bcl_audit_host.exe", out / "oracle.tsv", out / "sites.tsv", *sorted(out.glob("*.dll"))]
    if recovery:
        files.append(recovery)
    hashes = {path: digest(path) for path in files}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    summary, records = [], []
    for label, images, client, selected, route in jobs:
        observed, trace, managed = invoke(hosts, out, label, images, client, selected)
        events = proof.rows(managed)
        for name, values in selected.items():
            require([observed[name, x] for x in INPUTS] == answers(name, values, route),
                    f"{label}/{name} unexpected ABI status or output")
            if route != "reject":
                entry = "Entry::" + name
                token, site, operand, target, owner = sites[name]
                call = [entry, site, "28", operand, entry, token]
                legacy = [entry, site, "100C7", OPS[cases[name][0]][2], entry, token]
                linked = [owner, site, "20000", target, entry, token]
                pairs = [r for r in trace if r[1] == site and r[4:] == [entry, token]]
                require(pairs == [call, legacy if route == "legacy" else linked] * 5, name + " dispatch")
        if route == "managed":
            require(not any(r[2] == "100C7" and r[3] in ("0000000D", "0000000F") for r in trace),
                    "unexpected legacy comparison")
            hits = Counter()
            check_managed({n: cases[n] for n in selected}, sites, hashes[client], hashes[bridge], events, meta, hits)
            records.extend((label, *k, n) for k, n in sorted(hits.items()))
        else:
            require(not events and (route != "reject" or not trace), label + " unexpected execution")
        summary.append((phase, label, route, len(selected) * 5, len(events)))
        print("PASS", *summary[-1], flush=True)
    table(out / "summary.tsv", "phase label route rows_per_host managed_events", summary)
    table(out / "verified-events.tsv", "group MethodDef target outcome count", records)
    if phase == "removed":
        require(recovery, "missing decimal_recovery executable")
        args = [arg for n in sample for arg in (n, *sites[n][:2], "".join(map(str, sample[n])))]
        result = subprocess.run([recovery, caller, facade, core, *args], capture_output=True, timeout=90)
        (out / "recovery.log").write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and b"PASS recovery" in result.stdout, "see recovery.log")
    require(all(digest(path) == sha for path, sha in hashes.items()), "inputs changed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--recovery", type=Path)
    parser.add_argument("--phase", choices=("baseline", "prefer", "removed"), default="removed")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.phase, args.recovery)
