"""Verify Dictionary<Int32,Int32> original .NET 10.0.14 CoreLib IL execution (TASK-039/054).

Covers:
- Constructors (.ctor(), .ctor(int), .ctor(IEqualityComparer), .ctor(int, IEqualityComparer))
- Add, TryAdd, set_Item, get_Item, TryGetValue, ContainsKey, ContainsValue
- Remove(key), Remove(key, out value), Clear, Count, Capacity, Comparer
- EnsureCapacity, TrimExcess(), TrimExcess(int), CopyEntries
- HashHelpers (GetPrime, get_Primes FieldRVA, IsPrime+Math.Sqrt, ExpandPrime, GetFastModMultiplier, FastMod)
- Bucket collision chains, LIFO free-list reuse, automatic Resize, Array.Copy & Array.Clear IL
- Duplicate-key ArgumentException, missing-key KeyNotFoundException, negative-capacity ArgumentOutOfRangeException
- ICollection<KeyValuePair<int,int>> managed Add/Remove/Contains/Count
- GC.Collect() roots and stress
- Dual-host parity (priority_plain + bcl_audit_host), forward & reverse load order
- Bare-load standalone preservation (without CoreLib)
- Tampered CoreLib refusal (8 distinct tamper sites, 0 executed events) + unsupported comparer + quota refusal
"""
import argparse
from collections import Counter
import hashlib
import shutil
import struct
import subprocess
import sys
from pathlib import Path

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RUNTIME_FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)

MAIN_METHODS = (
    "ConstructorsAndCapacity",
    "LargePrimeTable",
    "AddTryAddOverwrite",
    "CollisionChainsAndRemove",
    "FreeListLifoAndResize",
    "ClearAndReuse",
    "TrimAndContainsValue",
    "DuplicateKeyException",
    "NegativeCapacityExceptions",
    "MissingKeyAndNullRecovery",
    "PairCollectionManaged",
    "GcRootsAndStress",
)

BARE_METHODS = (
    "ConstructorsAndCapacity",
    "LargePrimeTable",
    "AddTryAddOverwrite",
    "CollisionChainsAndRemove",
    "FreeListLifoAndResize",
    "ClearAndReuse",
    "TrimAndContainsValue",
)

PROBES_CS = r"""
using System;
using System.Collections.Generic;

public static class Probes {
    private sealed class CustomComparer : IEqualityComparer<int> {
        public bool Equals(int a, int b) => a == b;
        public int GetHashCode(int a) => a;
    }

    public static int BeyondPrimeTable(int x) {
        // Capacity > max Primes table entry (7199369): exercises HashHelpers.IsPrime + Math.Sqrt
        // before cleanly hitting the VM dictionary element budget (status 7).
        var map = new Dictionary<int, int>(7199370);
        return map.Capacity + x;
    }

    public static int CustomComparerRefusal(int x) {
        var map = new Dictionary<int, int>(3, new CustomComparer());
        return map.Count + x;
    }

    public static int UncaughtDuplicate(int x) {
        var map = new Dictionary<int, int>();
        map.Add(x, 1);
        map.Add(x, 2);
        return 0;
    }

    public static int UncaughtNegCapacity(int x) {
        var map = new Dictionary<int, int>(-1);
        return map.Count + x;
    }

    public static int UncaughtMissingKey(int x) {
        var map = new Dictionary<int, int>();
        return map[x];
    }

    public static int HealthyCheck(int x) {
        var map = new Dictionary<int, int>(7);
        map.Add(x, x ^ 0x5A);
        map.Add(~x, 17);
        map.Remove(x, out int removed);
        map.TryAdd(x, removed ^ 3);
        return unchecked(map[x] + map[~x] + map.Count + map.Capacity);
    }

    public static void Main() {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Probes\tHealthyCheck\t" + string.Join("\t", Array.ConvertAll(inputs, HealthyCheck)));
    }
}
"""

HARNESS_CS = r"""
using System;
using System.Reflection;

public static class Harness {
    public static void Main() {
        if (Environment.Version.ToString() != "10.0.14" || IntPtr.Size != 8)
            throw new InvalidOperationException("Expected .NET 10.0.14 x64");
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var t = typeof(DictionaryMutationCases);
        foreach (var m in t.GetMethods(BindingFlags.Public | BindingFlags.Static | BindingFlags.DeclaredOnly)) {
            if (m.ReturnType != typeof(int)) continue;
            var ps = m.GetParameters();
            if (ps.Length != 1 || ps[0].ParameterType != typeof(int)) continue;
            var fn = (Converter<int, int>)Delegate.CreateDelegate(typeof(Converter<int, int>), m);
            Console.WriteLine($"{t.Name}\t{m.Name}\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
        }
    }
}
"""

def require(cond, msg):
    if not cond:
        raise AssertionError(msg)

def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def build_project(out_dir, name, files):
    d = out_dir / name
    d.mkdir(parents=True, exist_ok=True)
    for fname, content in files.items():
        (d / fname).write_text(content, encoding="utf-8")
    (d / f"{name}.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <Optimize>true</Optimize>
    <OutputPath>bin/Release/</OutputPath>
    <AppendTargetFrameworkToOutputPath>false</AppendTargetFrameworkToOutputPath>
    <AppendRuntimeIdentifierToOutputPath>false</AppendRuntimeIdentifierToOutputPath>
    <Deterministic>true</Deterministic>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    subprocess.run(["dotnet", "build", str(d / f"{name}.csproj"), "-c", "Release", "-nologo", "-v", "q"], check=True)
    return d / "bin/Release" / f"{name}.dll"

def rva_to_file_offset(pe_bytes, rva):
    e_lfanew = struct.unpack_from("<I", pe_bytes, 0x3C)[0]
    num_sections = struct.unpack_from("<H", pe_bytes, e_lfanew + 6)[0]
    opt_size = struct.unpack_from("<H", pe_bytes, e_lfanew + 20)[0]
    sec_off = e_lfanew + 24 + opt_size
    for i in range(num_sections):
        off = sec_off + i * 40
        vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", pe_bytes, off + 8)
        span = max(vsize, rsize)
        if vaddr <= rva < vaddr + span:
            return rptr + (rva - vaddr)
    raise ValueError(f"RVA 0x{rva:X} not mapped")

def tamper_corelib_il(src_corelib, dst_corelib, method_rva):
    data = bytearray(src_corelib.read_bytes())
    off = rva_to_file_offset(data, method_rva)
    header = data[off]
    # Tiny header (flags & 3 == 2): code size in top 6 bits; Fat header (flags & 3 == 3): 4-byte code size at off+4
    if (header & 3) == 2:
        il_start, il_size = off + 1, header >> 2
    else:
        il_start, il_size = off + 12, struct.unpack_from("<I", data, off + 4)[0]
    # Replace the terminating ret (0x2A) with nop (0x00): valid IL decode, rejected by MutationBinder (status=5)
    pos = il_start + il_size - 1
    data[pos] = 0x00 if data[pos] != 0x00 else 0x01
    dst_corelib.write_bytes(data)

def check_managed_balance(managed_path):
    counts = Counter()
    for line in managed_path.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        require(len(cols) >= 9, f"malformed managed line: {line}")
        counts[(cols[7], cols[8])] += 1
    targets = sorted({t for t, _ in counts})
    for t in targets:
        enters = counts[(t, "enter")]
        returns = counts[(t, "return")]
        unwinds = counts[(t, "unwind")]
        if enters or returns or unwinds:
            require(enters == returns + unwinds,
                    f"imbalanced trace for {t}: enter={enters} return={returns} unwind={unwinds}")
    return counts

def verify(hosts, runtime, cases_cs, out):
    out.mkdir(parents=True, exist_ok=True)
    core_path = runtime / "System.Private.CoreLib.dll"
    facade_path = runtime / "System.Runtime.dll"
    require(sha256(core_path) == CORE, "CoreLib SHA-256 mismatch")
    require(sha256(facade_path) == RUNTIME_FACADE, "System.Runtime SHA-256 mismatch")

    main_dll = build_project(out, "DictMutCases", {
        "DictionaryMutationCases.cs": cases_cs.read_text(encoding="utf-8"),
        "Harness.cs": HARNESS_CS,
    })
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(main_dll)],
                            capture_output=True, text=True, check=True)
    require(sha256(Path(oracle.stderr.strip())) == CORE, "oracle CoreLib mismatch")
    oracle_lines = {l.split("\t")[1]: l for l in oracle.stdout.splitlines() if l.strip()}
    require(set(oracle_lines) == set(MAIN_METHODS), f"oracle methods mismatch: {set(oracle_lines)}")
    full_tsv = out / "main.tsv"
    full_tsv.write_text("\n".join(oracle_lines[m] for m in MAIN_METHODS) + "\n", encoding="ascii")

    # 1. Dual-host + forward/reverse assembly load order parity
    audit_bytes = {}
    for order_name, loads in (
        ("forward", [facade_path, core_path]),
        ("reverse", [core_path, facade_path]),
    ):
        load_args = []
        for p in loads:
            load_args.extend(["--load", str(p)])
        plain = subprocess.run([str(hosts / "priority_plain.exe"), *load_args, str(main_dll), str(full_tsv)],
                               capture_output=True, text=True)
        require(plain.returncode == 0, f"priority_plain {order_name} failed:\n{plain.stdout}\n{plain.stderr}")
        disp = out / f"{order_name}.dispatch.tsv"
        mgd = out / f"{order_name}.managed.tsv"
        audit = subprocess.run([str(hosts / "bcl_audit_host.exe"), *load_args, str(main_dll), str(full_tsv),
                                str(disp), str(mgd)], capture_output=True, text=True)
        require(audit.returncode == 0, f"bcl_audit_host {order_name} failed:\n{audit.stdout}\n{audit.stderr}")
        require(plain.stdout == audit.stdout, f"plain vs audit stdout mismatch ({order_name})")
        audit_bytes[order_name] = (disp.read_bytes(), mgd.read_bytes())

    require(audit_bytes["forward"] == audit_bytes["reverse"], "forward vs reverse audit trace mismatch!")
    print("[PASS] 1. Dual-host (priority_plain + bcl_audit_host) & forward/reverse parity: 12 methods / 60 rows")

    # 2. Verify zero legacy 10085 fallback and full CoreLib IL execution coverage
    disp_lines = (out / "forward.dispatch.tsv").read_text(encoding="utf-8").splitlines()
    legacy_intmap = [l for l in disp_lines if "\t10085\t" in l]
    require(not legacy_intmap, f"Found unexpected legacy 10085 IntMap fallback:\n" + "\n".join(legacy_intmap[:10]))

    counts = check_managed_balance(out / "forward.managed.tsv")
    required_enters = [
        "System.Collections.Generic.Dictionary`2::.ctor",
        "System.Collections.Generic.Dictionary`2::get_Count",
        "System.Collections.Generic.Dictionary`2::get_Capacity",
        "System.Collections.Generic.Dictionary`2::get_Comparer",
        "System.Collections.Generic.Dictionary`2::Add",
        "System.Collections.Generic.Dictionary`2::set_Item",
        "System.Collections.Generic.Dictionary`2::TryAdd",
        "System.Collections.Generic.Dictionary`2::TryInsert",
        "System.Collections.Generic.Dictionary`2::Initialize",
        "System.Collections.Generic.Dictionary`2::Resize",
        "System.Collections.Generic.Dictionary`2::Remove",
        "System.Collections.Generic.Dictionary`2::Clear",
        "System.Collections.Generic.Dictionary`2::EnsureCapacity",
        "System.Collections.Generic.Dictionary`2::TrimExcess",
        "System.Collections.Generic.Dictionary`2::CopyEntries",
        "System.Collections.Generic.Dictionary`2::ContainsValue",
        "System.Collections.Generic.Dictionary`2::FindValue",
        "System.Collections.Generic.Dictionary`2::GetBucket",
        "System.Collections.Generic.Dictionary`2::get_Item",
        "System.Collections.Generic.Dictionary`2::ContainsKey",
        "System.Collections.Generic.Dictionary`2::GetEnumerator",
        "System.Collections.HashHelpers::GetPrime",
        "System.Collections.HashHelpers::get_Primes",
        "System.Collections.HashHelpers::ExpandPrime",
        "System.Collections.HashHelpers::GetFastModMultiplier",
        "System.Collections.HashHelpers::FastMod",
        "System.ReadOnlySpan`1::get_Length",
        "System.ReadOnlySpan`1::get_Item",
        "System.Array::Clear",
        "System.Array::Copy",
        "System.Array::get_NativeLength",
        "System.Runtime.InteropServices.MemoryMarshal::GetArrayDataReference",
        "System.Runtime.CompilerServices.MethodTable::AreSameType",
        "System.Runtime.CompilerServices.MethodTable::get_IsSzArray",
        "System.Runtime.CompilerServices.MethodTable::get_ContainsGCPointers",
        "System.Type::op_Equality",
        "System.ThrowHelper::ThrowArgumentOutOfRangeException",
        "System.ThrowHelper::GetArgumentName",
        "System.ThrowHelper::ThrowAddingDuplicateWithKeyArgumentException",
        "System.ThrowHelper::GetAddingDuplicateWithKeyArgumentException",
        "System.ThrowHelper::ThrowKeyNotFoundException",
        "System.SR::get_Argument_AddingDuplicateWithKey",
        "System.SR::get_Arg_KeyNotFoundWithKey",
    ]
    for sym in required_enters:
        require(counts[(sym, "enter")] > 0, f"Missing CoreLib enter event for {sym}")
    print(f"[PASS] 2. Audit trace balanced ({sum(counts.values())} events, 0 legacy 10085, {len(required_enters)} CoreLib symbols verified)")

    # 3. Bare-load standalone preservation (no CoreLib loaded)
    bare_tsv = out / "bare.tsv"
    bare_tsv.write_text("\n".join(oracle_lines[m] for m in BARE_METHODS) + "\n", encoding="ascii")
    bare_run = subprocess.run([str(hosts / "priority_plain.exe"), str(main_dll), str(bare_tsv)],
                              capture_output=True, text=True)
    require(bare_run.returncode == 0, f"bare-load failed:\n{bare_run.stdout}\n{bare_run.stderr}")
    print(f"[PASS] 3. Bare-load standalone preservation: {len(BARE_METHODS)} methods / {len(BARE_METHODS)*5} rows")

    # 4. Beyond-table IsPrime + Math.Sqrt execution + quota refusal + custom comparer refusal
    probes_dll = build_project(out, "DictProbes", {"Probes.cs": PROBES_CS})
    p_oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(probes_dll)],
                              capture_output=True, text=True, check=True)
    healthy_line = p_oracle.stdout.strip()
    isprime_tsv = out / "isprime.tsv"
    isprime_tsv.write_text("Probes\tBeyondPrimeTable\t0\t0\t0\t0\t0\n", encoding="ascii")
    isprime_disp = out / "isprime.dispatch.tsv"
    isprime_mgd = out / "isprime.managed.tsv"
    r_ip = subprocess.run([str(hosts / "bcl_audit_host.exe"), "--load", str(facade_path), "--load", str(core_path),
                           str(probes_dll), str(isprime_tsv), str(isprime_disp), str(isprime_mgd)],
                          capture_output=True, text=True)
    require(r_ip.returncode != 0 and "status=7" in r_ip.stderr and "dictionary element budget exhausted" in r_ip.stderr,
            f"BeyondPrimeTable expected status=7 budget exhaustion, got:\n{r_ip.stdout}\n{r_ip.stderr}")
    ip_counts = check_managed_balance(isprime_mgd)
    require(ip_counts[("System.Collections.HashHelpers::IsPrime", "enter")] > 0, "HashHelpers::IsPrime did not execute")
    require(ip_counts[("System.Math::Sqrt", "service")] > 0, "Math::Sqrt did not execute")
    print(f"[PASS] 4a. Beyond-table HashHelpers::IsPrime ({ip_counts[('System.Collections.HashHelpers::IsPrime', 'enter')]} enters) + Math::Sqrt + status=7 budget refusal")

    cmp_tsv = out / "custom_cmp.tsv"
    cmp_tsv.write_text("Probes\tCustomComparerRefusal\t0\t0\t0\t0\t0\n", encoding="ascii")
    cmp_disp = out / "custom_cmp.dispatch.tsv"
    cmp_mgd = out / "custom_cmp.managed.tsv"
    r_cmp = subprocess.run([str(hosts / "bcl_audit_host.exe"), "--load", str(facade_path), "--load", str(core_path),
                            str(probes_dll), str(cmp_tsv), str(cmp_disp), str(cmp_mgd)],
                           capture_output=True, text=True)
    require(r_cmp.returncode != 0 and "status=3" in r_cmp.stderr and "operand type mismatch" in r_cmp.stderr,
            f"CustomComparer expected status=3 verify refusal, got:\n{r_cmp.stdout}\n{r_cmp.stderr}")
    require(not [l for l in cmp_mgd.read_text(encoding="utf-8").splitlines() if l.strip()],
            "CustomComparer executed managed events before verify refusal")
    print("[PASS] 4b. Non-default IEqualityComparer<int> cleanly refused at verify time (status=3, 0 events)")

    # 5. Tampered CoreLib refusal controls (8 isolated tampered CoreLib copies -> status=5, 0 executed events!)
    tamper_targets = [
        ("TryInsert", 0x9D0920),
        ("Initialize", 0x9D08DC),
        ("Remove1", 0x9D0EE0),
        ("Clear", 0x9D058C),
        ("GetPrime", 0x9CB23C),
        ("get_Primes", 0x9CB1FC),
        ("ArrayCopy3", 0x822F7C),
        ("get_Count", 0x9D0444),
    ]
    # Look up exact RVAs directly from CoreLib via dotnet so nothing is hardcoded blindly
    rva_cs = r"""
using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;
class RvaDump {
    static void Main() {
        using var pe = new PEReader(File.OpenRead(typeof(int).Assembly.Location));
        var md = pe.GetMetadataReader();
        (string name, int tok)[] items = {
            ("TryInsert", 0x0600A333),
            ("Initialize", 0x0600A332),
            ("Remove1", 0x0600A339),
            ("Clear", 0x0600A32A),
            ("GetPrime", 0x0600A0C8),
            ("get_Primes", 0x0600A0C6),
            ("ArrayCopy3", 0x0600027E),
            ("get_Count", 0x0600A31C),
        };
        foreach (var (name, tok) in items) {
            var m = md.GetMethodDefinition(MetadataTokens.MethodDefinitionHandle(tok & 0xffffff));
            Console.WriteLine($"{name}\t{m.RelativeVirtualAddress:X}");
        }
    }
}
"""
    rva_dll = build_project(out, "RvaDump", {"RvaDump.cs": rva_cs})
    rva_out = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", str(rva_dll)],
                             capture_output=True, text=True, check=True)
    tamper_targets = [(line.split("\t")[0], int(line.split("\t")[1], 16))
                      for line in rva_out.stdout.splitlines() if line.strip()]
    healthy_tsv = out / "healthy.tsv"
    healthy_tsv.write_text(healthy_line + "\n", encoding="ascii")
    for label, rva in tamper_targets:
        bad_core = out / f"tampered_{label}.dll"
        tamper_corelib_il(core_path, bad_core, rva)
        t_disp = out / f"tamper_{label}.dispatch.tsv"
        t_mgd = out / f"tamper_{label}.managed.tsv"
        r_t = subprocess.run([str(hosts / "bcl_audit_host.exe"), "--load", str(facade_path), "--load", str(bad_core),
                              str(probes_dll), str(healthy_tsv), str(t_disp), str(t_mgd)],
                             capture_output=True, text=True)
        require(r_t.returncode != 0 and "status=5" in r_t.stderr,
                f"Tamper {label} expected status=5 refusal, got rc={r_t.returncode}\n{r_t.stdout}\n{r_t.stderr}")
        mgd_lines = [l for l in t_mgd.read_text(encoding="utf-8").splitlines() if l.strip()] if t_mgd.exists() else []
        require(len(mgd_lines) == 0, f"Tamper {label} executed {len(mgd_lines)} managed events before refusal!")
    print(f"[PASS] 5. Tampered CoreLib refusal: {len(tamper_targets)}/8 tampered sites cleanly refused (status=5, 0 executed events)")

    # Return probes_dll + healthy_line for optional C same-context recovery harness
    return probes_dll, healthy_line

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--hosts", type=Path, required=True)
    p.add_argument("--runtime", type=Path, required=True)
    p.add_argument("--cases", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    args = p.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.cases.resolve(), args.out.resolve())
