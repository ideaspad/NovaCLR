#!/usr/bin/env python3
"""End-to-end verification suite for z838 (TASK-050: C# 14 next-wave execution)."""

from __future__ import annotations

import json
import pathlib
import shutil
import subprocess

import argparse
import re

ROOT = pathlib.Path(__file__).resolve().parent
WORK: pathlib.Path

METHODS = [
    ("CSharp14NextMatrix", "G1_CompoundStructBasic"),
    ("CSharp14NextMatrix", "G1_CompoundClassAndNullCond"),
    ("CSharp14NextMatrix", "G1_CompoundFieldArrayRef"),
    ("CSharp14NextMatrix", "G1_CompoundBitwiseShift"),
    ("CSharp14NextMatrix", "G2_ExtensionBlockSpanReceivers"),
    ("CSharp14NextMatrix", "G2_ClassicSpanExtensionsAndInference"),
    ("CSharp14NextMatrix", "G2_ByteAndFloatSpanExtensions"),
    ("CSharp14NextMatrix", "G3_RefStructDirectAndUsing"),
    ("CSharp14NextMatrix", "G3_AllowsRefStructGeneric"),
    ("CSharp14NextMatrix", "G3_AllowsRefStructUsingAndNested"),
    ("CSharp14NextMatrix", "G4_InlineArrayIntOps"),
    ("CSharp14NextMatrix", "G4_InlineArrayStringAndObjectGC"),
    ("CSharp14NextMatrix", "G4_InlineArrayGenericAndValueCopy"),
    ("CSharp14NextMatrix", "G4_InlineArrayByteCharBoolFloat"),
    ("CSharp14NextMatrix", "G5_LockStatementAndReentrancy"),
    ("CSharp14NextMatrix", "G5_LockScopeAndTryEnter"),
    ("CSharp14NextMatrix", "G5_LockExceptionParity"),
]

INPUTS = [0, 1, -1, -2147483648, 2147483647]


def run(cmd: list[str], cwd: pathlib.Path | None = None, check: bool = True) -> subprocess.CompletedProcess:
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=180, errors="replace")
    if check and proc.returncode != 0:
        raise RuntimeError(
            f"Command failed (rc={proc.returncode}): {' '.join(cmd)}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}"
        )
    return proc


def compile_cs(src, dll, *, exe=False, optimize=True, lang="14", as_errors=False, check=True, reference=None, bare_lock=False):
    refs = sorted((DOTNET / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0").glob("*.dll"))
    compiler = DOTNET / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    if not compiler.is_file() or not refs:
        raise FileNotFoundError("Requires the .NET 10.0.403 SDK and 10.0.14 reference pack")
    dll.parent.mkdir(parents=True, exist_ok=True)
    cmd = ["dotnet", str(compiler), "-nologo", "-noconfig", "-nostdlib+", "-deterministic+",
           "-target:exe" if exe else "-target:library", "-optimize+" if optimize else "-optimize-",
           "-warnaserror+" if as_errors else "-warnaserror-", f"-langversion:{lang}", f"-out:{dll}",
           *[f"-r:{r}" for r in refs]]
    if bare_lock:
        cmd.append("-define:BARE_LOCK")
    if reference:
        cmd.append(f"-r:{reference}")
    if src.name == "CSharp14NextMatrix.cs":
        cmd.append("-nullable:enable")
    result = run(cmd + [str(src)], cwd=dll.parent, check=check)
    if exe and result.returncode == 0:
        dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({
            "runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}
        }), encoding="ascii")
    return result


def build_matrix(config, out_dir):
    dll = out_dir / "CSharp14NextMatrix.dll"
    compile_cs(ROOT / "CSharp14NextMatrix.cs", dll, optimize=config == "Release")
    return dll



def compute_oracle(matrix_dll: pathlib.Path, config: str) -> dict[tuple[str, str], list[int]]:
    odir = WORK / f"oracle_{config}"
    odir.mkdir(parents=True, exist_ok=True)
    calls = "\n".join(
        f'        Console.WriteLine("{t}\\t{m}\\t" + string.Join("\\t", new int[] {{0, 1, -1, int.MinValue, int.MaxValue}}.Select(i => {t}.{m}(i))));'
        for t, m in METHODS
    )
    (odir / "Oracle.cs").write_text(
        f"""using System;
using System.Linq;
static class Oracle {{
    static void Main() {{
{calls}
    }}
}}
""",
        encoding="utf-8",
    )
    out_bin = odir / "out"
    compile_cs(odir / "Oracle.cs", out_bin / "Oracle.dll", exe=True, optimize=config == "Release", reference=matrix_dll)
    shutil.copy2(matrix_dll, out_bin / "CSharp14NextMatrix.dll")
    proc = run(["dotnet", "--fx-version", "10.0.14", str(out_bin / "Oracle.dll")])
    oracle: dict[tuple[str, str], list[int]] = {}
    for line in proc.stdout.strip().splitlines():
        parts = line.split("\t")
        oracle[(parts[0], parts[1])] = [int(x) for x in parts[2:7]]
    assert len(oracle) == len(METHODS)
    return oracle


def write_cases_tsv(path: pathlib.Path, methods: list[tuple[str, str]], oracle: dict[tuple[str, str], list[int]]) -> None:
    lines = []
    for t, m in methods:
        vals = "\t".join(str(v) for v in oracle[(t, m)])
        lines.append(f"{t}\t{m}\t{vals}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def run_host(exe, dll, cases, trace, audit, loads):
    cmd = [str(exe)]
    for dep in loads:
        cmd.extend(["--load", str(dep)])
    cmd.extend([str(dll), str(cases)])
    if exe.name != "priority_plain.exe":
        cmd.append(str(trace))
    if audit is not None:
        cmd.append(str(audit))
    p = run(cmd, check=False)
    trace.with_suffix(".out").write_text(p.stdout, encoding="utf-8")
    trace.with_suffix(".err").write_text(p.stderr, encoding="utf-8")
    return p


def positive(exe, dll, cases, trace, audit, loads, methods):
    p = run_host(exe, dll, cases, trace, audit, loads)
    expected = [f"PASS {t}::{m} 5" for t, m in methods]
    expected.append(f"NovaCLR priority methods={len(methods)} rows={5*len(methods)} exceptions=0")
    if p.returncode != 0 or p.stdout.splitlines() != expected or p.stderr.strip():
        raise RuntimeError(f"{exe.name} failed rc={p.returncode} at {trace}\n{p.stdout}\n{p.stderr}")


def negative(exe, dll, cases, trace, audit, loads, status):
    p = run_host(exe, dll, cases, trace, audit, loads)
    statuses = re.findall(r" input=(-?\d+) .*? status=(\d+)", p.stderr)
    assert p.returncode == 1 and "sentinel overwritten" not in p.stderr
    assert statuses == [(str(i), str(status)) for i in INPUTS], p.stderr


def build_downgrade_checks() -> dict[str, dict[str, str]]:
    results = {}
    cases = [
        (
            "g1_compound_cs13",
            "13",
            False,
            """public struct S { public int V; public void operator +=(int d) { V += d; } }
public static class C { public static int F(int x) { var s = new S(); s += x; return s.V; } }""",
        ),
        (
            "g2_span_ext_cs13",
            "13",
            False,
            """using System;
public static class E {
  extension(ReadOnlySpan<int> s) { public int W() => s.Length; }
  public static int F(int[] a) => a.W();
}""",
        ),
        (
            "g2_classic_span_impl_cs13",
            "13",
            False,
            """using System;
public static class E {
  public static int Sum(this ReadOnlySpan<int> s) => s.Length;
  public static int F(int[] a) => a.Sum();
}""",
        ),
        (
            "g3_refstruct_iface_allows_cs12",
            "12",
            False,
            """using System;
public ref struct R : IDisposable { public void Dispose() {} }
public static class C {
  static int G<T>(T v) where T : IDisposable, allows ref struct { v.Dispose(); return 1; }
  public static int F() => G(new R());
}""",
        ),
        (
            "g4_inlinearray_cs11",
            "11",
            False,
            """using System.Runtime.CompilerServices;
[InlineArray(4)] public struct B { private int _e; }
public static class C { public static int F() { B b = default; return b[0]; } }""",
        ),
        (
            "g5_lock_cs12_warnerr",
            "12",
            True,
            """using System.Threading;
public static class C { public static int F() { var l = new Lock(); lock (l) { return 1; } } }""",
        ),
    ]
    for name, lang, treat_warn, code in cases:
        d = WORK / "downgrade" / name
        d.mkdir(parents=True, exist_ok=True)
        (d / "Code.cs").write_text(code, encoding="utf-8")
        p = compile_cs(d / "Code.cs", d / "Test.dll", lang=lang, as_errors=treat_warn, check=False)
        assert p.returncode != 0, f"Downgrade check {name} unexpectedly compiled on C# {lang}!"
        err_lines = [ln.strip() for ln in (p.stdout + "\n" + p.stderr).splitlines() if ": error CS" in ln]
        assert re.search(r"\bCS\d{4}\b", p.stdout + p.stderr), p.stderr
        results[name] = {
            "lang": lang,
            "rc": str(p.returncode),
            "error": err_lines[0] if err_lines else (p.stdout + p.stderr).strip()[:200],
        }
    return results


def build_tamper_fixtures(release_dll: pathlib.Path, corelib: pathlib.Path) -> dict[str, tuple[pathlib.Path, str, str, int, str, str]]:
    """Generate binary-mutated IL / metadata negative assemblies for strict refusal tests."""
    tdir = WORK / "tamper"
    tdir.mkdir(parents=True, exist_ok=True)

    # First compile a small seed assembly with helper methods we will binary-mutate surgically.
    seed_dir = tdir / "seed"
    seed_dir.mkdir(parents=True, exist_ok=True)
    (seed_dir / "Seed.cs").write_text(
        """using System;
using System.Runtime.CompilerServices;

public interface ISeed { int Go(); }
public ref struct RefSeed : ISeed { public int V; public int Go() => V + 1; }
public struct NormSeed : ISeed { public int V; public int Go() => V + 2; }
[InlineArray(4)] public struct BufSeed { private int _e0; }

public static class NegSeed {
    static int TestObject(object o) => o == null ? 0 : 1;
    public static int BoxTarget(int x) {
        NormSeed n = new NormSeed { V = x };
        object o = n; // box NormSeed -> mutated to box RefSeed
        return TestObject(o);
    }
    public static int NewArrTarget(int x) {
        NormSeed[] arr = new NormSeed[x + 1]; // newarr NormSeed -> mutated to newarr RefSeed
        return arr.Length;
    }
    private static int GenericCall<T>(T v) where T : ISeed, allows ref struct => v.Go();
    public static int CallAllowsRef(int x) {
        RefSeed r = new RefSeed { V = x };
        return GenericCall(r); // GenericParam.Flags 0x0020 -> mutated to 0x0000
    }
    public static int UseBuf(int x) {
        BufSeed b = default;
        b[0] = x;
        Span<int> sp = b;
        return sp[0] + b[0];
    }
}
""",
        encoding="utf-8",
    )
    seed_dll = seed_dir / "Seed.dll"
    compile_cs(seed_dir / "Seed.cs", seed_dll)

    # Write a small C# PE/Metadata binary mutator using System.Reflection.Metadata.
    mut_dir = tdir / "mutator"
    mut_dir.mkdir(parents=True, exist_ok=True)
    (mut_dir / "Mutator.cs").write_text(
        r"""using System;
using System.IO;
using System.Reflection.Metadata;
using System.Reflection.Metadata.Ecma335;
using System.Reflection.PortableExecutable;

static class Mutator {
    static int RvaToFileOffset(PEReader pe, int rva) {
        foreach (var s in pe.PEHeaders.SectionHeaders) {
            if (rva >= s.VirtualAddress && rva < s.VirtualAddress + s.SizeOfRawData)
                return s.PointerToRawData + (rva - s.VirtualAddress);
        }
        throw new InvalidOperationException($"RVA 0x{rva:X} not mapped");
    }

    static void Main(string[] args) {
        string seedDll = args[0];
        string coreDll = args[1];
        string outDir = args[2];
        byte[] seedBytes = File.ReadAllBytes(seedDll);

        using var fs = File.OpenRead(seedDll);
        using var pe = new PEReader(fs);
        var mr = pe.GetMetadataReader();

        uint refSeedTok = 0, normSeedTok = 0;
        foreach (var th in mr.TypeDefinitions) {
            var td = mr.GetTypeDefinition(th);
            string n = mr.GetString(td.Name);
            if (n == "RefSeed") refSeedTok = (uint)MetadataTokens.GetToken(th);
            if (n == "NormSeed") normSeedTok = (uint)MetadataTokens.GetToken(th);
        }
        if (refSeedTok == 0 || normSeedTok == 0) throw new Exception("Missing seed types");

        // 1. bad_box_refstruct.dll: replace `box NormSeed` (8C <normSeedTok>) with `box RefSeed` (8C <refSeedTok>)
        {
            byte[] b = (byte[])seedBytes.Clone();
            int patched = 0;
            foreach (var mh in mr.MethodDefinitions) {
                var md = mr.GetMethodDefinition(mh);
                if (mr.GetString(md.Name) != "BoxTarget") continue;
                var body = pe.GetMethodBody(md.RelativeVirtualAddress);
                var il = body.GetILBytes();
                int baseOff = RvaToFileOffset(pe, md.RelativeVirtualAddress);
                int headerSize = (b[baseOff] & 3) == 2 ? 1 : 12;
                int ilOff = baseOff + headerSize;
                for (int i = 0; i + 4 < il.Length; i++) {
                    if (il[i] == 0x8C && BitConverter.ToUInt32(il, i + 1) == normSeedTok) {
                        Array.Copy(BitConverter.GetBytes(refSeedTok), 0, b, ilOff + i + 1, 4);
                        patched++;
                    }
                }
            }
            if (patched != 1) throw new Exception($"Expected 1 box patch, got {patched}");
            File.WriteAllBytes(Path.Combine(outDir, "bad_box_refstruct.dll"), b);
        }

        // 1b. bad_newarr_refstruct.dll: replace `newarr NormSeed` (8D <normSeedTok>) with `newarr RefSeed` (8D <refSeedTok>)
        {
            byte[] b = (byte[])seedBytes.Clone();
            int patched = 0;
            foreach (var mh in mr.MethodDefinitions) {
                var md = mr.GetMethodDefinition(mh);
                if (mr.GetString(md.Name) != "NewArrTarget") continue;
                var body = pe.GetMethodBody(md.RelativeVirtualAddress);
                var il = body.GetILBytes();
                int baseOff = RvaToFileOffset(pe, md.RelativeVirtualAddress);
                int headerSize = (b[baseOff] & 3) == 2 ? 1 : 12;
                int ilOff = baseOff + headerSize;
                for (int i = 0; i + 4 < il.Length; i++) {
                    if (il[i] == 0x8D && BitConverter.ToUInt32(il, i + 1) == normSeedTok) {
                        Array.Copy(BitConverter.GetBytes(refSeedTok), 0, b, ilOff + i + 1, 4);
                        patched++;
                    }
                }
            }
            if (patched != 1) throw new Exception($"Expected 1 newarr patch, got {patched}");
            File.WriteAllBytes(Path.Combine(outDir, "bad_newarr_refstruct.dll"), b);
        }

        // 2. bad_generic_no_allows.dll: patch GenericParam table Flags 0x0020 -> 0x0000 on GenericCall<T>
        {
            byte[] b = (byte[])seedBytes.Clone();
            int metaOff = RvaToFileOffset(pe, pe.PEHeaders.CorHeader.MetadataDirectory.RelativeVirtualAddress);
            int patched = 0;
            // Locate exact GenericParam row bytes (Number=0x0000, Flags=0x0020) in #~ stream
            int tildeOff = -1, tildeSize = 0;
            // Scan metadata stream headers
            int verLen = BitConverter.ToInt32(b, metaOff + 12);
            int p = metaOff + 16 + ((verLen + 3) & ~3) + 2;
            ushort nStreams = BitConverter.ToUInt16(b, p); p += 2;
            for (int s = 0; s < nStreams; s++) {
                int sOff = BitConverter.ToInt32(b, p); p += 4;
                int sSize = BitConverter.ToInt32(b, p); p += 4;
                int nameStart = p;
                while (b[p] != 0) p++;
                string sName = System.Text.Encoding.ASCII.GetString(b, nameStart, p - nameStart);
                p = (p + 4) & ~3;
                if (sName == "#~") { tildeOff = metaOff + sOff; tildeSize = sSize; }
            }
            // In GenericCall's MethodDef RID, TypeOrMethodDef coded index = (rid << 1) | 1
            uint genericMethodRid = 0;
            foreach (var mh in mr.MethodDefinitions) {
                var md = mr.GetMethodDefinition(mh);
                if (mr.GetString(md.Name) == "GenericCall") genericMethodRid = (uint)MetadataTokens.GetRowNumber(mh);
            }
            ushort codedOwner = (ushort)((genericMethodRid << 1) | 1);
            byte[] needle = new byte[] { 0x00, 0x00, 0x20, 0x00, (byte)(codedOwner & 0xFF), (byte)(codedOwner >> 8) };
            for (int i = tildeOff; i + needle.Length <= tildeOff + tildeSize; i++) {
                bool eq = true;
                for (int k = 0; k < needle.Length; k++) if (b[i + k] != needle[k]) { eq = false; break; }
                if (eq) {
                    b[i + 2] = 0x00;
                    patched++;
                }
            }
            if (patched != 1) throw new Exception($"Expected 1 GenericParam patch, got {patched}");
            File.WriteAllBytes(Path.Combine(outDir, "bad_generic_no_allows.dll"), b);
        }

        // 3 & 4. bad_inline_zero.dll & bad_inline_neg.dll: patch [InlineArray(4)] blob 01 00 04 00 00 00 00 00
        {
            byte[] needle = new byte[] { 0x08, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00 };
            foreach (var (fname, newLen) in new[] { ("bad_inline_zero.dll", 0), ("bad_inline_neg.dll", -1) }) {
                byte[] b = (byte[])seedBytes.Clone();
                int patched = 0;
                for (int i = 0; i + needle.Length <= b.Length; i++) {
                    bool eq = true;
                    for (int k = 0; k < needle.Length; k++) if (b[i + k] != needle[k]) { eq = false; break; }
                    if (eq) {
                        Array.Copy(BitConverter.GetBytes(newLen), 0, b, i + 3, 4);
                        patched++;
                    }
                }
                if (patched != 1) throw new Exception($"Expected 1 InlineArray blob patch for {fname}, got {patched}");
                File.WriteAllBytes(Path.Combine(outDir, fname), b);
            }
        }

        // 5. bad_inline_helper_tamper.dll: patch 1 byte inside <PrivateImplementationDetails>::InlineArrayAsSpan
        {
            byte[] b = (byte[])seedBytes.Clone();
            int patched = 0;
            foreach (var mh in mr.MethodDefinitions) {
                var md = mr.GetMethodDefinition(mh);
                if (mr.GetString(md.Name) != "InlineArrayAsSpan") continue;
                int baseOff = RvaToFileOffset(pe, md.RelativeVirtualAddress);
                int headerSize = (b[baseOff] & 3) == 2 ? 1 : 12;
                b[baseOff + headerSize] = 0x00; // replace ldarg.0 (0x02) with nop (0x00)
                patched++;
            }
            if (patched != 1) throw new Exception($"Expected 1 InlineArrayAsSpan tamper, got {patched}");
            File.WriteAllBytes(Path.Combine(outDir, "bad_inline_helper_tamper.dll"), b);
        }

        // 6. bad_corelib_lock_tamper.dll: patch 1 byte inside System.Threading.Lock::EnterScope in a copy of CoreLib
        {
            byte[] cb = File.ReadAllBytes(coreDll);
            using var cfs = File.OpenRead(coreDll);
            using var cpe = new PEReader(cfs);
            var cmr = cpe.GetMetadataReader();
            int patched = 0;
            foreach (var th in cmr.TypeDefinitions) {
                var td = cmr.GetTypeDefinition(th);
                if (cmr.GetString(td.Name) != "Lock" || cmr.GetString(td.Namespace) != "System.Threading") continue;
                foreach (var mh in td.GetMethods()) {
                    var md = cmr.GetMethodDefinition(mh);
                    if (cmr.GetString(md.Name) != "EnterScope") continue;
                    int baseOff = RvaToFileOffset(cpe, md.RelativeVirtualAddress);
                    int headerSize = (cb[baseOff] & 3) == 2 ? 1 : 12;
                    cb[baseOff + headerSize] = 0x00; // replace ldarg.0 with nop (0x00)
                    patched++;
                }
            }
            if (patched != 1) throw new Exception($"Expected 1 CoreLib Lock::EnterScope tamper, got {patched}");
            File.WriteAllBytes(Path.Combine(outDir, "bad_corelib_lock_tamper.dll"), cb);
        }
        Console.WriteLine("MUTATOR OK");
    }
}
""",
        encoding="utf-8",
    )
    mut_out = mut_dir / "out"
    compile_cs(mut_dir / "Mutator.cs", mut_out / "Mutator.dll", exe=True)
    run(["dotnet", str(mut_out / "Mutator.dll"), str(seed_dll), str(corelib), str(tdir)])

    return {
        "box_refstruct": (tdir / "bad_box_refstruct.dll", "NegSeed", "BoxTarget", 3, "-", "-"),
        "newarr_refstruct": (tdir / "bad_newarr_refstruct.dll", "NegSeed", "NewArrTarget", 3, "-", "-"),
        "generic_no_allows": (tdir / "bad_generic_no_allows.dll", "NegSeed", "CallAllowsRef", 5, "-", "-"),
        "inline_len_zero": (tdir / "bad_inline_zero.dll", "NegSeed", "UseBuf", 3, "-", "-"),
        "inline_len_neg": (tdir / "bad_inline_neg.dll", "NegSeed", "UseBuf", 3, "-", "-"),
        "inline_helper_tamper": (tdir / "bad_inline_helper_tamper.dll", "NegSeed", "UseBuf", 5, "-", "-"),
        "lock_corelib_tamper": (release_dll, "CSharp14NextMatrix", "G5_LockStatementAndReentrancy", 5,
                                str(tdir / "bad_corelib_lock_tamper.dll"), "default"),
        "lock_missing_facade": (release_dll, "CSharp14NextMatrix", "G5_LockStatementAndReentrancy", 5,
                                "default", "none"),
    }


def check_audit_for_lock(audit_path: pathlib.Path, compat_path: pathlib.Path | None = None) -> dict[str, int]:
    lines = audit_path.read_text(encoding="utf-8").splitlines()
    lock_enter = 0
    lock_return = 0
    lock_unwind = 0
    lock_service = 0
    lock_throw = 0
    legacy_sync_hits = 0
    seen_lock_methods: set[str] = set()
    for line in lines:
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) == 9 and "G5_Lock" in parts[0] and parts[7].startswith("System.Threading.Lock"):
            callee = parts[7]
            ev = parts[8]
            if ev == "enter":
                lock_enter += 1
                seen_lock_methods.add(callee)
            elif ev == "return":
                lock_return += 1
            elif ev == "unwind":
                lock_unwind += 1
            elif ev == "service":
                lock_service += 1
            elif ev == "throw":
                lock_throw += 1
    if compat_path is not None and compat_path.exists():
        for line in compat_path.read_text(encoding="utf-8").splitlines():
            if "G5_Lock" in line and "\t10131\t" in line:
                legacy_sync_hits += 1
    return {
        "lock_enter": lock_enter,
        "lock_return": lock_return,
        "lock_unwind": lock_unwind,
        "lock_service": lock_service,
        "lock_throw": lock_throw,
        "legacy_sync_hits": legacy_sync_hits,
        "distinct_lock_methods": len(seen_lock_methods),
    }


def main():
    global WORK, DOTNET
    if not __debug__:
        raise RuntimeError("verification requires Python assertions")
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=pathlib.Path, required=True)
    parser.add_argument("--library", type=pathlib.Path, required=True)
    parser.add_argument("--runtime", type=pathlib.Path, required=True)
    parser.add_argument("--out", type=pathlib.Path, required=True)
    parser.add_argument("--baseline", type=pathlib.Path)
    parser.add_argument("--preflight", action="store_true")
    opts = parser.parse_args()
    WORK = opts.out.resolve()
    WORK.mkdir(parents=True, exist_ok=False)
    bin_dir = opts.hosts.resolve()
    runtime_dir = opts.runtime.resolve()
    if runtime_dir.name != "10.0.14":
        raise ValueError("Expected pinned .NET 10.0.14")
    DOTNET = runtime_dir.parents[2]
    corelib = runtime_dir / "System.Private.CoreLib.dll"
    sys_runtime = runtime_dir / "System.Runtime.dll"
    print(f"work={WORK}, hosts={bin_dir}")
    rel_dll = build_matrix("Release", WORK / "matrix_Release")
    dbg_dll = build_matrix("Debug", WORK / "matrix_Debug")
    oracle_rel = compute_oracle(rel_dll, "Release")
    oracle_dbg = compute_oracle(dbg_dll, "Debug")
    assert oracle_rel == oracle_dbg, (oracle_rel, oracle_dbg)
    cases_tsv = WORK / "cases.tsv"
    write_cases_tsv(cases_tsv, METHODS, oracle_rel)
    print(f".NET 10.0.14 oracles agree on {len(METHODS)} methods × 5 inputs")
    if opts.baseline:
        raw = WORK / "baseline_raw.tsv"
        audit = WORK / "baseline_audit.tsv"
        p = run_host(opts.baseline / "bcl_audit_host.exe", rel_dll, cases_tsv, raw, audit, [corelib, sys_runtime])
        failures = set(re.findall(r"^(CSharp14NextMatrix::G\w+)\s+", p.stderr, flags=re.M))
        print(f"baseline failed {len(failures)} methods: {sorted(failures)}")
        assert p.returncode == 1 and len(failures) >= 6, p.stderr
        assert check_audit_for_lock(audit, raw)["lock_enter"] == 0
    if opts.preflight:
        for name, dll in [("Release", rel_dll), ("Debug", dbg_dll)]:
            p = run_host(bin_dir / "bcl_audit_host.exe", dll, cases_tsv,
                         WORK / (name + ".tsv"), WORK / (name + "_audit.tsv"), [corelib, sys_runtime])
            print(p.stdout, p.stderr[:2600])
            if p.returncode:
                return p.returncode
        return 0

    for cfg, dll in [("Release", rel_dll), ("Debug", dbg_dll)]:
        audit = WORK / (cfg + "_audit.tsv")
        raw = WORK / (cfg + "_audit_raw.tsv")
        compat = WORK / (cfg + "_compat.tsv")
        for name, trace, events in [
            ("priority_plain", WORK / (cfg + "_plain.tsv"), None),
            ("bcl_audit_host", raw, audit),
            ("compat_priority", compat, None),
        ]:
            positive(bin_dir / (name + ".exe"), dll, cases_tsv, trace, events, [corelib, sys_runtime], METHODS)
        stats = check_audit_for_lock(audit, compat)
        assert stats["lock_enter"] > 0 and stats["lock_enter"] == stats["lock_return"] + stats["lock_unwind"], stats
        assert stats["legacy_sync_hits"] == 0 and check_audit_for_lock(audit, raw)["legacy_sync_hits"] == 0
        print(f"{cfg}: three hosts × 17 methods × 5 inputs passed, Lock audit {stats}")

    bare = WORK / "bare.tsv"
    write_cases_tsv(bare, METHODS[-3:-1], oracle_rel)
    bare_dll = WORK / "matrix_Bare" / rel_dll.name
    compile_cs(ROOT / "CSharp14NextMatrix.cs", bare_dll, bare_lock=True)
    assert compute_oracle(bare_dll, "Bare") == oracle_rel
    positive(bin_dir / "priority_plain.exe", bare_dll, bare, WORK / "bare_raw.tsv", None, [], METHODS[-3:-1])
    print("downgrade checks", build_downgrade_checks())
    fixtures = build_tamper_fixtures(rel_dll, corelib)
    rec_key = METHODS[-3]
    g5_one = WORK / "g5_one.tsv"
    write_cases_tsv(g5_one, [rec_key], oracle_rel)
    for label in ("lock_corelib_tamper", "lock_missing_facade"):
        dll, _, _, status, acore, afacade = fixtures[label]
        loads = [corelib if acore == "default" else pathlib.Path(acore)]
        if afacade != "none":
            loads.append(sys_runtime if afacade == "default" else pathlib.Path(afacade))
        raw = WORK / (label + ".tsv")
        audit = WORK / (label + "_audit.tsv")
        negative(bin_dir / "bcl_audit_host.exe", dll, g5_one, raw, audit, loads, status)
        stats = check_audit_for_lock(audit, raw)
        assert stats["lock_enter"] == stats["legacy_sync_hits"] == 0, stats

    rec_exe = WORK / "cs14_z838_recovery.exe"
    run(["cl.exe", "/nologo", "/W4", "/WX", "/utf-8", "/O2", "/MD", "/DNDEBUG",
         "/D_CRT_SECURE_NO_WARNINGS", f"/I{ROOT.parents[2] / 'docs/contracts'}",
         f"/Fe{rec_exe}", str(ROOT / "cs14_z838_recovery.c"), str(opts.library.resolve()),
         "bcrypt.lib", "/link", "/WX"], cwd=WORK)
    cmd = [str(rec_exe), str(corelib), str(sys_runtime), str(rel_dll), *rec_key, *map(str, oracle_rel[rec_key])]
    for label, (dll, tn, mn, status, ac, af) in fixtures.items():
        cmd.extend([label, str(status), str(dll), tn, mn, ac, af])
    print(run(cmd).stdout)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
