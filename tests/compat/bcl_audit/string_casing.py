"""Verify System.String invariant casing and StringComparison on original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/string_casing.py --hosts HOSTS --out NEW [--baseline-hosts BASE]
Uses the pinned Windows x64 .NET SDK 10.0.403 and .NET 10.0.14 CoreLib.
Verifies oracle invariance (INV=0 == INV=1), baseline reproduction (optional),
dual-host differential behavior (priority_plain + bcl_audit_host), forward & reversed
dependency order, balanced CoreLib audit trace across all 17 roots and nested helpers,
zero forbidden legacy dispatches, bare-load standalone compatibility, refusal matrix
(missing/duplicate/tampered deps -> status 5 with 0 trace), and same-context recovery.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [
    str(ROOT / "tests/compat/bcl_audit"),
    str(ROOT / "tools/compat/bcl_audit"),
    str(ROOT / "tools/compat/coverage"),
]
from decimal_cases import CORE, IMAGES, digest
from joint_pe import Image
from migration import require
from string_char_edges import invoke
from sum_il import PATCH, SDK, check_files


ROOTS = {
    "06000A49": ("ToLowerInvariant", "20000e"),
    "06000A4C": ("ToUpperInvariant", "20000e"),
    "06000986": ("Equals", "2002020e118770"),
    "06000988": ("Equals", "0003020e0e118770"),
    "06000973": ("Compare", "0003080e0e118770"),
    "0600097A": ("Compare", "0006080e080e0808118770"),
    "06000997": ("StartsWith", "2002020e118770"),
    "06000981": ("EndsWith", "2002020e118770"),
    "06000A5D": ("Contains", "2002020e118770"),
    "06000A5F": ("Contains", "20020203118770"),
    "06000A62": ("IndexOf", "20020803118770"),
    "06000A6B": ("IndexOf", "2002080e118770"),
    "06000A6C": ("IndexOf", "2003080e08118770"),
    "06000A6D": ("IndexOf", "2004080e0808118770"),
    "06000A77": ("LastIndexOf", "2002080e118770"),
    "06000A78": ("LastIndexOf", "2003080e08118770"),
    "06000A79": ("LastIndexOf", "2004080e0808118770"),
}

REQUIRED_NESTED = {
    "060038A7": "System.Globalization.TextInfo::ToLower",
    "060038B2": "System.Globalization.TextInfo::ToUpper",
    "060036E3": "System.Globalization.InvariantModeCasing::ToLower",
    "060036E4": "System.Globalization.InvariantModeCasing::ToUpper",
    "060036E5": "System.Globalization.InvariantModeCasing::ToUpper",
    "060036E6": "System.Globalization.InvariantModeCasing::ToLower",
    "060036E7": "System.Globalization.InvariantModeCasing::GetScalar",
    "060036E8": "System.Globalization.InvariantModeCasing::CompareStringIgnoreCase",
    "060036E9": "System.Globalization.InvariantModeCasing::IndexOfIgnoreCase",
    "060036EA": "System.Globalization.InvariantModeCasing::LastIndexOfIgnoreCase",
    "0600385E": "System.Globalization.SurrogateCasing::ToUpper",
    "0600385F": "System.Globalization.SurrogateCasing::ToLower",
    "06003860": "System.Globalization.SurrogateCasing::Equal",
    "06003385": "System.Globalization.CharUnicodeInfo::ToUpper",
    "06003386": "System.Globalization.CharUnicodeInfo::ToUpper",
    "06003387": "System.Globalization.CharUnicodeInfo::ToLower",
    "06003388": "System.Globalization.CharUnicodeInfo::ToLower",
    "06003390": "System.Globalization.CharUnicodeInfo::GetCategoryCasingTableOffsetNoBoundsChecks",
    "060037E6": "System.Globalization.Ordinal::CompareStringIgnoreCase",
    "060037E7": "System.Globalization.Ordinal::CompareStringIgnoreCaseNonAscii",
    "060037E9": "System.Globalization.Ordinal::EqualsIgnoreCase",
    "060037EA": "System.Globalization.Ordinal::EqualsIgnoreCase_Scalar",
    "060037EB": "System.Globalization.Ordinal::IndexOf",
    "060037EC": "System.Globalization.Ordinal::IndexOfOrdinalIgnoreCase",
    "060037ED": "System.Globalization.Ordinal::LastIndexOfOrdinalIgnoreCase",
    "060033F0": "System.Globalization.CompareInfo::LastIndexOf",
    "060033F1": "System.Globalization.CompareInfo::LastIndexOf",
    "0600096D": "System.String::EqualsHelper",
    "0600096E": "System.String::CompareOrdinalHelper",
    "06000970": "System.String::CompareOrdinalHelper",
    "06000A63": "System.String::IndexOfCharOrdinalIgnoreCase",
    "06000966": "System.String::FastAllocateString",
    "06001EAE": "System.SpanHelpers::IndexOf",
    "06001EAF": "System.SpanHelpers::LastIndexOf",
    "06001EB0": "System.SpanHelpers::SequenceCompareTo",
    "06001E9E": "System.SpanHelpers::SequenceEqual",
    "06001EAB": "System.SpanHelpers::Memmove",
}

LEGACY_FORBIDDEN = {
    "1001D", "1001E", "1002B", "1002C", "1003C", "1003D",
    "1003E", "1003F", "10065", "1006D", "1006E",
}


def prepare(dotnet, source, out):
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "StringCasing.dll"
    cfg = {
        "runtimeOptions": {
            "tfm": "net10.0",
            "rollForward": "Disable",
            "framework": {"name": "Microsoft.NETCore.App", "version": PATCH},
        }
    }
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    shutil.copyfile(source, out / "StringCasing.cs")
    subprocess.run(
        [
            dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig",
            "-optimize+", "-warnaserror+", "-deterministic+", "-out:" + caller.name,
            *["-r:" + str(ref) for ref in sorted(refs.glob("*.dll"))],
            "StringCasing.cs",
        ],
        cwd=out,
        check=True,
        timeout=150,
    )
    outputs = []
    for inv in ("0", "1"):
        env = os.environ.copy()
        env["DOTNET_SYSTEM_GLOBALIZATION_INVARIANT"] = inv
        res = subprocess.run([dotnet, caller], cwd=out, env=env, capture_output=True, text=True, check=True, timeout=90)
        outputs.append(res.stdout.replace("\r\n", "\n"))
    require(outputs[0] == outputs[1], "oracle output differed between INV=0 and INV=1")
    oracle = out / "oracle.tsv"
    oracle.write_text(outputs[0], encoding="utf-8")
    rows = [row.split("\t") for row in oracle.read_text(encoding="ascii").splitlines()]
    require(len(rows) == 9 and all(len(row) == 7 and row[0] == "Entry" for row in rows), "oracle row count")
    return caller, oracle


def check_baseline(base_hosts, out, caller, images, oracle):
    rc, stdout, stderr, files = invoke(base_hosts, out, caller, images, "baseline", oracle)
    require(rc == 1, f"baseline unexpectedly passed: rc={rc} stdout={stdout!r}")
    events = [line.split("\t") for line in files[1].read_text(encoding="utf-8").splitlines()]
    target_frames = [ev for ev in events if ev[6] in ROOTS]
    require(not target_frames, f"baseline unexpectedly emitted target CoreLib frames: {len(target_frames)}")
    dispatch = [line.split("\t") for line in files[0].read_text(encoding="utf-8").splitlines()]
    seen_legacy = sorted({row[2] for row in dispatch if row[2] in LEGACY_FORBIDDEN})
    require(len(seen_legacy) == len(LEGACY_FORBIDDEN),
            f"baseline did not hit all 11 legacy dispatches: {seen_legacy}")
    print(f"baseline reproduction OK: rc=1, 0 target CoreLib frames, {len(seen_legacy)}/11 legacy dispatches")


def check_trace(app, core, files):
    dispatch, events = [
        [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
        for path in files
    ]
    bad = [row for row in dispatch if row[2] in LEGACY_FORBIDDEN]
    require(not bad, f"legacy String casing/comparison native dispatch found: {bad[:5]}")

    roots, nested = Counter(), Counter()
    stack = []
    for row in events:
        if len(row) == 8 and not stack and row[1] == app.sha and row[6] not in ROOTS:
            continue  # independent scalar LinkedGraph call (e.g. Math.Sign) outside our roots
        require(len(row) == 9, f"unexpected managed trace columns: {row}")
        entry, source, caller, label, member, destination, token, symbol, event = row
        if source != CORE and token not in ROOTS:
            continue
        if source == CORE and not stack:
            continue
        require(source in (app.sha, CORE) and destination == CORE, "unexpected image identity")
        owner = app if source == app.sha else core
        _, ref = owner.site(caller, label, member)
        method = core.method(token)
        require(symbol == method.full_name and event in ("enter", "return", "unwind", "service"), symbol)
        key = (entry, source, caller, label, member, token)
        if source == app.sha:
            name, signature = ROOTS[token]
            require(
                ref[0] == name and symbol == "System.String::" + name and
                method.signature.hex() == signature,
                f"wrong root {token} {ref}",
            )
            roots[token, event] += 1
        else:
            if event in ("enter", "service"):
                require(stack and stack[-1][-1] == caller, "incorrect managed parent " + symbol)
            nested[token, event] += 1
        if event == "enter":
            require(method.ordinary_il(), "non-IL target " + symbol)
            stack.append(key)
        elif event != "service":
            require(stack and stack.pop() == key, "mismatched managed exit")
    require(not stack, "unterminated managed call")

    for token, (name, _) in ROOTS.items():
        ent = roots[token, "enter"]
        ret = roots[token, "return"]
        unw = roots[token, "unwind"]
        require(ent > 0 and ent == ret + unw,
                f"root trace mismatch for {token} {name}: enter={ent} return={ret} unwind={unw}")

    for token, symbol in REQUIRED_NESTED.items():
        ent = nested[token, "enter"]
        ret = nested[token, "return"]
        unw = nested[token, "unwind"]
        require(core.method(token).full_name == symbol and ent > 0 and ent == ret + unw,
                f"nested trace mismatch for {token} {symbol}: enter={ent} return={ret} unwind={unw}")

    allocator = core.method("06000965")
    require(
        allocator.impl == 0x1000 and not allocator.rva and
        nested["06000965", "service"] > 0 and not nested["06000965", "enter"],
        "wrong FastAllocateString service boundary",
    )
    total_root_calls = sum(roots[t, "enter"] for t in ROOTS)
    total_unwinds = sum(roots[t, "unwind"] for t in ROOTS)
    return total_root_calls, total_unwinds


def check_bare_load(hosts, out, caller, oracle):
    bare_methods = {
        "UpperLower", "EqualsBasic", "CompareBasic", "StartsEnds",
        "ContainsSearch", "LastIndexSearch", "GcRooting",
    }
    bare_oracle = out / "bare.tsv"
    lines = [
        line for line in oracle.read_text(encoding="ascii").splitlines(True)
        if line.split("\t")[1] in bare_methods
    ]
    bare_oracle.write_text("".join(lines), encoding="ascii")
    rc, stdout, stderr, files = invoke(hosts, out, caller, [], "bare", bare_oracle)
    require(rc == 0 and not stderr and b"methods=7 rows=35 exceptions=0" in stdout,
            f"bare-load compatibility failed: rc={rc} stderr={stderr!r}")
    require(files[1].stat().st_size == 0, "bare-load unexpectedly emitted managed trace")


def patch_method(out, name, source, core, token, offset, value):
    m = core.method(token)
    pos = core.offset(m.rva)
    data = bytearray(source.read_bytes())
    hdr = data[pos] & 3
    code_pos = pos + (1 if hdr == 2 else (data[pos + 1] >> 4) * 4)
    require(
        bytes(data[code_pos:code_pos + len(m.code)]) == m.code and data[code_pos + offset] != value,
        f"{name} method IL drift at {token}",
    )
    data[code_pos + offset] = value
    target = out / name / source.name
    target.parent.mkdir()
    target.write_bytes(data)
    return target


def check_refusals_and_recovery(hosts, out, caller, oracle, images, core):
    def one_row(method_name):
        p = out / f"row_{method_name}.tsv"
        if not p.is_file():
            p.write_bytes(next(
                line for line in oracle.read_bytes().splitlines(True)
                if line.startswith(f"Entry\t{method_name}\t".encode())
            ))
        return p

    # 1. Missing CoreLib (System.Runtime alone) -> status 5, 0 trace
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0]], "missing_core", one_row("UpperLower"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"missing_core refusal failed: rc={rc} stderr={stderr!r}",
    )

    # 2. Missing System.Runtime (CoreLib alone) -> status 5, 0 trace
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[1]], "missing_runtime", one_row("UpperLower"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"missing_runtime refusal failed: rc={rc} stderr={stderr!r}",
    )

    # 3. Duplicate CoreLib -> clean refusal, 0 trace
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], images[1], images[1]], "dup_core", one_row("UpperLower"))
    require(rc == 1 and b"PASS " not in stdout and all(f.stat().st_size == 0 for f in files),
            f"dup_core refusal failed: rc={rc} stderr={stderr!r}")

    # 4. Tampered GlobalizationMode+Settings.get_Invariant (ldsfld wrong FieldDef token) -> status 5, 0 trace
    img_glob = patch_method(out, "tamper_glob", images[1], core, "06003613", 1, 0x36)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img_glob], "tamper_glob", one_row("UpperLower"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"tamper_glob refusal failed: {stderr!r}",
    )

    # 5. Tampered Vector128.get_IsHardwareAccelerated (call wrong MethodDef token) -> status 5, 0 trace
    img_vec = patch_method(out, "tamper_vec128", images[1], core, "06004F37", 1, 0x38)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img_vec], "tamper_vec128", one_row("ContainsSearch"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"tamper_vec128 refusal failed: {stderr!r}",
    )

    # 6. Tampered PackedSpanHelpers.get_PackedIndexOfIsSupported (call wrong MethodDef token) -> status 5, 0 trace
    img_pack = patch_method(out, "tamper_packed", images[1], core, "06001F22", 1, 0xA2)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img_pack], "tamper_packed", one_row("ContainsSearch"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"tamper_packed refusal failed: {stderr!r}",
    )

    # 7. Tampered CharUnicodeInfo.get_UppercaseValues FieldRVA op (ldsflda 0x7f -> ldsfld 0x7e) -> status 5, 0 trace
    img_cui = patch_method(out, "tamper_cui", images[1], core, "06003396", 0, 0x7E)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img_cui], "tamper_cui", one_row("UpperLower"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"tamper_cui refusal failed: {stderr!r}",
    )

    # 8. Tampered TextInfo.ToUpper branch (brfalse.s 0x2c -> brtrue.s 0x2d at IL_0010 exposes ChangeCaseCommon) -> status 5, 0 trace
    img_ti = patch_method(out, "tamper_textinfo", images[1], core, "060038B2", 0x10, 0x2D)
    rc, stdout, stderr, files = invoke(hosts, out, caller, [images[0], img_ti], "tamper_textinfo", one_row("UpperLower"))
    require(
        rc == 1 and b"PASS " not in stdout and
        stderr.count(b"actual=-2147483648 status=5") == 5 and
        all(f.stat().st_size == 0 for f in files),
        f"tamper_textinfo refusal failed: {stderr!r}",
    )

    # 9. Same-context recovery: run exception-heavy + GcRooting + full oracle cleanly in one context.
    rec_oracle = out / "recovery.tsv"
    raw_lines = oracle.read_text(encoding="ascii").splitlines(True)
    # Run errors first, then all positive methods, then errors again, then GcRooting in one host invocation.
    err_lines = [l for l in raw_lines if l.split("\t")[1].startswith("Errors")]
    pos_lines = [l for l in raw_lines if not l.split("\t")[1].startswith("Errors")]
    gc_lines = [line for line in pos_lines if line.split("\t")[1] == "GcRooting"]
    require((len(err_lines), len(pos_lines), len(gc_lines)) == (2, 7, 1), "incomplete recovery inputs")
    rec_oracle.write_text("".join(err_lines + pos_lines + err_lines + gc_lines), encoding="ascii")
    rc, stdout, stderr, _ = invoke(hosts, out, caller, images, "recovery", rec_oracle)
    require(rc == 0 and not stderr and b"methods=12 rows=60 exceptions=0" in stdout,
            f"same-context recovery failed: rc={rc} stderr={stderr!r}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline-hosts", type=Path, default=None)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringCasing.cs.in"))
    options = parser.parse_args()
    hosts, out = options.hosts.resolve(), options.out.resolve()
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    check_files(runtime, IMAGES)
    images = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    caller, oracle = prepare(dotnet, options.source, out)

    if options.baseline_hosts:
        check_baseline(options.baseline_hosts.resolve(), out, caller, images, oracle)

    # Forward dependency order
    rc, stdout, stderr, files = invoke(hosts, out, caller, images, "linked", oracle)
    require(rc == 0 and not stderr and b"methods=9 rows=45 exceptions=0" in stdout,
            f"forward differential failed: rc={rc} stderr={stderr!r}")

    # Reversed dependency order (CoreLib before System.Runtime)
    rc_rev, stdout_rev, stderr_rev, files_rev = invoke(hosts, out, caller, [images[1], images[0]], "reverse", oracle)
    require(rc_rev == 0 and stdout_rev == stdout and not stderr_rev, "reverse load order differed")

    app, core = Image(caller, digest(caller)), Image(images[1], CORE)
    try:
        calls, unwinds = check_trace(app, core, files)
        calls_rev, unwinds_rev = check_trace(app, core, files_rev)
        require((calls, unwinds) == (calls_rev, unwinds_rev), "reverse trace differed")
        check_bare_load(hosts, out, caller, oracle)
        check_refusals_and_recovery(hosts, out, caller, oracle, images, core)
    finally:
        app.close()
        core.close()

    print(
        f"String casing & comparison IL OK, both hosts, 45 rows, 17/17 roots ({calls} calls, {unwinds} unwinds), "
        f"37 nested CoreLib bodies, bare-load OK, 8 refusals + recovery OK"
    )


if __name__ == "__main__":
    main()
