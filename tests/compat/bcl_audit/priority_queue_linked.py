"""Differential, audit, refusal, recovery, and live IL-mutation verification for PriorityQueue<TElement, TPriority>."""
import argparse
from collections import Counter
from contextlib import closing
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
from joint_pe import Image
from linked_events import parse_events
from ordering_comparers import checked_bindings
from paths import require

INPUTS = [0, 1, -1, -2147483648, 2147483647]
METHODS = [
    "IntIntHeapAndSizing",
    "LongDoubleAndReplace",
    "StringPayloadAndGc",
    "CustomComparersAndCallbacks",
    "ExceptionsAndEdgeCases",
    "Control",
]
PQ_METHODS = METHODS[:-1]

EXPECTED_HASHES = {
    "System.Runtime.dll": "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    "System.Private.CoreLib.dll": "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    "System.Collections.dll": "78d429a901a73a09cda6037befaa56b79bfa557000b2a69ba1c1210253c0b21d",
}


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_cmd(cmd, *, cwd=None, check=True, timeout=180):
    res = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=timeout)
    if check and res.returncode != 0:
        raise RuntimeError(f"cmd failed rc={res.returncode}: {cmd}\nSTDOUT:\n{res.stdout}\nSTDERR:\n{res.stderr}")
    return res


def build_cases(cs_path: Path, out_dir: Path, config: str) -> Path:
    proj_dir = out_dir / f"cases_{config.lower()}"
    proj_dir.mkdir(parents=True, exist_ok=True)
    shutil.copy2(cs_path, proj_dir / "PriorityQueueCases.cs")
    (proj_dir / "PriorityQueueCases.csproj").write_text(
        f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Library</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <Nullable>disable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
    <Optimize>{'true' if config == 'Release' else 'false'}</Optimize>
  </PropertyGroup>
</Project>
""",
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", str(proj_dir / "PriorityQueueCases.csproj"), "-c", config, "-p:NuGetAudit=false"])
    dll = proj_dir / "bin" / config / "net10.0" / "PriorityQueueCases.dll"
    require(dll.is_file(), f"missing built dll: {dll}")
    return dll


def generate_oracle(dll: Path, out_dir: Path) -> Path:
    runner_dir = out_dir / "oracle_runner"
    runner_dir.mkdir(parents=True, exist_ok=True)
    (runner_dir / "Oracle.csproj").write_text(
        f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <Nullable>disable</Nullable>
    <ImplicitUsings>disable</ImplicitUsings>
  </PropertyGroup>
  <ItemGroup>
    <Reference Include="PriorityQueueCases">
      <HintPath>{dll}</HintPath>
    </Reference>
  </ItemGroup>
</Project>
""",
        encoding="utf-8",
    )
    (runner_dir / "Program.cs").write_text(
        """using System;
using System.Reflection;
public static class Program {
    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new Exception("wrong runtime: " + Environment.Version);
        int[] inputs = new int[] { 0, 1, -1, -2147483648, 2147483647 };
        string[] names = new string[] {
            "IntIntHeapAndSizing",
            "LongDoubleAndReplace",
            "StringPayloadAndGc",
            "CustomComparersAndCallbacks",
            "ExceptionsAndEdgeCases",
            "Control"
        };
        var t = typeof(Entry);
        foreach (var n in names) {
            var m = t.GetMethod(n, BindingFlags.Public | BindingFlags.Static);
            if (m == null) throw new Exception("missing " + n);
            var vals = new string[inputs.Length];
            for (int i = 0; i < inputs.Length; i++) {
                int r = (int)m.Invoke(null, new object[] { inputs[i] });
                vals[i] = r.ToString();
            }
            Console.WriteLine("Entry\\t" + n + "\\t" + string.Join("\\t", vals));
        }
    }
}
""",
        encoding="utf-8",
    )
    run_cmd(["dotnet", "build", str(runner_dir / "Oracle.csproj"), "-c", "Release", "-p:NuGetAudit=false"])
    oracle_dll = runner_dir / "bin/Release/net10.0/Oracle.dll"
    res = run_cmd(["dotnet", "exec", "--fx-version", "10.0.14", str(oracle_dll)])
    tsv = out_dir / "oracle.tsv"
    tsv.write_text(res.stdout, encoding="ascii")
    lines = [l for l in res.stdout.splitlines() if l.strip()]
    require(len(lines) == len(METHODS), f"unexpected oracle lines: {len(lines)}")
    return tsv


def run_dual(hosts_dir: Path, loads: list[Path], dll: Path, tsv: Path, out_dir: Path, tag: str, expect_ok: bool):
    plain = hosts_dir / "priority_plain.exe"
    audit = hosts_dir / "bcl_audit_host.exe"
    load_args = []
    for p in loads:
        load_args += ["--load", str(p)]
    disp = out_dir / f"{tag}_dispatch.tsv"
    mng = out_dir / f"{tag}_managed.tsv"
    rp = run_cmd([str(plain), *load_args, str(dll), str(tsv)], check=False)
    ra = run_cmd([str(audit), *load_args, str(dll), str(tsv), str(disp), str(mng)], check=False)
    plain_all = rp.stdout + rp.stderr
    audit_all = ra.stdout + ra.stderr
    (out_dir / f"{tag}_plain.log").write_text(plain_all, encoding="utf-8")
    (out_dir / f"{tag}_audit.log").write_text(audit_all, encoding="utf-8")
    require(rp.returncode == ra.returncode, f"{tag}: host rc mismatch plain={rp.returncode} audit={ra.returncode}")
    require(rp.stdout == ra.stdout, f"{tag}: host stdout mismatch!\nPLAIN:\n{rp.stdout}\nAUDIT:\n{ra.stdout}")
    require(rp.stderr == ra.stderr, f"{tag}: host stderr mismatch!\nPLAIN:\n{rp.stderr}\nAUDIT:\n{ra.stderr}")
    if expect_ok:
        require(rp.returncode == 0, f"{tag}: expected rc=0 got {rp.returncode}\nSTDOUT:\n{rp.stdout}\nSTDERR:\n{rp.stderr}")
    return rp.returncode, plain_all, disp, mng


def parse_statuses(combined: str) -> tuple[dict[str, int], dict[str, list[tuple[int, int, int]]]]:
    passed = {}
    failed = {}
    for line in combined.splitlines():
        if line.startswith("PASS Entry::"):
            parts = line.split()
            name = parts[1].split("::")[1]
            passed[name] = int(parts[2])
        elif line.startswith("Entry::"):
            parts = line.split()
            name = parts[0].split("::")[1]
            expected = int(parts[2].split("=")[1])
            actual = int(parts[3].split("=")[1])
            status = int(parts[4].split("=")[1])
            failed.setdefault(name, []).append((expected, actual, status))
    return passed, failed


# Minimal PE/IL method body offset lookup for PE-byte site audit and surgical mutation tests.
class PeMethods:
    def __init__(self, path: Path):
        self.path = path
        self.data = path.read_bytes()
        self.digest = hashlib.sha256(self.data).hexdigest()
        pe_off = struct.unpack_from("<I", self.data, 0x3C)[0]
        num_sec = struct.unpack_from("<H", self.data, pe_off + 6)[0]
        opt_size = struct.unpack_from("<H", self.data, pe_off + 20)[0]
        magic = struct.unpack_from("<H", self.data, pe_off + 24)[0]
        dd_off = pe_off + 24 + (112 if magic == 0x20B else 96)
        cli_rva = struct.unpack_from("<I", self.data, dd_off + 14 * 8)[0]
        sec_off = pe_off + 24 + opt_size
        self.sections = []
        for i in range(num_sec):
            o = sec_off + i * 40
            vs, va, rsz, rptr = struct.unpack_from("<IIII", self.data, o + 8)
            self.sections.append((va, max(vs, rsz), rptr))
        cli_off = self.rva_to_off(cli_rva)
        meta_rva = struct.unpack_from("<I", self.data, cli_off + 8)[0]
        meta_off = self.rva_to_off(meta_rva)
        ver_len = struct.unpack_from("<I", self.data, meta_off + 12)[0]
        streams_off = meta_off + 16 + ver_len + 2
        num_streams = struct.unpack_from("<H", self.data, streams_off)[0]
        p = streams_off + 2
        streams = {}
        for _ in range(num_streams):
            soff, ssz = struct.unpack_from("<II", self.data, p)
            p += 8
            end = self.data.index(b"\x00", p)
            name = self.data[p:end].decode("ascii")
            p = (end + 4) & ~3
            streams[name] = (meta_off + soff, ssz)
        t_off, _ = streams["#~"]
        self.str_off, _ = streams["#Strings"]
        heap_sizes = self.data[t_off + 6]
        valid = struct.unpack_from("<Q", self.data, t_off + 8)[0]
        str_idx = 4 if (heap_sizes & 1) else 2
        guid_idx = 4 if (heap_sizes & 2) else 2
        blob_idx = 4 if (heap_sizes & 4) else 2
        p = t_off + 24
        counts = {}
        for tid in range(64):
            if (valid >> tid) & 1:
                counts[tid] = struct.unpack_from("<I", self.data, p)[0]
                p += 4

        def cidx(tids, bits):
            mx = max((counts.get(t, 0) for t in tids), default=0)
            return 2 if mx < (1 << (16 - bits)) else 4

        def tidx(tid):
            return 2 if counts.get(tid, 0) < 65536 else 4

        row_sizes = {
            0: 2 + str_idx + guid_idx * 3,
            1: cidx([0, 26, 35, 1], 2) + str_idx * 2,
            2: 4 + str_idx * 2 + cidx([2, 1, 27], 2) + tidx(4) + tidx(6),
            4: 2 + str_idx + blob_idx,
            6: 4 + 2 + 2 + str_idx + blob_idx + tidx(8),
        }
        table_offs = {}
        cur = p
        for tid in range(7):
            if tid in counts:
                table_offs[tid] = cur
                cur += counts[tid] * row_sizes[tid]
        self.methods = {}
        if 6 in table_offs:
            rs = row_sizes[6]
            base = table_offs[6]
            for rid in range(1, counts[6] + 1):
                ro = base + (rid - 1) * rs
                rva = struct.unpack_from("<I", self.data, ro)[0]
                nm_off = struct.unpack_from("<I" if str_idx == 4 else "<H", self.data, ro + 8)[0]
                nm_end = self.data.index(b"\x00", self.str_off + nm_off)
                name = self.data[self.str_off + nm_off:nm_end].decode("utf-8", errors="replace")
                if rva:
                    bo = self.rva_to_off(rva)
                    hdr0 = self.data[bo]
                    if (hdr0 & 3) == 2:
                        il_off = bo + 1
                        il_sz = hdr0 >> 2
                    else:
                        flags_sz = struct.unpack_from("<H", self.data, bo)[0]
                        hdr_bytes = (flags_sz >> 12) * 4
                        il_sz = struct.unpack_from("<I", self.data, bo + 4)[0]
                        il_off = bo + hdr_bytes
                    self.methods[f"06{rid:06X}"] = (name, il_off, il_sz)

    def rva_to_off(self, rva: int) -> int:
        for va, sz, rptr in self.sections:
            if va <= rva < va + sz:
                return rptr + (rva - va)
        raise ValueError(f"unmapped RVA 0x{rva:x}")

    def check_site(self, tok: str, site: str, operand: str, event: str, label: str = ""):
        require(tok in self.methods, f"missing method {tok} in {self.path.name}")
        _, il_off, il_sz = self.methods[tok]
        off = int(site[3:], 16)
        require(0 <= off < il_sz, f"site {site} out of bounds in {tok}")
        b = self.data[il_off + off]
        if event in ("throw", "rethrow"):
            require(b == 0x7A or (b == 0xFE and self.data[il_off + off + 1] == 0x1A), f"expected throw at {tok} {site}")
            return
        if operand.startswith("04") or (label.endswith("::.cctor") and b == 0x7E and operand.startswith("0A")):
            require(b == 0x7E, f"expected ldsfld at {tok} {site}, got 0x{b:02X}")
            imm = struct.unpack_from("<I", self.data, il_off + off + 1)[0]
            require(f"{imm:08X}" == operand, f"field operand mismatch at {tok} {site}")
            return
        # Handle constrained. prefix (FE 16 <4B>) + call/callvirt (28/6F <4B>)
        if b == 0xFE and self.data[il_off + off + 1] == 0x16:
            off += 6
            b = self.data[il_off + off]
        require(b in (0x28, 0x6F, 0x73), f"expected call/callvirt/newobj at {tok} {site}, got 0x{b:02X}")
        imm = struct.unpack_from("<I", self.data, il_off + off + 1)[0]
        require(f"{imm:08X}" == operand, f"operand mismatch at {tok} {site}: PE={imm:08X} log={operand}")


def verify_audit(mng_path: Path, app_pe: PeMethods, col_pe: PeMethods, core_pe: PeMethods):
    rows = [line.split("\t") for line in mng_path.read_text(encoding="utf-8").splitlines() if line.strip()]
    require(len(rows) > 1000, f"too few managed events: {len(rows)}")
    pe_by_hash = {app_pe.digest: app_pe, col_pe.digest: col_pe, core_pe.digest: core_pe}

    # Combine official CoreLib Comparer<int>.Default checked_bindings with PE-verified RuntimeType::IsValueTypeImpl.
    with closing(Image(core_pe.path, core_pe.digest)) as core_img:
        bindings = checked_bindings(core_img)
    virtual_calls = set(bindings.get("virtual_calls", ()))
    activations = set(bindings.get("activations", ()))
    allowed_core_virtuals = {
        "System.RuntimeType::IsValueTypeImpl",
        "System.RuntimeType::get_TypeHandle",
        "System.RuntimeFieldInfoStub::System.IRuntimeFieldInfo.get_Value",
    }
    for r in rows:
        if (r[1] == core_pe.digest and r[5] == core_pe.digest and r[4].startswith("06") and
                r[4] != r[6] and r[8] in ("enter", "return", "unwind") and
                tuple(r[1:8]) not in virtual_calls and tuple(r[1:8]) not in activations):
            require(r[7] in allowed_core_virtuals, f"unexpected local virtual call: {r}")
            core_pe.check_site(r[2], r[3], r[4], r[8], r[7])
            virtual_calls.add(tuple(r[1:8]))

    roots = list(parse_events(rows, virtual_calls=virtual_calls, activations=activations))
    require(len(roots) > 200, f"too few parsed roots: {len(roots)}")

    col_enters = Counter()
    core_enters = Counter()
    services = Counter()
    callbacks = Counter()
    throws = Counter()
    unique_edges = set()

    for r in rows:
        entry, src, caller, site, operand, tgt, token, label, ev = r
        edge = (src, caller, site, operand, ev, label)
        if edge not in unique_edges:
            unique_edges.add(edge)
            require(src in pe_by_hash, f"unknown source hash {src}")
            pe_by_hash[src].check_site(caller, site, operand, ev, label)
        if ev == "enter":
            if tgt == col_pe.digest:
                col_enters[label] += 1
            elif tgt == core_pe.digest:
                core_enters[label] += 1
        elif ev == "service":
            services[label] += 1
        elif ev in ("callback", "callback-return", "callback-unwind"):
            callbacks[(ev, label)] += 1
        elif ev == "throw":
            throws[label] += 1

    required_col = [
        "System.Collections.Generic.PriorityQueue`2::.ctor",
        "System.Collections.Generic.PriorityQueue`2::get_Count",
        "System.Collections.Generic.PriorityQueue`2::get_Capacity",
        "System.Collections.Generic.PriorityQueue`2::get_Comparer",
        "System.Collections.Generic.PriorityQueue`2::get_UnorderedItems",
        "System.Collections.Generic.PriorityQueue`2::Enqueue",
        "System.Collections.Generic.PriorityQueue`2::Peek",
        "System.Collections.Generic.PriorityQueue`2::Dequeue",
        "System.Collections.Generic.PriorityQueue`2::DequeueEnqueue",
        "System.Collections.Generic.PriorityQueue`2::TryDequeue",
        "System.Collections.Generic.PriorityQueue`2::TryPeek",
        "System.Collections.Generic.PriorityQueue`2::EnqueueDequeue",
        "System.Collections.Generic.PriorityQueue`2::Clear",
        "System.Collections.Generic.PriorityQueue`2::EnsureCapacity",
        "System.Collections.Generic.PriorityQueue`2::TrimExcess",
        "System.Collections.Generic.PriorityQueue`2::Grow",
        "System.Collections.Generic.PriorityQueue`2::RemoveRootNode",
        "System.Collections.Generic.PriorityQueue`2::GetParentIndex",
        "System.Collections.Generic.PriorityQueue`2::GetFirstChildIndex",
        "System.Collections.Generic.PriorityQueue`2::MoveUpDefaultComparer",
        "System.Collections.Generic.PriorityQueue`2::MoveUpCustomComparer",
        "System.Collections.Generic.PriorityQueue`2::MoveDownDefaultComparer",
        "System.Collections.Generic.PriorityQueue`2::MoveDownCustomComparer",
        "System.Collections.Generic.PriorityQueue`2::InitializeComparer",
        "System.Collections.Generic.PriorityQueue`2+UnorderedItemsCollection::get_Count",
        "System.SR::.cctor",
        "System.SR::GetResourceString",
        "System.SR::get_InvalidOperation_EmptyQueue",
    ]
    for sym in required_col:
        require(col_enters[sym] > 0, f"missing System.Collections IL execution for {sym}")

    required_core = [
        "System.Array::Empty",
        "System.Array::get_MaxLength",
        "System.Array::Resize",
        "System.Array::Clear",
        "System.Array::get_NativeLength",
        "System.Math::Max",
        "System.Math::Min",
        "System.ValueTuple`2::.ctor",
        "System.ArgumentOutOfRangeException::ThrowIfNegative",
        "System.ArgumentOutOfRangeException::ThrowNegative",
        "System.Int32::IsNegative",
        "System.Collections.Generic.Comparer`1::get_Default",
        "System.Collections.Generic.GenericComparer`1::Compare",
        "System.Collections.Generic.ComparisonComparer`1::Compare",
        "System.Int32::CompareTo",
        "System.Double::CompareTo",
        "System.Double::IsNaN",
        "System.String::CompareTo",
        "System.Type::get_IsValueType",
        "System.RuntimeType::IsValueTypeImpl",
        "System.Runtime.CompilerServices.MethodTable::get_IsSzArray",
        "System.Runtime.CompilerServices.MethodTable::get_ContainsGCPointers",
        "System.Runtime.CompilerServices.MethodTable::get_IsValueType",
    ]
    for sym in required_core:
        require(core_enters[sym] > 0, f"missing CoreLib IL execution for {sym}")

    require(callbacks[("callback", "ReverseBiasComparer::Compare")] > 0, "missing ReverseBiasComparer callback")
    require(callbacks[("callback-return", "ReverseBiasComparer::Compare")] > 0, "missing ReverseBiasComparer return")
    require(callbacks[("callback-unwind", "ThrowingComparer::Compare")] > 0, "missing ThrowingComparer unwind")
    require(throws["System.ArgumentOutOfRangeException::ThrowNegative"] > 0, "missing ThrowNegative 0x7A throw")
    require(throws["System.Collections.Generic.PriorityQueue`2::Peek"] > 0, "missing Peek 0x7A throw")
    require(throws["System.Collections.Generic.PriorityQueue`2::Dequeue"] > 0, "missing Dequeue 0x7A throw")
    require(throws["System.Collections.Generic.PriorityQueue`2::DequeueEnqueue"] > 0, "missing DequeueEnqueue 0x7A throw")

    return len(rows), len(roots), len(unique_edges), sum(col_enters.values()), sum(core_enters.values())


def verify_all(hosts_dir: Path, runtime: Path, out_dir: Path, before_dir: Path | None):
    for name, digest in EXPECTED_HASHES.items():
        require(sha256(runtime / name) == digest, f"unexpected runtime hash for {name}")
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)

    cs_path = Path(__file__).with_name("PriorityQueueCases.cs")
    dll_rel = build_cases(cs_path, out_dir, "Release")
    dll_dbg = build_cases(cs_path, out_dir, "Debug")
    oracle = generate_oracle(dll_rel, out_dir)

    rt_dll = runtime / "System.Runtime.dll"
    core_dll = runtime / "System.Private.CoreLib.dll"
    col_dll = runtime / "System.Collections.dll"
    pack3 = [rt_dll, core_dll, col_dll]
    rev3 = [col_dll, core_dll, rt_dll]

    # 1. Before-baseline repro
    if before_dir is not None:
        rc, out, _, mng = run_dual(before_dir, pack3, dll_rel, oracle, out_dir, "before", expect_ok=False)
        require(rc != 0, "expected before-baseline failure")
        passed, failed = parse_statuses(out)
        for m in PQ_METHODS:
            require(m not in passed and len(failed.get(m, [])) == 5 and all(s == 5 for _, _, s in failed[m]),
                    f"before baseline expected 5x status=5 on {m}: {failed.get(m)}")
        require(passed.get("Control") == 5, f"before baseline Control failed: {passed}")
        require(EXPECTED_HASHES["System.Collections.dll"] not in mng.read_text(encoding="utf-8"),
                "before baseline emitted unexpected Collections events")
        print("PASS before-baseline (rc=1, 25/25 PriorityQueue rows status=5, Control=5/5, 0 Collections events)")

    # 2. After 3-pack Release
    _, out_fwd, disp_fwd, mng_fwd = run_dual(hosts_dir, pack3, dll_rel, oracle, out_dir, "after_fwd", expect_ok=True)
    app_pe = PeMethods(dll_rel)
    col_pe = PeMethods(col_dll)
    core_pe = PeMethods(core_dll)
    total_ev, total_roots, uniq_edges, col_cnt, core_cnt = verify_audit(mng_fwd, app_pe, col_pe, core_pe)
    print(f"PASS after 3-pack Release (30/30 rows, dual-host identical, {total_ev} managed events, "
          f"{total_roots} roots, {uniq_edges} PE-verified edges, col_enters={col_cnt}, core_enters={core_cnt})")

    # 3. Reversed load order (byte-identical)
    _, out_rev, disp_rev, mng_rev = run_dual(hosts_dir, rev3, dll_rel, oracle, out_dir, "after_rev", expect_ok=True)
    require(out_fwd == out_rev, "reversed load order stdout mismatch")
    require(disp_fwd.read_bytes() == disp_rev.read_bytes(), "reversed load order dispatch.tsv mismatch")
    require(mng_fwd.read_bytes() == mng_rev.read_bytes(), "reversed load order managed.tsv mismatch")
    print("PASS reversed load order (Collections, CoreLib, Runtime: byte-identical logs, dispatch.tsv, managed.tsv)")

    # 4. Debug build dual-host
    _, _, _, mng_dbg = run_dual(hosts_dir, pack3, dll_dbg, oracle, out_dir, "after_dbg", expect_ok=True)
    verify_audit(mng_dbg, PeMethods(dll_dbg), col_pe, core_pe)
    print("PASS after 3-pack Debug (30/30 rows, dual-host identical, audit + PE edges verified)")

    # 5. Refusal + Same-Context Recovery (7 negative cases)
    col_bytes = bytearray(col_dll.read_bytes())
    _, enq_off, _ = col_pe.methods["0600012C"] # PriorityQueue::Enqueue
    tamper_bad = out_dir / "System.Collections.badop.dll"
    b1 = bytearray(col_bytes)
    b1[enq_off] = 0xFF # invalid opcode
    tamper_bad.write_bytes(b1)

    _, par_off, _ = col_pe.methods["0600013B"] # PriorityQueue::GetParentIndex (IL_0000: ldarg.0 = 0x02)
    require(col_bytes[par_off] == 0x02, "unexpected GetParentIndex IL_0000")
    tamper_under = out_dir / "System.Collections.underflow.dll"
    b2 = bytearray(col_bytes)
    b2[par_off] = 0x26 # pop on empty stack => stack underflow
    tamper_under.write_bytes(b2)

    refusals = [
        ("bare-load", [], 5),
        ("missing-collections", [rt_dll, core_dll], 5),
        ("missing-core", [rt_dll, col_dll], 5),
        ("missing-runtime", [core_dll, col_dll], 5),
        ("duplicate-collections", [rt_dll, core_dll, col_dll, col_dll], 5),
        ("tamper-bad-opcode", [rt_dll, core_dll, tamper_bad], 3),
        ("tamper-stack-underflow", [rt_dll, core_dll, tamper_under], 3),
    ]
    for label, loads, exp_status in refusals:
        rc, out, _, mng = run_dual(hosts_dir, loads, dll_rel, oracle, out_dir, f"ref_{label}", expect_ok=False)
        require(rc != 0, f"{label}: expected failure")
        passed, failed = parse_statuses(out)
        refused = 0
        for m in PQ_METHODS:
            require(m not in passed and len(failed.get(m, [])) == 5, f"{label}: {m} expected 5 refusals\n{out}")
            for _, _, s in failed[m]:
                require(s == exp_status, f"{label}: {m} expected status={exp_status}, got {s}\n{out}")
                refused += 1
        require(passed.get("Control") == 5, f"{label}: Control failed to recover ({passed})")
        mng_txt = mng.read_text(encoding="utf-8")
        require(col_pe.digest not in mng_txt, f"{label}: leaked Collections managed events")
        print(f"PASS refusal {label} (status={exp_status}, refused={refused}, Control=5/5 recovered, 0 Collections events)")

    # 6. Live Observable IL Mutation Proof: flip MoveUpDefaultComparer IL_002F bge.s (0x2F) -> blt.s (0x32)
    _, up_off, _ = col_pe.methods["0600013E"]
    require(col_bytes[up_off + 0x2F] == 0x2F, f"unexpected MoveUpDefaultComparer IL_002F: 0x{col_bytes[up_off + 0x2F]:02X}")
    mut_dll = out_dir / "System.Collections.mutated.dll"
    bm = bytearray(col_bytes)
    bm[up_off + 0x2F] = 0x32 # blt.s instead of bge.s => inverts sift-up!
    mut_dll.write_bytes(bm)

    rc, out_mut, _, _ = run_dual(hosts_dir, [rt_dll, core_dll, mut_dll], dll_rel, oracle, out_dir, "mut_il", expect_ok=False)
    require(rc != 0, "mutated IL unexpectedly matched oracle")
    passed_mut, failed_mut = parse_statuses(out_mut)
    require("IntIntHeapAndSizing" not in passed_mut and len(failed_mut.get("IntIntHeapAndSizing", [])) == 5 and
            all(a == -1004 and s == 0 for _, a, s in failed_mut["IntIntHeapAndSizing"]),
            f"mutated MoveUpDefaultComparer did not produce expected -1004 heap-order error: {failed_mut.get('IntIntHeapAndSizing')}")
    require(passed_mut.get("Control") == 5, f"mutated run broke Control: {passed_mut}")
    print("PASS observable IL mutation proof (flipped MoveUpDefaultComparer bge.s->blt.s => IntIntHeapAndSizing returns -1004, status=0; Control 5/5)")

    # 7. Restored 3-pack
    run_dual(hosts_dir, pack3, dll_rel, oracle, out_dir, "restored", expect_ok=True)
    print("PASS restored 3-pack (30/30 rows)")


if __name__ == "__main__":
    p = argparse.ArgumentParser()
    p.add_argument("--hosts", required=True, type=Path)
    p.add_argument("--runtime", required=True, type=Path)
    p.add_argument("--out", required=True, type=Path)
    p.add_argument("--before", type=Path, default=None)
    args = p.parse_args()
    verify_all(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
               args.before.resolve() if args.before else None)
