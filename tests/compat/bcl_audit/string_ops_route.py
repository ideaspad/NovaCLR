"""TASK-032 / TASK-054: Differential, provenance, refusal, direct-null & recovery audit
for String.Split (11 overloads), String.Join (6 string-sequence overloads), and
String.Concat (5 ReadOnlySpan<char>/string[]/ReadOnlySpan<string> overloads) executing
original .NET 10.0.14 System.Private.CoreLib.dll IL.

python -B tests/compat/bcl_audit/string_ops_route.py --hosts HOSTS --out NEW [--before OLD]
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
if not (REPO / "tests/compat/bcl_audit/decimal_cases.py").exists():
    REPO = Path(__file__).resolve().parents[3]
sys.path[:0] = [
    str(REPO / "tests/compat/bcl_audit"),
    str(REPO / "tools/compat/bcl_audit"),
    str(REPO / "tools/compat/coverage"),
]
from decimal_cases import CORE, IMAGES, digest
from joint_pe import Image
from migration import require
from sum_il import PATCH, SDK, check_files

SPLIT_ROOTS = {
    "06000A2D": "System.String::Split",
    "06000A2E": "System.String::Split",
    "06000A2F": "System.String::Split",
    "06000A30": "System.String::Split",
    "06000A31": "System.String::Split",
    "06000A32": "System.String::Split",
    "06000A33": "System.String::Split",
    "06000A35": "System.String::Split",
    "06000A36": "System.String::Split",
    "06000A37": "System.String::Split",
    "06000A38": "System.String::Split",
}
JOIN_ROOTS = {
    "06000A0A": "System.String::Join",
    "06000A0B": "System.String::Join",
    "06000A0C": "System.String::Join",
    "06000A0D": "System.String::Join",
    "06000A0E": "System.String::Join",
    "06000A0F": "System.String::Join",
}
CONCAT_ROOTS = {
    "060009F2": "System.String::Concat",
    "060009F3": "System.String::Concat",
    "060009F4": "System.String::Concat",
    "060009F6": "System.String::Concat",
    "060009F7": "System.String::Concat",
}
ALL_22_ROOTS = {**SPLIT_ROOTS, **JOIN_ROOTS, **CONCAT_ROOTS}

REQUIRED_NESTED = {
    "06000A81": "System.Type::GetTypeFromHandle",
    "06000966": "System.String::FastAllocateString",
    "0600036B": "System.Buffer::Memmove",
    "06001EAB": "System.SpanHelpers::Memmove",
    "06000A10": "System.String::JoinCore",
    "06000A1A": "System.String::JoinCore",
    "06000A34": "System.String::SplitInternal",
    "06000A39": "System.String::SplitInternal",
    "06000A3B": "System.String::SplitInternal",
    "06000A3C": "System.String::SplitWithoutPostProcessing",
    "06000A3D": "System.String::SplitWithPostProcessing",
    "06000A42": "System.String::CheckStringSplitOptions",
    "06000E3A": "System.Char::IsWhiteSpace",
    "06000E39": "System.Char::IsWhiteSpaceLatin1",
    "0600337F": "System.Globalization.CharUnicodeInfo::GetIsWhiteSpace",
    "06003B37": "System.Buffers.ProbabilisticMap::.ctor",
    "06003B38": "System.Buffers.ProbabilisticMap::SetCharBit",
    "06003B3B": "System.Buffers.ProbabilisticMap::Contains",
    "0600A4EF": "System.Collections.Generic.ValueListBuilder`1::Grow",
    "06001EAE": "System.SpanHelpers::IndexOf",
    "06001ED9": "System.SpanHelpers::NonPackedIndexOfValueType",
    "06001E9E": "System.SpanHelpers::SequenceEqual",
    "06002470": "System.ThrowHelper::ThrowArgumentException",
    "06002473": "System.ThrowHelper::ThrowArgumentNullException",
    "060024BD": "System.ThrowHelper::GetArgumentName",
    "060024BE": "System.ThrowHelper::GetResourceString",
    "06000CB1": "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
    "06000C99": "System.ArgumentNullException::ThrowIfNull",
}


def load_args(images):
    result = []
    for img in images:
        result.extend(["--load", str(img)])
    return result


def invoke_dual(hosts, out, caller, images, label, oracle):
    paths = [out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed")]
    results = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = paths if name == "bcl_audit_host" else []
        run = subprocess.run([hosts / (name + ".exe"), *load_args(images), caller, oracle, *extra],
                             cwd=out, capture_output=True, timeout=180)
        (out / f"{label}.{name}.log").write_bytes(run.stdout + run.stderr)
        results.append((run.returncode, run.stdout, run.stderr))
    require(results[0] == results[1], f"{label}: priority_plain and bcl_audit_host diverged")
    return (*results[0], paths)


def compile_cs(dotnet, source_path, out_dir, name):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    dll = out_dir / f"{name}.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    cs = out_dir / f"{name}.cs"
    if cs.resolve() != source_path.resolve():
        shutil.copyfile(source_path, cs)
    subprocess.run(
        [
            dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-nullable:enable", "-optimize+", "-warnaserror+", "-deterministic+", f"-out:{dll.name}",
            *[f"-r:{ref}" for ref in sorted(refs.glob("*.dll"))], cs.name,
        ],
        cwd=out_dir, check=True, timeout=150,
    )
    oracle = out_dir / f"{name}.oracle.tsv"
    res = subprocess.run([dotnet, dll], cwd=out_dir, capture_output=True, check=True, timeout=90)
    oracle.write_bytes(res.stdout)
    return dll, oracle


def patch_bytes(out, name, source, pattern_hex, offset, value):
    data = source.read_bytes()
    orig = bytes.fromhex(pattern_hex)
    require(data.count(orig) == 1 and orig[offset] != value, f"{name}: pattern match drift")
    copy = bytearray(orig)
    copy[offset] = value
    target = out / name / source.name
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(data.replace(orig, bytes(copy)))
    return target


def verify_managed_trace(caller, core, files):
    app_sha = digest(caller)
    dispatch = [line.split("\t") for line in files[0].read_text(encoding="utf-8").splitlines()]
    events = [line.split("\t") for line in files[1].read_text(encoding="utf-8").splitlines()]

    # Zero legacy StringExtra (10042) or StringJoin (10054) dispatches.
    legacy = [r for r in dispatch if r[2] in ("10042", "10054")]
    require(not legacy, f"legacy StringExtra/StringJoin dispatch remained: {legacy[:3]}")

    roots = Counter()
    nested = Counter()
    throws = Counter()
    stack = []
    for row in events:
        entry, source, parent, label, operand, dest, token, symbol, event = row
        require(dest == CORE and source in (app_sha, CORE), f"unexpected image in {row}")
        if event == "enter":
            if source == app_sha:
                require(not stack, f"nested root enter {row}")
                if token in ALL_22_ROOTS:
                    require(symbol == ALL_22_ROOTS[token], f"wrong root symbol {row}")
                    roots[token, "enter"] += 1
            else:
                require(stack and stack[-1][6] == parent, f"broken parent chain {row} vs {stack[-1] if stack else None}")
                nested[token, "enter"] += 1
            stack.append(row)
        elif event in ("return", "unwind"):
            require(stack and stack[-1][:-1] == row[:-1], f"mismatched exit {row}")
            stack.pop()
            if source == app_sha and token in ALL_22_ROOTS:
                roots[token, event] += 1
            elif source == CORE:
                nested[token, event] += 1
        elif event == "service":
            require(stack and source == CORE and stack[-1][6] == parent, f"bad service parent {row}")
            nested[token, "service"] += 1
        elif event == "throw":
            require(stack and source == CORE and stack[-1][6] == parent, f"bad throw parent {row}")
            throws[token] += 1
        else:
            raise AssertionError(f"unexpected event {event}")

    require(not stack, f"unclosed frames: {stack}")

    # All 22 overloads MUST execute as CoreLib IL roots with balanced enter == return + unwind.
    for tok, sym in ALL_22_ROOTS.items():
        ent = roots[tok, "enter"]
        ret = roots[tok, "return"]
        unw = roots[tok, "unwind"]
        require(ent > 0 and ent == ret + unw, f"root {tok} {sym}: enter={ent} return={ret} unwind={unw}")
        require(core.method(tok).ordinary_il(), f"root {tok} not ordinary IL")

    # Verify all required CoreLib internal IL callees ran.
    for tok, sym in REQUIRED_NESTED.items():
        require(core.method(tok).full_name == sym, f"CoreLib drift on {tok}")
        require(nested[tok, "enter"] > 0, f"missing nested CoreLib IL execution: {tok} {sym}")

    # RuntimeTypeHandle.m_type is loaded by the managed body, including inside TypeHandleOf<T>.
    require(core.method("06000A81").ordinary_il() and
            nested["06000A81", "service"] == 0 and
            nested["06000A81", "enter"] == nested["06000A81", "return"],
            "GetTypeFromHandle bypassed its managed body or failed to return")

    # Verify FastAllocateString InternalCall service boundary matches FastAllocateString(IntPtr) IL calls.
    alloc = core.method("06000965")
    require(alloc.impl == 0x1000 and not alloc.rva, "FastAllocateString service drift")
    require(nested["06000965", "service"] == nested["06000966", "enter"] and
            nested["06000965", "enter"] == 0, "FastAllocateString boundary mismatch")
    require(sum(throws.values()) >= 45, f"expected >=45 CoreLib throw events, got {sum(throws.values())}")
    return len(dispatch), len(events), sum(roots[t, "enter"] for t in ALL_22_ROOTS), sum(throws.values())


def verify_direct_null(dotnet, hosts, out, images):
    src = out / "DirectNullSplit.cs"
    src.write_text(
        """using System;
public static class Entry {
    public static int DirectNull(int x) {
        string? s = x == 1234567 ? "a,b" : null;
        try {
            var parts = s!.Split(',', StringSplitOptions.None);
            return parts.Length;
        } catch (NullReferenceException) {
            return 77 + (x & 1);
        }
    }
    public static void Main() {
        int[] xs = { 0, 1, -1, int.MinValue, int.MaxValue };
        Console.WriteLine("Entry\\tDirectNull\\t" + string.Join("\\t", Array.ConvertAll(xs, DirectNull)));
    }
}
""",
        encoding="utf-8",
    )
    dll, oracle = compile_cs(dotnet, src, out, "DirectNullSplit")
    # Re-encode callvirt (0x6F) on String.Split to direct call (0x28) so CoreLib body runs on null!
    app = Image(dll, digest(dll))
    try:
        m = next(app.method(f"06{i:06X}") for i in range(1, app.counts[6] + 1)
                 if app.method(f"06{i:06X}").full_name == "Entry::DirectNull")
        il = bytearray(m.code)
        found = [i for i in range(len(il) - 4) if il[i] == 0x6F and il[i + 4] == 0x0A]
        require(len(found) == 1, f"expected 1 Split callvirt in DirectNull, found {found}")
        il[found[0]] = 0x28
        raw = dll.read_bytes()
        require(raw.count(m.code) == 1, "ambiguous DirectNull IL")
        direct = out / "direct_null" / dll.name
        direct.parent.mkdir(parents=True, exist_ok=True)
        direct.write_bytes(raw.replace(m.code, bytes(il)))
    finally:
        app.close()
    # Verify reference CLR matches oracle on direct call.
    ref_cfg = dll.with_suffix(".runtimeconfig.json")
    ref = subprocess.run([dotnet, "exec", "--fx-version", PATCH, "--runtimeconfig", ref_cfg, direct],
                         cwd=out, capture_output=True, check=True, timeout=90)
    require(ref.stdout == oracle.read_bytes(), "DirectNull CLR oracle mismatch")
    rc, stdout, stderr, files = invoke_dual(hosts, out, direct, images, "direct_null", oracle)
    require(rc == 0 and not stderr and b"PASS Entry::DirectNull 5" in stdout, "DirectNull host mismatch")
    events = [l.split("\t") for l in files[1].read_text(encoding="utf-8").splitlines()]
    # Must enter 06000A2D -> 06000A34 -> 060009E2, emit throw, and unwind cleanly 5 times!
    entered_split = sum(1 for r in events if r[6] == "06000A2D" and r[8] == "enter")
    unwound_split = sum(1 for r in events if r[6] == "06000A2D" and r[8] == "unwind")
    threw_inside = sum(1 for r in events if r[8] == "throw")
    require(entered_split == 5 and unwound_split == 5 and threw_inside == 5,
            f"DirectNull trace drift: enter={entered_split} unwind={unwound_split} throw={threw_inside}")
    print("PASS DirectNull call(0x28): 5/5 CoreLib Split enters -> throws -> nested unwinds on both hosts", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringOpsRoute.cs.in"))
    parser.add_argument("--before", type=Path)
    options = parser.parse_args()

    hosts = options.hosts.resolve()
    out = options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    facade, core_dll = runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"
    images = [facade, core_dll]

    caller, oracle = compile_cs(dotnet, options.source.resolve(), out, "StringOpsRoute")
    oracle_lines = oracle.read_text(encoding="ascii").splitlines()
    require(len(oracle_lines) == 15 and all(len(l.split("\t")) == 7 for l in oracle_lines), "oracle row count")
    print(f"Compiled {caller.name} sha256={digest(caller)} (15 methods, 75 rows)", flush=True)

    # 1. Baseline reproduction on --before (frozenNY19)
    if options.before:
        b_rc, b_out, b_err, b_files = invoke_dual(options.before.resolve(), out, caller, images, "baseline", oracle)
        require(b_rc == 1 and b"Entry::SplitExceptions" in b_err and b"Entry::JoinExceptions" in b_err and
                b"Entry::ConcatStringArrayAndSpan" in b_err, "expected baseline semantic failures")
        b_events = [l.split("\t") for l in b_files[1].read_text(encoding="utf-8").splitlines()]
        b_22 = [r for r in b_events if r[6] in ALL_22_ROOTS]
        require(len(b_22) == 0, f"expected 0 baseline CoreLib Split/Join/Concat events, got {len(b_22)}")
        print("PASS Baseline repro (frozenNY19): 3 failing exception methods + 0/22 CoreLib IL roots", flush=True)

    # 2. Positive forward [System.Runtime, CoreLib] & reverse [CoreLib, System.Runtime]
    core = Image(core_dll, CORE)
    try:
        rc, stdout, stderr, files = invoke_dual(hosts, out, caller, images, "loaded", oracle)
        require(rc == 0 and not stderr and b"NovaCLR priority methods=15 rows=75 exceptions=0" in stdout,
                f"loaded run failed: rc={rc}\n{stderr.decode('utf-8', 'ignore')[:500]}")
        d_cnt, m_cnt, r_cnt, t_cnt = verify_managed_trace(caller, core, files)
        print(f"PASS loaded [System.Runtime, CoreLib]: 15/15 (75/75), both hosts identical, "
              f"{r_cnt} root calls across all 22 overloads, {m_cnt} managed events, {t_cnt} throws, 0 legacy", flush=True)

        def app_dispatch(path):
            return [l for l in path.read_text(encoding="utf-8").splitlines()
                    if not l.startswith("System.SpanHelpers::Memmove\t")]

        r_rc, r_out, r_err, r_files = invoke_dual(hosts, out, caller, images[::-1], "reverse", oracle)
        require((r_rc, r_out, r_err) == (rc, stdout, stderr), "reverse order output differs")
        require(r_files[1].read_bytes() == files[1].read_bytes() and
                app_dispatch(r_files[0]) == app_dispatch(files[0]),
                "reverse order trace differs")
        print(f"PASS reverse [CoreLib, System.Runtime]: byte-identical output and managed trace ({m_cnt} events) on both hosts", flush=True)

        # 3. Bare-load standalone compatibility (no framework images) for non-Array.Empty / non-exception-detail methods
        bare_oracle = out / "bare.oracle.tsv"
        bare_skip = ("SplitExceptions", "JoinExceptions", "ConcatStringArrayAndSpan",
                     "SplitCharArray\t", "SplitStringArray\t", "JoinCharOverloads\t")
        bare_lines = [l for l in oracle_lines if not any(k in l for k in bare_skip)]
        require(len(bare_lines) == 9, f"bare oracle count {len(bare_lines)}")
        bare_oracle.write_text("\n".join(bare_lines) + "\n", encoding="ascii")
        s_rc, s_out, s_err, s_files = invoke_dual(hosts, out, caller, [], "standalone", bare_oracle)
        require(s_rc == 0 and not s_err and b"NovaCLR priority methods=9 rows=45 exceptions=0" in s_out,
                f"standalone bare-load regressed: rc={s_rc}\n{s_err.decode('utf-8', 'ignore')[:400]}")
        require(s_files[1].stat().st_size == 0, "standalone bare-load emitted managed IL events")
        print("PASS standalone bare-load ([]): 9/9 (45/45) preserved intact, 0 managed events", flush=True)

        # 4. Direct IL call (0x28) null receiver test
        verify_direct_null(dotnet, hosts, out, images)

        # 5. Fail-closed refusals (missing CoreLib, missing facade, duplicate CoreLib, tampered PKT, tampered IL, incomplete fill)
        probe_oracle = out / "probe.oracle.tsv"
        probe_lines = [l for l in oracle_lines if l.startswith(("Entry\tSplitCharNone\t", "Entry\tJoinCharOverloads\t",
                                                                "Entry\tConcatCharSpans\t"))]
        require(len(probe_lines) == 3, "probe oracle count")
        probe_oracle.write_text("\n".join(probe_lines) + "\n", encoding="ascii")

        for label, deps in (
            ("missing_core", [facade]),
            ("missing_facade", [core_dll]),
            ("duplicate_core", [facade, core_dll, core_dll]),
        ):
            rc_n, out_n, err_n, f_n = invoke_dual(hosts, out, caller, deps, label, probe_oracle)
            require(rc_n == 1 and b"PASS " not in out_n and err_n.count(b"status=5") == 15,
                    f"{label} refusal drift: rc={rc_n}\n{err_n.decode('utf-8', 'ignore')[:400]}")
            require(f_n[1].stat().st_size == 0, f"{label} executed managed IL before refusal")
            print(f"PASS refusal {label}: 15/15 pre-exec status=5 refusals, 0 managed events", flush=True)

        # Tampered caller PublicKeyToken
        bad_pkt = patch_bytes(out, "wrong_pkt", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
        rc_p, out_p, err_p, f_p = invoke_dual(hosts, out, bad_pkt, images, "wrong_pkt", probe_oracle)
        require(rc_p == 1 and b"PASS " not in out_p and err_p.count(b"status=5") == 15 and f_p[1].stat().st_size == 0,
                "wrong_pkt refusal failed")
        print("PASS refusal wrong_pkt: 15/15 pre-exec status=5 refusals, 0 managed events", flush=True)

        # Tampered CoreLib IL: inject nop (0x00) in SplitInternal (06000A34) and JoinCore (06000A1A)
        split_probe = out / "split_probe.tsv"
        split_probe.write_text(probe_lines[0] + "\n", encoding="ascii")
        bad_split = patch_bytes(out, "tampered_split", core_dll, core.method("06000A34").code.hex(), 0, 0x00)
        rc_s, out_s, err_s, f_s = invoke_dual(hosts, out, caller, [facade, bad_split], "tampered_split", split_probe)
        require(rc_s == 1 and b"PASS " not in out_s and err_s.count(b"status=5") == 5 and
                b"unexpected nop" in err_s and f_s[1].stat().st_size == 0, "tampered_split refusal failed")
        print("PASS refusal tampered_split (nop in 06000A34): 5/5 pre-exec status=5, 0 managed events", flush=True)

        join_probe = out / "join_probe.tsv"
        join_probe.write_text(probe_lines[1] + "\n", encoding="ascii")
        bad_join = patch_bytes(out, "tampered_join", core_dll, core.method("06000A1A").code.hex(), 7, 0x00)
        rc_j, out_j, err_j, f_j = invoke_dual(hosts, out, caller, [facade, bad_join], "tampered_join", join_probe)
        require(rc_j == 1 and b"PASS " not in out_j and err_j.count(b"status=5") == 5 and
                b"unexpected nop" in err_j and f_j[1].stat().st_size == 0, "tampered_join refusal failed")
        print("PASS refusal tampered_join (nop in 06000A1A): 5/5 pre-exec status=5, 0 managed events", flush=True)

        # Incomplete string construction check: mutate CopyStringContent (060009E7) length -> 0 (0x16) so
        # JoinCore leaves unwritten chars in PendingString -> must fail with status=3 incomplete string construction!
        copy_il = core.method("060009E7").code.hex()
        # CopyStringContent IL: ... IL_0012: ldarg.2 (04) IL_0013: callvirt get_Length (6f e2 09 00 06) -> replace ldarg.1 (03) at offset 6?
        # Even cleaner: in JoinCore (06000A1A) or CopyStringContent (060009E7), replace 0x16 (ldc.i4.0) at a length site.
        # In CopyStringContent: 02 7c 83030004 03 28 c001002b 04 7c 83030004 04 6f e2090006 e0 28 c401002b 2a
        # Offset 6 is ldarg.1 (03), offset 18 is ldarg.2 (04). Patching byte 18 from 0x04 -> 0x03? No, byte 18 is receiver of get_Length.
        # Patch Concat(ROS<char>, ROS<char>) (060009F2) where second copy length is copied: let's patch CopyStringContent's
        # `ldarg.2; callvirt get_Length`? Wait: patch JoinCore's CopyStringContent or Concat's Memmove!
        # In 060009F2 (Concat(ROS<char>, ROS<char>)): IL has `ldarga.s 0; call get_Length; ldarga.s 1; call get_Length; add; ...`
        # If we patch 060009E7 byte 6 (ldarg.1 = 0x03 -> 0x16 = ldc.i4.0), CopyStringContent always writes at offset 0
        # instead of dst_offset, leaving tail chars of JoinCore's PendingString unwritten!
        require(bytes.fromhex(copy_il)[6] == 0x03, f"unexpected CopyStringContent byte 6: {copy_il}")
        bad_fill = patch_bytes(out, "incomplete_fill", core_dll, copy_il, 6, 0x16)
        rc_f, out_f, err_f, f_f = invoke_dual(hosts, out, caller, [facade, bad_fill], "incomplete_fill", join_probe)
        require(rc_f == 1 and b"PASS " not in out_f and err_f.count(b"status=3") == 5 and
                b"incomplete string construction" in err_f,
                f"incomplete_fill check failed: rc={rc_f}\n{err_f.decode('utf-8', 'ignore')[:400]}")
        print("PASS refusal incomplete_fill (mutated CopyStringContent): 5/5 status=3 incomplete string construction", flush=True)

        # 6. Restored run after all negatives (both hosts)
        rest_rc, rest_out, rest_err, rest_files = invoke_dual(hosts, out, caller, images, "restored", oracle)
        require((rest_rc, rest_out, rest_err) == (rc, stdout, stderr) and
                rest_files[1].read_bytes() == files[1].read_bytes() and
                app_dispatch(rest_files[0]) == app_dispatch(files[0]), "restored run mismatch")
        print("PASS restored [System.Runtime, CoreLib]: 15/15 (75/75) byte-identical on both hosts", flush=True)
    finally:
        core.close()

    print("ALL StringOpsRoute CHECKS PASSED", flush=True)


if __name__ == "__main__":
    main()
