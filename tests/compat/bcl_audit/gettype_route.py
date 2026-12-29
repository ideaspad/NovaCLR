"""TASK-036 / TASK-054: System.Type.GetType() instance 06000A84 & Object.GetType() receiver/array/handle expansion.

python -B tests/compat/bcl_audit/gettype_route.py --hosts HOSTS --runtime FX --out NEW [--source GetTypeRoute.cs] [--baseline BASELINE_HOSTS]
Verifies:
1. Optional baseline reproduction on pre-fix hosts (Probe.cs.in + GetTypeRoute.cs).
2. Historical Probe.cs.in (22 methods x 5 inputs = 110 rows):
   - loaded (System.Runtime + CoreLib): 22/22 pass, exact 06000A84 -> 060006EB -> 0600811B -> 060006FC -> 060005E0 IL audit trail on RuntimeId, exact 10072 dispatch on List & Object.GetType sites.
   - isolated (no framework): 21/22 pass (including List), RuntimeId cleanly refused with status 5 (unbound external method, no fabricated C++ shortcut).
3. Full GetTypeRoute.cs (34 methods x 5 inputs = 170 rows) against .NET 10.0.14 oracle on both priority_plain and bcl_audit_host:
   - Type.GetType() 06000A84 (call 0x28 & callvirt 0x6F), idempotence, RuntimeType metadata/hierarchy/relations, non-conflation with static Type.GetType(string), null callvirt NRE (0 enter events), GC survival.
   - Expanded Object.GetType() receivers & external type handles: all primitive/ref arrays incl. double[], decimal[], TimeSpan[], Range[], covariant/struct/matrix arrays, List<int>, StringBuilder, MemoryStream, boxed primitives/decimal/dates/Guid/nint/nuint (+ sizeof coexistence)/Nullable<T>/enum/struct, strings, derived classes/interfaces/exceptions, and ((object)typeof(T)).GetType().
4. Direct IL `call` (0x28) on null System.Type to 06000A84: enters 06000A84 -> 060006EB -> 0600811B service -> throws NullReferenceException and unwinds cleanly.
5. Refusals & recovery: missing CoreLib, missing System.Runtime forwarder, tampered CoreLib 06000A84 IL body, non-widened Object assignments (List<int>->object, double[]->object), unprojected local enum array (Flag[].GetType()), and same-host recovery after refused invocations.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = Path("F:/NovaCLR")
for candidate in (HERE, REPO / "tests/compat/bcl_audit"):
    if (candidate / "decimal_cases.py").is_file():
        sys.path.insert(0, str(candidate))
        break

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import require
from scalar_cases import framework

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
SENTINEL = -2147483648

DIRECT_NULL_EMITTER = r"""using System;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

public static class EmitDirectNullCall
{
    public static void Main(string[] args)
    {
        string outPath = args[0];
        var md = new MetadataBuilder();
        var il = new BlobBuilder();
        var ilStream = new MethodBodyStreamEncoder(il);

        md.AddModule(0, md.GetOrAddString("DirectNullCall.dll"), md.GetOrAddGuid(Guid.Parse("11111111-2222-3333-4444-555555555555")), default, default);
        md.AddAssembly(md.GetOrAddString("DirectNullCall"), new Version(1, 0, 0, 0), default, default, 0, AssemblyHashAlgorithm.Sha1);

        var sysRuntime = md.AddAssemblyReference(
            md.GetOrAddString("System.Runtime"), new Version(10, 0, 0, 0), default,
            md.GetOrAddBlob(Convert.FromHexString("B03F5F7F11D50A3A")), 0, default);

        var objRef = md.AddTypeReference(sysRuntime, md.GetOrAddString("System"), md.GetOrAddString("Object"));
        var typeRef = md.AddTypeReference(sysRuntime, md.GetOrAddString("System"), md.GetOrAddString("Type"));
        var nreRef = md.AddTypeReference(sysRuntime, md.GetOrAddString("System"), md.GetOrAddString("NullReferenceException"));

        // Instance System.Type::GetType() -> sig: 20 00 12 <TypeRef(Type)>
        var sigBuilder = new BlobBuilder();
        var sigEnc = new BlobEncoder(sigBuilder);
        sigEnc.MethodSignature(isInstanceMethod: true).Parameters(0,
            ret => ret.Type().Type(typeRef, isValueType: false),
            _ => { });
        var typeGetTypeRef = md.AddMemberReference(typeRef, md.GetOrAddString("GetType"), md.GetOrAddBlob(sigBuilder));

        // Static System.Type::op_Equality(Type, Type) -> bool
        var eqSig = new BlobBuilder();
        new BlobEncoder(eqSig).MethodSignature(isInstanceMethod: false).Parameters(2,
            ret => ret.Type().Boolean(),
            p => { p.AddParameter().Type().Type(typeRef, false); p.AddParameter().Type().Type(typeRef, false); });
        var typeEqRef = md.AddMemberReference(typeRef, md.GetOrAddString("op_Equality"), md.GetOrAddBlob(eqSig));

        // Static System.Type::GetTypeFromHandle(RuntimeTypeHandle) -> Type
        var rthRef = md.AddTypeReference(sysRuntime, md.GetOrAddString("System"), md.GetOrAddString("RuntimeTypeHandle"));
        var gtfhSig = new BlobBuilder();
        new BlobEncoder(gtfhSig).MethodSignature(isInstanceMethod: false).Parameters(1,
            ret => ret.Type().Type(typeRef, false),
            p => p.AddParameter().Type().Type(rthRef, true));
        var gtfhRef = md.AddMemberReference(typeRef, md.GetOrAddString("GetTypeFromHandle"), md.GetOrAddBlob(gtfhSig));

        // Method 1: public static int DirectCallNull(int x)
        //   .locals init (int32 V_0)
        //   .try { ldnull; call instance Type Type::GetType(); pop; ldc.i4.1; stloc.0; leave.s done; }
        //   catch NullReferenceException { pop; ldc.i4 -19; stloc.0; leave.s done; }
        //   done: ldloc.0; ret
        var locSig = new BlobBuilder();
        var locEnc = new BlobEncoder(locSig).LocalVariableSignature(1);
        locEnc.AddVariable().Type().Int32();
        var locToken = md.AddStandaloneSignature(md.GetOrAddBlob(locSig));

        var code1 = new BlobBuilder();
        var il1 = new InstructionEncoder(code1, new ControlFlowBuilder());
        var tryStart = il1.DefineLabel();
        var tryEnd = il1.DefineLabel();
        var catchStart = il1.DefineLabel();
        var catchEnd = il1.DefineLabel();
        var done = il1.DefineLabel();

        il1.MarkLabel(tryStart);
        il1.OpCode(ILOpCode.Ldnull);
        il1.Call(typeGetTypeRef); // DIRECT call (0x28), NOT callvirt!
        il1.OpCode(ILOpCode.Pop);
        il1.LoadConstantI4(1);
        il1.StoreLocal(0);
        il1.Branch(ILOpCode.Leave_s, done);
        il1.MarkLabel(tryEnd);

        il1.MarkLabel(catchStart);
        il1.OpCode(ILOpCode.Pop);
        il1.LoadConstantI4(-19);
        il1.StoreLocal(0);
        il1.Branch(ILOpCode.Leave_s, done);
        il1.MarkLabel(catchEnd);

        il1.MarkLabel(done);
        il1.LoadLocal(0);
        il1.OpCode(ILOpCode.Ret);

        il1.ControlFlowBuilder.AddCatchRegion(tryStart, tryEnd, catchStart, catchEnd, nreRef);
        int body1 = ilStream.AddMethodBody(il1, maxStack: 2, localVariablesSignature: locToken, attributes: MethodBodyAttributes.InitLocals);

        // Method 2: public static int DirectCallRecover(int x) -> (typeof(object).GetType() == typeof(object).GetType()) ? 1 : 0
        var code2 = new BlobBuilder();
        var il2 = new InstructionEncoder(code2);
        il2.OpCode(ILOpCode.Ldtoken); il2.Token(objRef);
        il2.Call(gtfhRef);
        il2.Call(typeGetTypeRef);
        il2.OpCode(ILOpCode.Ldtoken); il2.Token(objRef);
        il2.Call(gtfhRef);
        il2.Call(typeGetTypeRef);
        il2.Call(typeEqRef);
        il2.OpCode(ILOpCode.Ret);
        int body2 = ilStream.AddMethodBody(il2, maxStack: 2);

        var entrySig = new BlobBuilder();
        new BlobEncoder(entrySig).MethodSignature(isInstanceMethod: false).Parameters(1,
            ret => ret.Type().Int32(),
            p => p.AddParameter().Type().Int32());
        var entrySigBlob = md.GetOrAddBlob(entrySig);

        md.AddTypeDefinition(default, default, md.GetOrAddString("<Module>"), default, MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));
        md.AddTypeDefinition(TypeAttributes.Public | TypeAttributes.Abstract | TypeAttributes.Sealed | TypeAttributes.Class,
            default, md.GetOrAddString("Entry"), objRef, MetadataTokens.FieldDefinitionHandle(1), MetadataTokens.MethodDefinitionHandle(1));

        var m1 = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig,
            MethodImplAttributes.IL, md.GetOrAddString("DirectCallNull"), entrySigBlob, body1, MetadataTokens.ParameterHandle(1));
        md.AddParameter(ParameterAttributes.None, md.GetOrAddString("x"), 1);
        var m2 = md.AddMethodDefinition(MethodAttributes.Public | MethodAttributes.Static | MethodAttributes.HideBySig,
            MethodImplAttributes.IL, md.GetOrAddString("DirectCallRecover"), entrySigBlob, body2, MetadataTokens.ParameterHandle(2));
        md.AddParameter(ParameterAttributes.None, md.GetOrAddString("x"), 1);

        var peHeader = new PEHeaderBuilder(imageCharacteristics: Characteristics.ExecutableImage | Characteristics.Dll);
        var peBuilder = new ManagedPEBuilder(peHeader, new MetadataRootBuilder(md), il, deterministicIdProvider: _ => new BlobContentId(Guid.Parse("22222222-3333-4444-5555-666666666666"), 0x12345678));
        var peBlob = new BlobBuilder();
        peBuilder.Serialize(peBlob);
        using (var fs = File.Create(outPath)) peBlob.WriteContentTo(fs);

        // Execute the emitted DLL on .NET 10.0.14 itself to confirm reference behavior!
        var loaded = Assembly.LoadFrom(outPath);
        var t = loaded.GetType("Entry")!;
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (string name in new[] { "DirectCallNull", "DirectCallRecover" })
        {
            var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), t.GetMethod(name)!);
            Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(xs, fn)));
        }
    }
}
"""

REFUSE_SOURCE = r"""using System;
using System.Collections.Generic;
using System.Runtime.CompilerServices;

public enum RefFlag { A, B }

public static class Entry
{
    [MethodImpl(MethodImplOptions.NoInlining)]
    static int AcceptObj(object o) => o == null ? 0 : 1;

    public static int WidenedListToObject(int x) => AcceptObj(new List<int>());
    public static int WidenedDoubleArrToObject(int x) => AcceptObj(new double[1]);
    public static int WidenedTypeToObject(int x) => AcceptObj(typeof(int));
    public static int UnprojectedEnumArray(int x)
    {
        return new RefFlag[1].GetType() == new RefFlag[2].GetType() ? 1 : 0;
    }
    public static int RecoverTypeInst(int x) => typeof(int).GetType() == typeof(string).GetType() ? 1 : 0;
    public static int RecoverList(int x) => new List<int>().GetType() == typeof(List<int>) ? 1 : 0;
    public static int RecoverDoubleArr(int x) => new double[1].GetType() == typeof(double[]) ? 1 : 0;
}
"""


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def parse_managed(path: Path):
    rows = []
    if path.exists() and path.stat().st_size:
        for line in path.read_text(encoding="utf-8").splitlines():
            rows.append(line.split("\t"))
    return rows


def _method_body_offset(data: bytes, rid: int) -> int:
    """Resolve the exact file offset of MethodDef `rid` via PE + ECMA-335 #~ metadata."""
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt = pe + 24
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    magic = struct.unpack_from("<H", data, opt)[0]
    dd_off = opt + (112 if magic == 0x20B else 96)
    clr_rva, _ = struct.unpack_from("<II", data, dd_off + 14 * 8)
    secs = []
    for i in range(nsec):
        s = opt + opt_size + i * 40
        vsz, vrva, rsz, rptr = struct.unpack_from("<IIII", data, s + 8)
        secs.append((vrva, max(vsz, rsz), rptr))

    def rva2off(rva: int) -> int:
        for vrva, sz, rptr in secs:
            if vrva <= rva < vrva + sz:
                return rptr + (rva - vrva)
        raise ValueError(f"unmapped RVA 0x{rva:X}")

    clr_off = rva2off(clr_rva)
    md_rva, _ = struct.unpack_from("<II", data, clr_off + 8)
    md_off = rva2off(md_rva)
    ver_len = struct.unpack_from("<I", data, md_off + 12)[0]
    pos = md_off + 16 + ((ver_len + 3) & ~3) + 2
    nstreams = struct.unpack_from("<H", data, pos)[0]
    pos += 2
    t_off = None
    for _ in range(nstreams):
        s_off, _ = struct.unpack_from("<II", data, pos)
        pos += 8
        end = data.index(b"\x00", pos)
        name = data[pos:end].decode("ascii")
        pos = (end + 4) & ~3
        if name in ("#~", "#-"):
            t_off = md_off + s_off
    require(t_off is not None, "missing #~ metadata stream")
    heap_sizes = data[t_off + 6]
    s_sz = 4 if (heap_sizes & 1) else 2
    g_sz = 4 if (heap_sizes & 2) else 2
    b_sz = 4 if (heap_sizes & 4) else 2
    valid = struct.unpack_from("<Q", data, t_off + 8)[0]
    p = t_off + 24
    counts = {}
    for tid in range(64):
        if (valid >> tid) & 1:
            counts[tid] = struct.unpack_from("<I", data, p)[0]
            p += 4

    def idx(tid: int) -> int:
        return 4 if counts.get(tid, 0) >= 0x10000 else 2

    def coded(tids, bits: int) -> int:
        return 4 if max((counts.get(t, 0) for t in tids), default=0) >= (1 << (16 - bits)) else 2

    row_sizes = {
        0: 2 + s_sz + 3 * g_sz,                                        # Module
        1: coded((0, 0x1A, 0x23, 1), 2) + 2 * s_sz,                    # TypeRef
        2: 4 + 2 * s_sz + coded((2, 1, 0x1B), 2) + idx(4) + idx(6),    # TypeDef
        3: idx(4),                                                      # FieldPtr
        4: 2 + s_sz + b_sz,                                            # Field
        5: idx(6),                                                      # MethodPtr
        6: 4 + 2 + 2 + s_sz + b_sz + idx(8),                           # MethodDef
    }
    for tid in range(6):
        p += counts.get(tid, 0) * row_sizes[tid]
    require(1 <= rid <= counts.get(6, 0), f"MethodDef rid 0x{rid:X} out of range")
    m_rva = struct.unpack_from("<I", data, p + (rid - 1) * row_sizes[6])[0]
    require(m_rva != 0, f"MethodDef 0x{rid:X} has zero RVA")
    return rva2off(m_rva)


def tamper_corelib_06000a84(core_src: Path, dst: Path) -> Path:
    """Copy CoreLib and mutate 06000A84 exact IL body (02 28 EB 06 00 06 2A -> 00 28 EB 06 00 06 2A)."""
    data = bytearray(core_src.read_bytes())
    off = _method_body_offset(data, 0x0A84)
    expected = bytes([0x1E]) + bytes.fromhex("0228EB0600062A")
    require(data[off:off + len(expected)] == expected,
            f"unexpected 06000A84 IL body at 0x{off:X}: {data[off:off+len(expected)].hex()}")
    # Replace ldarg.0 (0x02) with nop (0x00) to break IL verification / dispatch contract!
    data[off + 1] = 0x00
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(data)
    return dst


def verify_probe(hosts: Path, out: Path, images, baseline: Path | None):
    p_dir = out / "probe"
    p_dir.mkdir(parents=True)
    (p_dir / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    src = (REPO / "tests/compat/bcl_audit/gettype/Probe.cs.in").read_text(encoding="utf-8-sig")
    caller = build(
        p_dir / "caller",
        "Probe",
        src,
        "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
        "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget>"
        "<UseSharedCompilation>false</UseSharedCompilation>"
        "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>",
    )
    # Run oracle on .NET 10.0.14 (Probe.Main verifies CoreLib 060006EB; pass any priority arg only for Main or run Entry directly)
    # Use a tiny runner or read expected values via reflection
    runner_src = """using System; using System.Reflection;
public static class R { public static void Main(string[] a) {
    var asm = Assembly.LoadFrom(a[0]); var t = asm.GetType("Entry")!;
    int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
    foreach (var m in t.GetMethods(BindingFlags.Public | BindingFlags.Static)) {
        if (m.Name == "Main") continue;
        var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), m);
        Console.WriteLine("Entry\\t" + m.Name + "\\t" + string.Join("\\t", Array.ConvertAll(xs, fn)));
    }
}}"""
    runner = build(p_dir / "runner", "Runner", runner_src, "<OutputType>Exe</OutputType><LangVersion>14</LangVersion><UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>")
    oracle_text = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", str(runner), str(caller)], text=True, cwd=p_dir)
    (p_dir / "oracle.tsv").write_text(oracle_text, encoding="utf-8")
    values = {r[1]: list(map(int, r[2:])) for r in (line.split("\t") for line in oracle_text.splitlines())}
    require(len(values) == 22, f"expected 22 Probe entries, got {len(values)}")

    if baseline is not None:
        base_obs, _, _ = invoke(baseline, p_dir, "baseline_loaded", images, caller, values)
        require([base_obs["List", x] for x in INPUTS] == [(SENTINEL, 3)] * 5, "baseline Probe.List must fail status 3")
        require([base_obs["RuntimeId", x] for x in INPUTS] == [(SENTINEL, 5)] * 5, "baseline Probe.RuntimeId must fail status 5")
        base_log = (p_dir / "baseline_loaded.priority_plain.log").read_text(encoding="utf-8")
        require("IL_0005: operand type mismatch [Probe.dll!Entry.List]" in base_log, "baseline List diagnostic")
        require("IL_000A: unbound external method [Probe.dll!Entry.RuntimeId]" in base_log, "baseline RuntimeId diagnostic")
        print("PASS baseline Probe.cs.in reproduced: List(status 3 IL_0005) & RuntimeId(status 5 IL_000A)", flush=True)

    # Fixed hosts: loaded mode -> ALL 22/22 pass!
    loaded_obs, loaded_events, loaded_managed = invoke(hosts, p_dir, "loaded", images, caller, values)
    for name, ans in values.items():
        require([loaded_obs[name, x] for x in INPUTS] == [(v, 0) for v in ans], f"Probe loaded {name}")
    rows = parse_managed(loaded_managed)
    runtime_id_rows = [r for r in rows if r[0] == "Entry::RuntimeId"]
    other_rows = [r for r in rows if r[0] != "Entry::RuntimeId"]
    require(not other_rows, f"unexpected managed IL rows outside RuntimeId: {other_rows[:3]}")
    # RuntimeId has 2 call sites (IL_000A, IL_0019) x 5 inputs = 10 calls to 06000A84!
    ev_counts = Counter((r[6], r[7], r[8]) for r in runtime_id_rows)
    require(ev_counts[("06000A84", "System.Type::GetType", "enter")] == 10, f"06000A84 enter: {ev_counts}")
    require(ev_counts[("06000A84", "System.Type::GetType", "return")] == 10, f"06000A84 return: {ev_counts}")
    require(ev_counts[("060006EB", "System.Object::GetType", "enter")] == 10, f"060006EB enter: {ev_counts}")
    require(ev_counts[("060006EB", "System.Object::GetType", "return")] == 10, f"060006EB return: {ev_counts}")
    require(ev_counts[("0600811B", "System.Runtime.CompilerServices.RuntimeHelpers::GetMethodTable", "service")] == 10, f"0600811B service: {ev_counts}")
    require(ev_counts[("060006FC", "System.RuntimeTypeHandle::GetRuntimeType", "enter")] == 10, f"060006FC enter: {ev_counts}")
    require(ev_counts[("060005E0", "System.GC::KeepAlive", "enter")] == 10, f"060005E0 enter: {ev_counts}")
    # Verify List dispatched ObjectGetType (10072) 10 times (2 sites x 5 inputs)
    list_dispatches = [e for e in loaded_events if e[0] == "Entry::List" and e[2] == "10072"]
    require(len(list_dispatches) == 10, f"expected 10 List ObjectGetType dispatches, got {len(list_dispatches)}")

    # Fixed hosts: isolated mode -> 21/22 pass (including List!), RuntimeId cleanly refused status 5!
    iso_obs, iso_events, iso_managed = invoke(hosts, p_dir, "isolated", [], caller, values)
    require(iso_managed.stat().st_size == 0, "isolated Probe must emit zero managed IL events")
    for name, ans in values.items():
        if name == "RuntimeId":
            require([iso_obs[name, x] for x in INPUTS] == [(SENTINEL, 5)] * 5, "isolated RuntimeId refusal")
        else:
            require([iso_obs[name, x] for x in INPUTS] == [(v, 0) for v in ans], f"Probe isolated {name}")
    iso_log = (p_dir / "isolated.priority_plain.log").read_text(encoding="utf-8")
    require(iso_log.count("IL_000A: unbound external method [Probe.dll!Entry.RuntimeId]") == 5, "isolated RuntimeId diagnostic")
    print("PASS Probe.cs.in: loaded=22/22 (110/110, 10x 06000A84 IL), isolated=21/22 + RuntimeId clean refusal", flush=True)


def verify_route_corpus(hosts: Path, out: Path, source_path: Path, images, baseline: Path | None):
    c_dir = out / "route"
    c_dir.mkdir(parents=True)
    (c_dir / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    src = source_path.read_text(encoding="utf-8-sig")
    caller = build(
        c_dir / "caller",
        "GetTypeRoute",
        src,
        "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
        "<AllowUnsafeBlocks>true</AllowUnsafeBlocks>"
        "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget>"
        "<UseSharedCompilation>false</UseSharedCompilation>"
        "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>",
    )
    oracle = subprocess.run(
        ["dotnet", "exec", "--fx-version", "10.0.14", str(caller), str(images[1])],
        cwd=c_dir, capture_output=True, text=True, timeout=90, check=True,
    )
    (c_dir / "oracle.tsv").write_text(oracle.stdout, encoding="utf-8")
    (c_dir / "sites.tsv").write_text(oracle.stderr, encoding="utf-8")
    values = {r[1]: list(map(int, r[2:])) for r in (line.split("\t") for line in oracle.stdout.splitlines())}
    sites = [line.split("\t") for line in oracle.stderr.splitlines()]
    require(len(values) >= 32, f"expected >=32 GetTypeRoute entries, got {len(values)}")

    # Check oracle verified both 0x28 and 0x6F sites for 06000A84, plus 060006EB and static 06000A7D!
    ops_a84 = {s[2] for s in sites if s[4] == "06000A84"}
    require(ops_a84 == {"28", "6F"}, f"expected both 28 and 6F call sites for 06000A84, got {ops_a84}")
    require(any(s[4] == "06000A7D" for s in sites), "expected static Type.GetType(string) 06000A7D site")
    require(any(s[4] == "060006EB" for s in sites), "expected Object.GetType() 060006EB site")

    if baseline is not None:
        base_obs, _, _ = invoke(baseline, c_dir, "baseline_loaded", images, caller, values)
        failed = sorted(n for n, ans in values.items() if [base_obs[n, x] for x in INPUTS] != [(v, 0) for v in ans])
        require({"TypeInstEq", "TypeInstCallvirt", "ArrDoubleDetails", "ArrDecimalDetails", "ListIntDetails",
                 "BoxDecimalAndDates", "BoxNativeIntsAndSizeof", "BuilderDetails"} <= set(failed),
                f"unexpected baseline failures: {failed}")
        print(f"PASS baseline GetTypeRoute reproduced {len(failed)}/{len(values)} failing methods", flush=True)

    # Fixed hosts: loaded mode -> ALL methods pass on BOTH priority_plain & bcl_audit_host!
    obs, events, managed = invoke(hosts, c_dir, "loaded", images, caller, values)
    for name, ans in values.items():
        got = [obs[name, x] for x in INPUTS]
        want = [(v, 0) for v in ans]
        require(got == want, f"GetTypeRoute loaded mismatch in {name}: got={got} want={want}")

    rows = parse_managed(managed)
    a84_enter = Counter(r[0] for r in rows if r[6] == "06000A84" and r[8] == "enter")
    a84_ret = Counter(r[0] for r in rows if r[6] == "06000A84" and r[8] == "return")
    require(a84_enter == a84_ret and len(a84_enter) >= 15, f"06000A84 enter/return mismatch: {a84_enter}")
    # TypeInstNullCallvirt throws NRE at callvirt before entering 06000A84!
    require(a84_enter["Entry::TypeInstNullCallvirt"] == 0, "null callvirt must not enter 06000A84")
    # TypeInstNullThenRecover: null callvirt does not enter, then ok.GetType() + typeof(object).GetType() enter 2x5=10 times!
    require(a84_enter["Entry::TypeInstNullThenRecover"] == 10, f"recover enters: {a84_enter['Entry::TypeInstNullThenRecover']}")
    # TypeInstAndStaticCoexist: found.GetType() + typeof(int).GetType() enter 2x5=10 times, static Type.GetType(string) does NOT enter 06000A84!
    require(a84_enter["Entry::TypeInstAndStaticCoexist"] == 10, f"coexist enters: {a84_enter['Entry::TypeInstAndStaticCoexist']}")
    # Every 06000A84 enter must pair with 060006EB enter + 0600811B service + 060006FC enter + 060005E0 enter!
    total_a84 = sum(a84_enter.values())
    by_callee = Counter((r[6], r[8]) for r in rows)
    require(by_callee[("06000A84", "enter")] == total_a84, "06000A84 enter total")
    require(by_callee[("060006EB", "enter")] >= total_a84, "060006EB enter total")
    require(by_callee[("0600811B", "service")] >= total_a84, "0600811B service total")
    require(by_callee[("060006FC", "enter")] >= total_a84, "060006FC enter total")
    require(by_callee[("060005E0", "enter")] >= total_a84, "060005E0 enter total")

    # Isolated mode: all 19 non-CoreLib Object.GetType() entries pass; all 16 Type.GetType() 06000A84 entries
    # refuse with status 5 (unbound external method), plus TypeObjAlone & StreamDerived require registered CoreLib!
    iso_obs, _, iso_managed = invoke(hosts, c_dir, "isolated", [], caller, values)
    require(iso_managed.stat().st_size == 0, "isolated GetTypeRoute must emit zero managed IL events")
    iso_log = (c_dir / "isolated.priority_plain.log").read_text(encoding="utf-8")
    for name, ans in values.items():
        got = [iso_obs[name, x] for x in INPUTS]
        if (name.startswith("TypeInst") and name != "TypeInstNullObject"):
            require(got == [(SENTINEL, 5)] * 5, f"isolated {name} must refuse status 5, got {got}")
            require(iso_log.count(f"unbound external method [GetTypeRoute.dll!Entry.{name}]") == 5,
                    f"isolated {name} unbound external method diagnostic")
        elif name in ("TypeObjAlone", "StreamDerived"):
            require(got == [(SENTINEL, 5)] * 5, f"isolated {name} must refuse status 5, got {got}")
            require(iso_log.count(f"requires registered CoreLib [GetTypeRoute.dll!Entry.{name}]") == 5,
                    f"isolated {name} CoreLib diagnostic")
        else:
            require(got == [(v, 0) for v in ans], f"isolated {name} should pass: got={got} want={ans}")

    # Missing System.Runtime forwarder (CoreLib alone without System.Runtime.dll) -> TypeInstEq refuses cleanly!
    only_core = {"TypeInstEq": values["TypeInstEq"], "ArrDoubleDetails": values["ArrDoubleDetails"]}
    mc_obs, _, _ = invoke(hosts, c_dir, "missing_facade", [images[1]], caller, only_core)
    require(all(v == SENTINEL and st in (4, 5) for v, st in [mc_obs["TypeInstEq", x] for x in INPUTS]),
            "missing System.Runtime must refuse TypeInstEq")
    require([mc_obs["ArrDoubleDetails", x] for x in INPUTS] == [(v, 0) for v in values["ArrDoubleDetails"]],
            "ArrDoubleDetails must recover after missing_facade refusal")

    # Tampered CoreLib (06000A84 IL body mutated) -> TypeInstEq refuses cleanly, 0 enter events!
    tampered = tamper_corelib_06000a84(images[1], c_dir / "tampered/System.Private.CoreLib.dll")
    tamper_pair = {"TypeInstEq": values["TypeInstEq"], "ArrAllPrimitives": values["ArrAllPrimitives"]}
    t_obs, _, t_managed = invoke(hosts, c_dir, "tampered", [images[0], tampered], caller, tamper_pair)
    require([t_obs["TypeInstEq", x] for x in INPUTS] == [(SENTINEL, 5)] * 5,
            f"tampered CoreLib must refuse TypeInstEq status 5, got {[t_obs['TypeInstEq', x] for x in INPUTS]}")
    require(t_managed.stat().st_size == 0, "tampered CoreLib must emit zero managed IL events")
    require([t_obs["ArrAllPrimitives", x] for x in INPUTS] == [(v, 0) for v in values["ArrAllPrimitives"]],
            "ArrAllPrimitives must recover after tampered CoreLib refusal")

    print(f"PASS GetTypeRoute.cs: loaded={len(values)}/{len(values)} ({len(values)*5} rows, {total_a84}x 06000A84 IL), "
          f"isolated/missing-facade/tampered refusals & recovery verified", flush=True)


def verify_direct_call_null(hosts: Path, out: Path, images):
    d_dir = out / "direct_null"
    d_dir.mkdir(parents=True)
    (d_dir / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    emitter = build(
        d_dir / "emitter",
        "EmitDirectNullCall",
        DIRECT_NULL_EMITTER,
        "<OutputType>Exe</OutputType><LangVersion>14</LangVersion><UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>",
    )
    emitted_dll = d_dir / "DirectNullCall.dll"
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", str(emitter), str(emitted_dll)], text=True, cwd=d_dir)
    values = {r[1]: list(map(int, r[2:])) for r in (line.split("\t") for line in oracle.splitlines())}
    require(values == {"DirectCallNull": [-19] * 5, "DirectCallRecover": [1] * 5}, f"unexpected direct null oracle: {values}")

    obs, _, managed = invoke(hosts, d_dir, "loaded", images, emitted_dll, values)
    for name, ans in values.items():
        require([obs[name, x] for x in INPUTS] == [(v, 0) for v in ans], f"DirectNull {name}")
    rows = parse_managed(managed)
    null_rows = [r for r in rows if r[0] == "Entry::DirectCallNull"]
    ev = Counter((r[6], r[8]) for r in null_rows)
    # Direct IL call (0x28) on null enters 06000A84 -> enters 060006EB -> calls 0600811B service -> unwinds 060006EB & 06000A84!
    require(ev[("06000A84", "enter")] == 5 and ev[("06000A84", "unwind")] == 5, f"direct null 06000A84 unwind: {ev}")
    require(ev[("060006EB", "enter")] == 5 and ev[("060006EB", "unwind")] == 5, f"direct null 060006EB unwind: {ev}")
    require(ev[("0600811B", "service")] == 5, f"direct null 0600811B service: {ev}")
    rec_rows = [r for r in rows if r[0] == "Entry::DirectCallRecover"]
    rec_ev = Counter((r[6], r[8]) for r in rec_rows)
    require(rec_ev[("06000A84", "enter")] == 10 and rec_ev[("06000A84", "return")] == 10, f"direct recover: {rec_ev}")
    print("PASS direct IL call (0x28) on null Type -> 06000A84 -> 060006EB -> 0600811B NRE unwind + recovery", flush=True)


def verify_refusals_and_recovery(hosts: Path, out: Path, images):
    r_dir = out / "refuse"
    r_dir.mkdir(parents=True)
    (r_dir / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="utf-8")
    caller = build(
        r_dir / "caller",
        "Refuse",
        REFUSE_SOURCE,
        "<LangVersion>14</LangVersion><Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget>"
        "<UseSharedCompilation>false</UseSharedCompilation></PropertyGroup>",
    )
    values = {
        "WidenedListToObject": [1] * 5,
        "WidenedDoubleArrToObject": [1] * 5,
        "WidenedTypeToObject": [1] * 5,
        "UnprojectedEnumArray": [1] * 5,
        "RecoverTypeInst": [1] * 5,
        "RecoverList": [1] * 5,
        "RecoverDoubleArr": [1] * 5,
    }
    obs, _, _ = invoke(hosts, r_dir, "loaded", images, caller, values)
    for bad in ("WidenedListToObject", "WidenedDoubleArrToObject", "WidenedTypeToObject", "UnprojectedEnumArray"):
        require([obs[bad, x] for x in INPUTS] == [(SENTINEL, 3)] * 5, f"{bad} must be refused status 3: {[obs[bad, x] for x in INPUTS]}")
    for good in ("RecoverTypeInst", "RecoverList", "RecoverDoubleArr"):
        require([obs[good, x] for x in INPUTS] == [(1, 0)] * 5, f"{good} must recover status 0")
    print("PASS non-widened Object refusals + unprojected Flag[] refusal + same-host recovery", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--source", type=Path, default=None)
    parser.add_argument("--baseline", type=Path, default=None)
    opt = parser.parse_args()

    out = opt.out.resolve()
    require(not out.exists(), f"output directory must not already exist: {out}")
    out.mkdir(parents=True)
    os.environ.setdefault("DOTNET_CLI_HOME", str(out / "dotnet_home"))
    os.environ.setdefault("NUGET_PACKAGES", str(out / "nuget"))

    source_path = opt.source
    if source_path is None:
        for candidate in (HERE / "gettype/GetTypeRoute.cs", HERE.parents[2] / "cases/GetTypeRoute.cs"):
            if candidate.is_file():
                source_path = candidate
                break
    require(source_path is not None and source_path.is_file(), "missing GetTypeRoute.cs source")

    images = framework(opt.runtime.resolve())
    require(sha256(images[0]) == FACADE_SHA and sha256(images[1]) == CORE_SHA, "framework image drift")
    hosts = opt.hosts.resolve()
    baseline = opt.baseline.resolve() if opt.baseline else None

    verify_probe(hosts, out, images, baseline)
    verify_route_corpus(hosts, out, source_path.resolve(), images, baseline)
    verify_direct_call_null(hosts, out, images)
    verify_refusals_and_recovery(hosts, out, images)
    print("ALL GETTYPE ROUTE CHECKS PASSED", flush=True)


if __name__ == "__main__":
    main()
