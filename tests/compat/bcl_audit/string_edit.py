"""Check String.Replace(char,char), Replace(string,string), Insert(int,string), and CopyTo(int,char[],int,int) CoreLib IL.

python -B tests/compat/bcl_audit/string_edit.py --hosts HOSTS --out NEW [--baseline-hosts FROZEN]
Uses the Windows x64 SDK 10.0.403 and .NET 10.0.14 CoreLib pinned by the BCL audits.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from decimal_cases import CORE, IMAGES, digest
from migration import require
from string_char_edges import invoke, patch
from sum_il import PATCH, SDK, check_files
from joint_pe import Image

ROOTS = {
    "060009B7": ("CopyTo", "200401081d030808"),
    "06000A09": ("Insert", "20020e080e"),
    "06000A25": ("Replace", "20020e0303"),
    "06000A26": ("Replace", "20020e0e0e"),
}

LEGACY_DISPATCH = {"10021", "10022", "10031"}  # StringReplace, StringReplaceChar, StringInsert

REQUIRED_MANAGED = {
    "060009B7": "System.String::CopyTo",
    "06000A09": "System.String::Insert",
    "06000A25": "System.String::Replace",
    "06000A26": "System.String::Replace",
    "06000A27": "System.String::ReplaceHelper",
    "06000966": "System.String::FastAllocateString",
    "06000A60": "System.String::IndexOf",
    "060009B8": "System.String::CopyTo",
    "060009BC": "System.String::IsNullOrEmpty",
    "060009C1": "System.String::GetRawStringDataAsUInt16",
    "0600036B": "System.Buffer::Memmove",
    "06001EAB": "System.SpanHelpers::Memmove",
    "06001EAE": "System.SpanHelpers::IndexOf",
    "06001E9E": "System.SpanHelpers::SequenceEqual",
    "06001ED4": "System.SpanHelpers::IndexOfChar",
    "06001ED5": "System.SpanHelpers::NonPackedIndexOfChar",
    "06001ED6": "System.SpanHelpers::IndexOfValueType",
    "06001ED8": "System.SpanHelpers::IndexOfValueType",
    "06001ED9": "System.SpanHelpers::NonPackedIndexOfValueType",
    "06001EF6": "System.SpanHelpers::ReplaceValueType",
    "0600A2BE": "System.Collections.Generic.EqualityComparer`1::get_Default",
    "0600A2CD": "System.Collections.Generic.GenericEqualityComparer`1::Equals",
    "06002751": "System.UInt16::Equals",
    "0600A4E0": "System.Collections.Generic.ValueListBuilder`1::.ctor",
    "0600A4E2": "System.Collections.Generic.ValueListBuilder`1::get_Length",
    "0600A4E5": "System.Collections.Generic.ValueListBuilder`1::Append",
    "0600A4EB": "System.Collections.Generic.ValueListBuilder`1::AddWithResize",
    "0600A4EC": "System.Collections.Generic.ValueListBuilder`1::AsSpan",
    "0600A4EE": "System.Collections.Generic.ValueListBuilder`1::Dispose",
    "0600A4EF": "System.Collections.Generic.ValueListBuilder`1::Grow",
    "060039D8": "System.Buffers.ArrayPool`1::get_Shared",
    "06003A16": "System.Buffers.SharedArrayPool`1::Rent",
    "06003A17": "System.Buffers.SharedArrayPool`1::Return",
    "06003A1E": "System.Buffers.SharedArrayPoolThreadLocalArray::.ctor",
    "06003A2B": "System.Buffers.Utilities::SelectBucketIndex",
    "06003A2C": "System.Buffers.Utilities::GetMaxSizeForBucket",
    "06002CF8": "System.Numerics.BitOperations::Log2",
    "06002CFB": "System.Numerics.BitOperations::Log2SoftwareFallback",
    "06002CEB": "System.Numerics.BitOperations::get_Log2DeBruijn",
    "06000606": "System.GC::AllocateUninitializedArray",
    "06000615": "System.GC::<AllocateUninitializedArray>g__AllocateNewArrayWorker|77_0",
    "06009AFD": "System.Diagnostics.Tracing.EventSource::IsEnabled",
    "06000C90": "System.ArgumentException::ThrowIfNullOrEmpty",
    "06000C92": "System.ArgumentException::ThrowNullOrEmptyException",
    "06000C99": "System.ArgumentNullException::ThrowIfNull",
    "06000C9D": "System.ArgumentNullException::Throw",
    "06000CB1": "System.ArgumentOutOfRangeException::ThrowIfNegative",
    "06000CA8": "System.ArgumentOutOfRangeException::ThrowNegative",
    "06000CB5": "System.ArgumentOutOfRangeException::ThrowIfGreaterThan",
    "06000CAA": "System.ArgumentOutOfRangeException::ThrowGreater",
    "060016BB": "System.Int32::IsNegative",
    "0600165A": "System.Int32::CompareTo",
    "060027E0": "System.UInt32::CompareTo",
    "06001609": "System.Int16::System.Numerics.IEqualityOperators<System.Int16,System.Int16,System.Boolean>.op_Equality",
    "06001F16": "System.SpanHelpers+DontNegate`1::NegateIfNeeded",
    "06001F22": "System.PackedSpanHelpers::get_PackedIndexOfIsSupported",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "StringEdit.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "StringEdit.cs")
    subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                    "-warnaserror+", "-deterministic+", "-out:" + caller.name,
                    *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))], "StringEdit.cs"],
                   cwd=out, check=True, timeout=150)
    res = subprocess.run([dotnet, caller], cwd=out, capture_output=True, check=True, timeout=90)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(res.stdout)
    (out / "runtime.txt").write_bytes(res.stderr)
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 9 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    return caller, oracle


def check_baseline(baseline_hosts, out, caller, oracle, images):
    rc, stdout, stderr, files = invoke(baseline_hosts, out, caller, images, "baseline", oracle)
    require(rc == 1 and b"Entry::ReplaceErrors" in stderr and b"Entry::InsertErrors" in stderr and
            b"Entry::CopyToErrors" in stderr and b"Entry::CopyToEdge" in stderr,
            "baseline did not reproduce expected failures")
    managed = [line.split("\t") for line in files[1].read_text(encoding="utf-8").splitlines()]
    require(not any(row[6] in ROOTS for row in managed), "baseline unexpectedly executed target CoreLib IL")
    print("baseline reproduced expected mismatches and 0 target CoreLib frames", flush=True)


def check_trace(app, core, files):
    dispatch = [line.split("\t") for line in files[0].read_text(encoding="utf-8").splitlines()]
    events = [line.split("\t") for line in files[1].read_text(encoding="utf-8").splitlines()]
    require(not any(row[2] in LEGACY_DISPATCH for row in dispatch), "legacy string edit dispatch occurred")

    counts = Counter()
    root_counts = Counter()
    stack = []
    for entry, source, caller, label, member, destination, token, symbol, event in events:
        if event == "enter":
            if destination == CORE:
                require(core.method(token).ordinary_il(), "non-IL enter " + symbol)
            stack.append((entry, source, caller, label, member, token, symbol))
        elif event in ("return", "unwind"):
            require(stack and stack[-1] == (entry, source, caller, label, member, token, symbol),
                    f"mismatched managed exit {symbol} vs {stack[-1] if stack else None}")
            stack.pop()
        if destination == CORE:
            counts[token, event] += 1
            if source == app.sha and token in ROOTS:
                name, sig = ROOTS[token]
                _, ref = app.site(caller, label, member)
                require(ref == (name, sig, "") and core.method(token).signature.hex() == sig,
                        f"wrong root call site {token} {ref}")
                root_counts[token, event] += 1
    require(not stack, f"unterminated managed frames: {len(stack)}")

    for tok, sym in REQUIRED_MANAGED.items():
        require(core.method(tok).full_name == sym, f"CoreLib drift {tok}: {core.method(tok).full_name} != {sym}")
        require(counts[tok, "enter"] > 0, f"missing CoreLib IL enter for {tok} {sym}")
        require(counts[tok, "enter"] == counts[tok, "return"] + counts[tok, "unwind"],
                f"unbalanced {tok} {sym}")

    # Verify root unwinds happened on every error family and exact service boundaries fired.
    require(root_counts["060009B7", "enter"] == 20 and root_counts["060009B7", "unwind"] == 7,
            f"CopyTo root counts {root_counts['060009B7', 'enter']}/{root_counts['060009B7', 'unwind']}")
    require(root_counts["06000A09", "enter"] == 23 and root_counts["06000A09", "unwind"] == 3,
            f"Insert root counts {root_counts['06000A09', 'enter']}/{root_counts['06000A09', 'unwind']}")
    require(root_counts["06000A25", "enter"] == 22 and root_counts["06000A25", "unwind"] == 0,
            f"Replace(char) root counts {root_counts['06000A25', 'enter']}/{root_counts['06000A25', 'unwind']}")
    require(root_counts["06000A26", "enter"] == 46 and root_counts["06000A26", "unwind"] == 3,
            f"Replace(string) root counts {root_counts['06000A26', 'enter']}/{root_counts['06000A26', 'unwind']}")
    require(counts["06000A25", "enter"] > root_counts["06000A25", "enter"],
            "Replace(string,string) 1-to-1 path did not delegate to Replace(char,char)")
    require(counts["06000965", "service"] > 0 and counts["06000965", "enter"] == 0, "FastAllocateString service boundary")
    require(counts["060005CB", "service"] == 2 and counts["060005CB", "enter"] == 0, "GC.AllocateNewArray QCall boundary")
    return len(events), sum(v for (_, e), v in root_counts.items() if e == "enter")


def check_bare(hosts, out, caller, oracle):
    # Bare-load (no dependencies): standalone String.Replace/Insert/CopyTo fallback must remain intact.
    bare_rows = [ln for ln in oracle.read_bytes().splitlines(True)
                 if ln.split(b"\t")[1] in (b"ReplaceChar", b"ReplaceString", b"ReplaceMany",
                                            b"InsertBasic", b"CopyToBasic")]
    bare_oracle = out / "bare.tsv"
    bare_oracle.write_bytes(b"".join(bare_rows))
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [], "bare", bare_oracle)
    require(rc == 0 and not stderr and b"methods=5 rows=25 exceptions=0" in stdout,
            "bare-load standalone compatibility regressed")
    print("bare-load standalone 25/25 PASS on both hosts", flush=True)


def check_refusals(hosts, out, caller, oracle, images, core):
    one = lambda name: next(ln for ln in oracle.read_bytes().splitlines(True) if ln.startswith(f"Entry\t{name}\t".encode()))

    def expect_refuse(label, entry, deps, status, expect_empty_trace=True):
        sub = out / f"{label}.tsv"
        sub.write_bytes(one(entry))
        rc, stdout, stderr, files = invoke(hosts, out, caller, deps, label, sub)
        require(rc == 1 and b"PASS " not in stdout and stderr.count(f"Entry::{entry} input=".encode()) == 5 and
                stderr.count(f"actual=-2147483648 status={status}".encode()) == 5,
                f"{label} refusal mismatch:\n{stderr.decode('utf-8', 'replace')}")
        if expect_empty_trace:
            require(all(p.stat().st_size == 0 for p in files), f"{label} executed before refusal")
        print(f"refusal {label}: status={status} OK (both hosts)", flush=True)

    # Dependency refusals
    expect_refuse("missing_core", "ReplaceChar", [images[0]], 5)
    expect_refuse("missing_facade", "ReplaceChar", [images[1]], 5)
    expect_refuse("duplicate_core", "ReplaceChar", [images[0], images[1], images[1]], 5)

    # Tampered CoreLib refusals
    # 1. Flip Vector512 brfalse.s (0x2c -> 0x2d brtrue.s) in String.Replace(char, char) (06000A25) at IL_0070
    rep_char_hex = core.method("06000A25").code.hex()
    p_simd = patch(out, "tamper_simd_replace", images[1], rep_char_hex, 0x70, 0x2d)
    expect_refuse("tamper_simd_replace", "ReplaceChar", [images[0], p_simd], 5)

    # 2. Flip PackedSpanHelpers brfalse.s (0x2c -> 0x2d) in String.Replace(string, string) (06000A26) at IL_0069
    rep_str_hex = core.method("06000A26").code.hex()
    p_packed = patch(out, "tamper_packed_replace", images[1], rep_str_hex, 0x69, 0x2d)
    expect_refuse("tamper_packed_replace", "ReplaceString", [images[0], p_packed], 5)

    # 3. Tamper Vector128.get_IsHardwareAccelerated (06004F37) self-call -> ldc.i4.1; nop*4; ret
    vec128_body = bytes([((len(core.method("06004F37").code) << 2) | 2)]) + core.method("06004F37").code
    orig_core = images[1].read_bytes()
    require(orig_core.count(vec128_body) >= 1, "tamper_vec128 pattern drift")
    p_vec = out / "tamper_vec128" / images[1].name
    p_vec.parent.mkdir()
    p_vec.write_bytes(orig_core.replace(vec128_body, bytes([vec128_body[0], 0x17, 0x00, 0x00, 0x00, 0x00, 0x2a])))
    expect_refuse("tamper_vec128", "ReplaceChar", [images[0], p_vec], 5)

    # 4. Tamper String.CopyTo (060009B7) Buffer.Memmove MethodSpec token byte at IL_006E
    copy_hex = core.method("060009B7").code.hex()
    p_copy = patch(out, "tamper_copyto", images[1], copy_hex, 0x6e, 0xc5)
    expect_refuse("tamper_copyto", "CopyToBasic", [images[0], p_copy], 5)

    # 5. Tamper String.Insert (06000A09) to truncate 3rd Memmove count (IL_0083 ldloc.0 -> ldc.i4.0 / skip tail):
    # Replace `ldloc.0; ldarg.1; sub` (06 03 59) with `ldc.i4.0; nop; nop` (16 00 00) -> incomplete string construction!
    ins_bytes = bytearray(core.method("06000A09").code)
    require(bytes(ins_bytes[0x83:0x86]) == b"\x06\x03\x59", "Insert IL drift")
    orig_core = images[1].read_bytes()
    require(orig_core.count(bytes(ins_bytes)) == 1, "Insert pattern drift")
    mut_ins = bytearray(ins_bytes)
    mut_ins[0x83:0x86] = b"\x16\x00\x00"
    p_ins = out / "tamper_insert_incomplete" / images[1].name
    p_ins.parent.mkdir()
    p_ins.write_bytes(orig_core.replace(bytes(ins_bytes), bytes(mut_ins)))
    sub_ins = out / "tamper_insert_incomplete.tsv"
    sub_ins.write_bytes(one("InsertBasic"))
    rc, stdout, stderr, _ = invoke(hosts, out, caller, [images[0], p_ins], "tamper_insert_incomplete", sub_ins)
    # 4 of 5 rows have startIndex < s.Length (x=-1, int.MinValue, 0), wait: x=2147483647 has startIndex == s.Length (tail=0)
    # and x=1 has payload="" (fast return this). So 3 of 5 rows hit incomplete string construction!
    require(rc == 1 and stderr.count(b"incomplete string construction") == 3 and
            stderr.count(b"status=3") == 3,
            f"tamper_insert_incomplete mismatch:\n{stderr.decode('utf-8', 'replace')}")
    print("refusal tamper_insert_incomplete: status=3 incomplete string construction (3 rows) OK", flush=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline-hosts", type=Path, default=None)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringEdit.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, options.source, out)

    if options.baseline_hosts:
        check_baseline(options.baseline_hosts.resolve(), out, caller, oracle, images)

    # Positive forward order
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    require(rc == 0 and not stderr and b"methods=9 rows=45 exceptions=0" in stdout, "linked differential failed")
    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        ev_count, root_calls = check_trace(app, core, files)
        # Positive reverse dependency order (identical stdout/stderr & full CoreLib trace)
        rc_r, stdout_r, stderr_r, files_r = invoke(hosts, out, caller, [images[1], images[0]], "reverse", oracle)
        require(rc_r == 0 and stdout_r == stdout and stderr_r == stderr, "reverse order differential mismatch")
        _, root_calls_r = check_trace(app, core, files_r)
        require(root_calls_r == root_calls, "reverse order root call count mismatch")
        # Bare-load standalone fallback
        check_bare(hosts, out, caller, oracle)
        # Negative / refusal matrix
        check_refusals(hosts, out, caller, oracle, images, core)
        # Same-context recovery (identical stdout/stderr & full CoreLib trace)
        rc_rec, stdout_rec, stderr_rec, files_rec = invoke(hosts, out, caller, images, "recovery", oracle)
        require(rc_rec == 0 and stdout_rec == stdout and stderr_rec == stderr, "recovery differential mismatch")
        _, root_calls_rec = check_trace(app, core, files_rec)
        require(root_calls_rec == root_calls, "recovery root call count mismatch")
    finally:
        app.close()
        core.close()
    print(f"String edit IL OK: both hosts, 45 rows, {root_calls} root calls, {ev_count} balanced events, bare-load + 8 refusals + recovery PASS")


if __name__ == "__main__":
    main()
