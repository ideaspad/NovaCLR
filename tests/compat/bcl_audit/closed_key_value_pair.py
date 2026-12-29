"""Verify closed KeyValuePair<TKey, TValue> execution via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/closed_key_value_pair.py --hosts DIR --runtime FX --out NEW
Use --source FILE for a separate ClosedKeyValuePairCases.cs fixture.
"""
import argparse
from collections import Counter
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2] if (HERE.parents[2] / "tools/compat/bcl_audit").is_dir() else Path("F:/NovaCLR")
for extra in (HERE, REPO / "tests/compat/bcl_audit", REPO / "tools/compat/bcl_audit"):
    if extra.is_dir() and str(extra) not in sys.path:
        sys.path.insert(0, str(extra))

from decimal_cases import IMAGES, INPUTS, digest
from joint_pe import Image

SDK = "10.0.403"
RUNTIME = "10.0.14"
CASES = (
    "IntInt", "WidePairs", "NarrowSigned", "FloatDouble", "StringInt", "StringString",
    "ClassAndArray", "LocalEnum", "StructCopy", "NestedPair", "GenericHelpers", "ByRefPass",
    "ClosedIdentity", "GcLocalAndCopy", "GcStackAndArg", "GcBoxAndUnwind",
    "AliasDeconstruct", "FrameworkValues", "Control",
)

# Locked .NET 10.0.14 System.Private.CoreLib.dll MethodDef tokens:
TOK_CREATE = "0600A439"
TOK_CTOR = "0600A43B"
TOK_KEY = "0600A43C"
TOK_VALUE = "0600A43D"
TOK_DECONSTRUCT = "0600A43F"
KVP_TOKENS = {TOK_CREATE, TOK_CTOR, TOK_KEY, TOK_VALUE, TOK_DECONSTRUCT}


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def run_cmd(work: Path, *args, tiered=None, expected_rc=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"LIB", "PLATFORM", "COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    res = subprocess.run([str(a) for a in args], cwd=work, env=env, timeout=300, capture_output=True)
    out = res.stdout.decode("utf-8", errors="replace").splitlines()
    err = res.stderr.decode("utf-8", errors="replace").splitlines()
    if expected_rc is not None and res.returncode != expected_rc:
        raise RuntimeError(f"{args[0]} returned {res.returncode} (expected {expected_rc})\n"
                           + "\n".join(out[-40:] + err[-40:]))
    return res.returncode, out, err


def find_sdk(work: Path):
    _, versions, _ = run_cmd(work, "dotnet", "--list-sdks")
    folders = [Path(row[len(SDK) + 2:-1]) for row in versions if row.startswith(f"{SDK} [")]
    require(len(folders) == 1, f"Need SDK {SDK}, found {versions}")
    csc = folders[0] / SDK / "Roslyn/bincore/csc.dll"
    refs = folders[0].parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    return csc, refs


def compile_fixture(work: Path, source: Path, out_dll: Path):
    csc, refs = find_sdk(work)
    libs = ("System.Runtime", "System.Console", "System.Collections")
    args = [
        "dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
        "-deterministic+", "-optimize+", "-debug-", "-warnaserror+",
        "-target:exe", f"-out:{out_dll}",
        *[f"-r:{refs / (lib + '.dll')}" for lib in libs],
        source,
    ]
    run_cmd(work, *args)
    cfg = {"runtimeOptions": {"tfm": "net10.0",
                              "framework": {"name": "Microsoft.NETCore.App", "version": RUNTIME}}}
    out_dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")


def run_oracle(work: Path, dll: Path):
    _, rows1, err1 = run_cmd(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    _, rows0, err0 = run_cmd(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    require(rows1 == rows0, f"Oracle differed between tiered=1 and tiered=0: {rows1} vs {rows0}")
    require(len(err1) == 1 and err1 == err0 and "10.0.14" in err1[0], f"Unexpected runtime: {err1}")
    oracle = {}
    for row in rows1:
        parts = row.split("\t")
        require(len(parts) == 2 + len(INPUTS) and parts[0] == "Entry", f"Bad oracle row: {row}")
        oracle[parts[1]] = [int(v) for v in parts[2:]]
    require(tuple(oracle.keys()) == CASES, f"Missing cases: {list(oracle.keys())}")
    # Confirm GC release checks succeeded on .NET 10.0.14 itself.
    for x, v in zip(INPUTS, oracle["GcLocalAndCopy"]):
        require(v == (x ^ 41), f"Oracle GcLocalAndCopy failed for {x}: {v}")
    for x, v in zip(INPUTS, oracle["GcStackAndArg"]):
        require(v == (x ^ 43), f"Oracle GcStackAndArg failed for {x}: {v}")
    for x, v in zip(INPUTS, oracle["GcBoxAndUnwind"]):
        require(v == (x ^ 47), f"Oracle GcBoxAndUnwind failed for {x}: {v}")
    return oracle


def parse_host_output(out: list[str], err: list[str], names, expected):
    values = {}
    for line in out:
        if line.startswith("PASS Entry::"):
            name = line.split("::", 1)[1].split(" ", 1)[0]
            for x, v in zip(INPUTS, expected[name]):
                values[name, x] = (v, 0)
    for line in err:
        if line.startswith("Entry::") and " status=" in line:
            parts = line.split()
            name = parts[0].split("::", 1)[1]
            x = int(parts[1].split("=")[1])
            actual = int(parts[3].split("=")[1])
            status = int(parts[4].split("=")[1])
            values[name, x] = (actual, status)
    return values


def run_host(hosts: Path, work: Path, label: str, libraries: list[Path], dll: Path,
             names, expected, expect_ok: bool):
    tsv = work / f"{label}.tsv"
    tsv.write_text(
        "".join(f"Entry\t{n}\t" + "\t".join(str(v) for v in expected[n]) + "\n" for n in names),
        encoding="ascii",
    )
    results = {}
    for kind, exe_name in (("plain", "priority_plain.exe"), ("audit", "bcl_audit_host.exe")):
        exe = hosts / exe_name
        raw = work / f"{label}_{kind}_raw.tsv"
        events = work / f"{label}_{kind}_events.tsv"
        cmd = [exe]
        for lib in libraries:
            cmd.extend(["--load", lib])
        cmd.extend([dll, tsv, raw])
        if kind == "audit":
            cmd.append(events)
        rc, out, err = run_cmd(work, *cmd, expected_rc=0 if expect_ok else 1)
        (work / f"{label}_{kind}.log").write_text("\n".join(out + err) + "\n", encoding="utf-8")
        vals = parse_host_output(out, err, names, expected)
        if kind == "plain":
            raw_lines = raw.read_text(encoding="utf-8").splitlines() if raw.exists() else []
            require(not raw_lines, f"{label} plain produced unexpected trace rows: {len(raw_lines)}")
        results[kind] = (rc, out, err, vals, raw, events)
    require(results["plain"][3] == results["audit"][3],
            f"{label}: plain and audit host outcomes diverged")
    return results


def parse_events(path: Path):
    if not path.exists():
        return []
    return [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]


def parse_raw(path: Path):
    if not path.exists():
        return []
    return [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines() if line.strip()]


def audit_kvp_events(app_dll: Path, core_dll: Path, raw_rows, event_rows,
                     reverse_deconstruct=False, expected_all_5=True):
    # Ensure ZERO legacy Builtin::IntMap (0x10129) native dispatches occurred!
    native_intmap = [r for r in raw_rows if len(r) >= 3 and r[2].upper() == "10129"]
    require(not native_intmap, f"Found legacy native IntMap (10129) dispatches: {native_intmap[:3]}")

    app_sha = digest(app_dll)
    core_sha = digest(core_dll)
    with closing(Image(app_dll, app_sha)) as client, closing(Image(core_dll, core_sha)) as core:
        stack = []
        root_counts = Counter()
        child_counts = Counter()
        deconstruct_orders = []
        for row in event_rows:
            require(len(row) == 9, f"Malformed audit event row: {row}")
            entry, src_sha, caller, site, operand, dst_sha, callee, member, action = row
            if callee not in KVP_TOKENS:
                continue
            require(dst_sha == core_sha, f"Target digest mismatch: {dst_sha} != {core_sha}")
            target_method = core.method(callee)
            require(member == target_method.full_name and target_method.ordinary_il(),
                    f"Unexpected CoreLib target: {callee} {member}")
            if action == "enter":
                if stack:
                    parent = stack[-1]
                    require(src_sha == core_sha and entry == parent["entry"] and caller == parent["callee"],
                            f"Broken nested call chain: {row} under {parent}")
                    il_hex, (req_name, _, _) = core.site(caller, site, operand)
                    require(req_name == target_method.name, f"CoreLib site name mismatch: {req_name}")
                    if parent["callee"] == TOK_CREATE:
                        require(callee == TOK_CTOR and il_hex[:2] == "73", f"Create child mismatch: {row}")
                    elif parent["callee"] == TOK_DECONSTRUCT:
                        require(callee in (TOK_KEY, TOK_VALUE) and il_hex[:2] == "28",
                                f"Deconstruct child mismatch: {row}")
                    parent["children"].append(callee)
                    child_counts[callee] += 1
                else:
                    require(src_sha == app_sha, f"Root caller digest mismatch: {src_sha}")
                    il_hex, (req_name, _, _) = client.site(caller, site, operand)
                    expected_ops = ("73", "28") if callee == TOK_CTOR else ("28",)
                    require(il_hex[:2] in expected_ops and req_name == target_method.name,
                            f"Caller IL site mismatch at {caller} {site}: op={il_hex[:2]} name={req_name}")
                    root_counts[callee] += 1
                stack.append({"entry": entry, "callee": callee, "row": row[:-1], "children": []})
            else:
                require(action == "return" and stack, f"Unexpected event action or empty stack: {row}")
                frame = stack.pop()
                require(frame["row"] == row[:-1], f"Unbalanced enter/return: {frame['row']} vs {row[:-1]}")
                if not stack:
                    if frame["callee"] == TOK_CREATE:
                        require(frame["children"] == [TOK_CTOR], f"Create children: {frame['children']}")
                    elif frame["callee"] == TOK_DECONSTRUCT:
                        want = [TOK_VALUE, TOK_KEY] if reverse_deconstruct else [TOK_KEY, TOK_VALUE]
                        require(frame["children"] == want, f"Deconstruct children: {frame['children']} != {want}")
                        deconstruct_orders.append(tuple(frame["children"]))
                    else:
                        require(not frame["children"], f"Unexpected children under {frame['callee']}")
        require(not stack, f"Unclosed CoreLib frames: {stack}")
    if expected_all_5:
        require(set(root_counts.keys()) == KVP_TOKENS, f"Not all 5 KVP CoreLib methods reached: {root_counts}")
    return root_counts, child_counts


def i32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v >= 0x80000000 else v


def hash_text(s: str | None) -> int:
    if s is None:
        return -17
    h = 23
    for ch in s:
        h = i32(h * 31 + ord(ch))
    return h


def verify(hosts: Path, runtime: Path, out: Path, source: Path):
    out.mkdir(parents=True, exist_ok=True)
    fx = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in fx), "Unexpected runtime 10.0.14 image digest")

    app = out / "ClosedKeyValuePairCases.dll"
    compile_fixture(out, source, app)
    oracle = run_oracle(out, app)
    print(f"oracle {RUNTIME} entries={len(CASES)} rows={len(CASES) * len(INPUTS)} dll={digest(app)}")

    # 1. Official dual-host run (all 19 entries, 95 rows).
    official = run_host(hosts, out, "official", fx, app, CASES, oracle, expect_ok=True)
    raw_rows = parse_raw(official["audit"][4])
    event_rows = parse_events(official["audit"][5])
    roots, children = audit_kvp_events(app, fx[1], raw_rows, event_rows, reverse_deconstruct=False)
    # Check GC.Collect / WaitForPendingFinalizers actually executed via Entry::Collect in GC cases.
    with closing(Image(app, digest(app))) as client:
        gc_collect = Counter()
        gc_wait = Counter()
        for row in raw_rows:
            if len(row) >= 6 and row[2].lower() == "28" and row[3].upper().startswith("0A"):
                _, site, _, operand, entry, caller = row[:6]
                if entry.startswith("Entry::Gc"):
                    _, (req_name, _, _) = client.site(caller, site, operand)
                    if req_name == "Collect":
                        gc_collect[entry] += 1
                    elif req_name == "WaitForPendingFinalizers":
                        gc_wait[entry] += 1
    expected_gc = {
        "Entry::GcLocalAndCopy": 6 * len(INPUTS),
        "Entry::GcStackAndArg": 6 * len(INPUTS),
        "Entry::GcBoxAndUnwind": 4 * len(INPUTS),
    }
    require(dict(gc_collect) == expected_gc and dict(gc_wait) == expected_gc,
            f"Unexpected GC counts: collect={dict(gc_collect)} wait={dict(gc_wait)}")
    print(f"official PASS dual-host 95/95 roots={dict(roots)} children={dict(children)} gc={dict(gc_collect)}")

    # Read exact CoreLib IL bodies for mutation & tamper controls.
    core_bytes = fx[1].read_bytes()
    with closing(Image(fx[1], digest(fx[1]))) as core:
        il_ctor = core.method(TOK_CTOR).code
        il_key = core.method(TOK_KEY).code
        il_val = core.method(TOK_VALUE).code
        il_decon = core.method(TOK_DECONSTRUCT).code
    require(len(il_ctor) == 15 and len(il_key) == 7 and len(il_val) == 7 and len(il_decon) == 25,
            f"Unexpected CoreLib IL lengths: {len(il_ctor)} {len(il_key)} {len(il_val)} {len(il_decon)}")
    require(core_bytes.count(il_ctor) == 1 and core_bytes.count(il_key) == 1 and
            core_bytes.count(il_decon) == 1, "Ambiguous CoreLib IL byte match")

    variant_dir = out / "variants"
    variant_dir.mkdir(exist_ok=True)
    mutated = variant_dir / fx[1].name

    def check_refusal(label: str, libraries: list[Path], dll: Path, bad_names, expected_map=oracle):
        names = (*bad_names, "Control")
        res = run_host(hosts, out, label, libraries, dll, names, expected_map, expect_ok=False)
        for kind in ("plain", "audit"):
            vals = res[kind][3]
            for n in bad_names:
                for x in INPUTS:
                    require(vals.get((n, x)) == (-2147483648, 5),
                            f"{label} ({kind}) expected refusal (-2147483648, 5) for {n}({x}), got {vals.get((n, x))}")
            for x, v in zip(INPUTS, expected_map["Control"]):
                require(vals.get(("Control", x)) == (v, 0),
                        f"{label} ({kind}) Control recovery failed for {x}: {vals.get(('Control', x))}")
        ev = [r for r in parse_events(res["audit"][5]) if r[6] in KVP_TOKENS]
        require(not ev, f"{label} unexpectedly emitted CoreLib KVP events before refusal: {ev[:2]}")
        print(f"refusal+recovery PASS {label} bad={list(bad_names)} (dual-host, 0 KVP events)")

    try:
        # 2. Mutated CoreLib Positive Control A: reverse stfld order in .ctor
        #    (Skip the 3 cases that also invoke CoreLib SHA256-locked String.op_Equality.)
        rev_cases = tuple(c for c in CASES if c not in ("StructCopy", "ByRefPass", "ClosedIdentity"))
        rev_ctor = il_ctor[7:14] + il_ctor[0:7] + il_ctor[14:]
        require(len(rev_ctor) == len(il_ctor), "rev_ctor length")
        mutated.write_bytes(core_bytes.replace(il_ctor, rev_ctor))
        res_a = run_host(hosts, out, "mut_ctor_reverse", [fx[0], mutated], app, rev_cases, oracle, expect_ok=True)
        audit_kvp_events(app, mutated, parse_raw(res_a["audit"][4]), parse_events(res_a["audit"][5]))
        print(f"mutation PASS mut_ctor_reverse ({len(rev_cases) * len(INPUTS)}/{len(rev_cases) * len(INPUTS)} rows, dual-host)")

        # 3. Mutated CoreLib Positive Control B: swap ldarg.1 / ldarg.2 in .ctor
        #    - Same-type witness (IntInt, StringString) observably swaps Key & Value!
        #    - Unequal-type pairs (WidePairs, StringInt) rejected pre-execution!
        swap_ctor = bytes([0x02, 0x04]) + il_ctor[2:7] + bytes([0x02, 0x03]) + il_ctor[9:]
        require(len(swap_ctor) == len(il_ctor), "swap_ctor length")
        mutated.write_bytes(core_bytes.replace(il_ctor, swap_ctor))
        swapped_oracle = dict(oracle)
        swapped_intint = []
        swapped_strstr = []
        for x in INPUTS:
            # Original IntInt: a=(x, ~x), b=(x+3, x-7) -> swapped: a=(~x, x), b=(x-7, x+3)
            ak, av = i32(~x), x
            bk, bv = i32(x - 7), i32(x + 3)
            swapped_intint.append(i32(ak * 3 + av * 5 + ak * 7 + av * 11 + bk * 13 + bv * 17))
            # Original StringString: k = neg/pos, v = zero/one -> swapped: a=(v,k), b=(k,v) -> alias gets b.Value=v
            k = "neg" if x < 0 else "pos"
            v = "zero" if (x & 1) == 0 else "one"
            swapped_strstr.append(i32(hash_text(v) * 3 + hash_text(k) * 5 +
                                      hash_text(v) * 7 + hash_text(k) * 11 + hash_text(v) * 13))
        require(swapped_intint != oracle["IntInt"] and swapped_strstr != oracle["StringString"],
                "swap_ctor witness did not change outputs")
        swapped_oracle["IntInt"] = swapped_intint
        swapped_oracle["StringString"] = swapped_strstr
        res_b = run_host(hosts, out, "mut_ctor_swap_same", [fx[0], mutated], app,
                         ("IntInt", "StringString", "Control"), swapped_oracle, expect_ok=True)
        audit_kvp_events(app, mutated, parse_raw(res_b["audit"][4]), parse_events(res_b["audit"][5]),
                         expected_all_5=True)
        print("mutation PASS mut_ctor_swap_same (observed Key/Value swap on IntInt + StringString, dual-host)")
        check_refusal("mut_ctor_swap_unequal", [fx[0], mutated], app, ("WidePairs", "StringInt"))

        # 4. Mutated CoreLib Positive Control C: reverse both out stores in Deconstruct
        rev_decon = il_decon[12:24] + il_decon[0:12] + il_decon[24:]
        require(len(rev_decon) == len(il_decon), "rev_decon length")
        mutated.write_bytes(core_bytes.replace(il_decon, rev_decon))
        rev_oracle = dict(oracle)
        rev_alias = [i32(i32(x - 14) * 17 + hash_text("left")) for x in INPUTS]
        require(rev_alias != oracle["AliasDeconstruct"], "rev_decon alias witness did not change outputs")
        rev_oracle["AliasDeconstruct"] = rev_alias
        res_c = run_host(hosts, out, "mut_decon_reverse", [fx[0], mutated], app,
                         ("IntInt", "StringInt", "AliasDeconstruct", "Control"), rev_oracle, expect_ok=True)
        audit_kvp_events(app, mutated, parse_raw(res_c["audit"][4]), parse_events(res_c["audit"][5]),
                         reverse_deconstruct=True, expected_all_5=True)
        print("mutation PASS mut_decon_reverse (AliasDeconstruct shifted to Key; child order flipped)")

        # 5. Refusal & Recovery: missing dependencies
        check_refusal("refusal_missing_corelib", [fx[0]], app, ("IntInt", "WidePairs", "StringInt", "AliasDeconstruct"))
        check_refusal("refusal_no_framework", [], app, ("StringInt", "NestedPair", "GenericHelpers", "FrameworkValues"))

        # 6. Refusal & Recovery: tampered CoreLib bodies
        mutated.write_bytes(core_bytes.replace(il_key, il_val))
        check_refusal("refusal_getter_wrong_field", [fx[0], mutated], app, ("IntInt", "StringInt", "StringString"))

        dup_ctor = il_ctor[0:7] + il_ctor[0:7] + il_ctor[14:]
        mutated.write_bytes(core_bytes.replace(il_ctor, dup_ctor))
        check_refusal("refusal_ctor_dup_field", [fx[0], mutated], app, ("IntInt", "StringInt"))

        dup_decon = il_decon[0:12] + il_decon[0:12] + il_decon[24:]
        mutated.write_bytes(core_bytes.replace(il_decon, dup_decon))
        check_refusal("refusal_decon_dup_out", [fx[0], mutated], app, ("IntInt", "AliasDeconstruct"))

        bad_stobj = il_decon[:20] + il_decon[8:12] + il_decon[24:]
        mutated.write_bytes(core_bytes.replace(il_decon, bad_stobj))
        check_refusal("refusal_decon_wrong_stobj", [fx[0], mutated], app, ("IntInt", "StringInt"))

        # 7. Refusal & Recovery: caller-side tampered get_Key MemberRef signature (20 00 13 00 -> 20 00 13 01)
        app_bytes = app.read_bytes()
        orig_sig = bytes([0x04, 0x20, 0x00, 0x13, 0x00])
        bad_sig = bytes([0x04, 0x20, 0x00, 0x13, 0x01])
        require(app_bytes.count(orig_sig) == 1, f"Expected unique get_Key sig blob, got {app_bytes.count(orig_sig)}")
        bad_caller = variant_dir / "TamperedCaller.dll"
        bad_caller.write_bytes(app_bytes.replace(orig_sig, bad_sig))
        check_refusal("refusal_tampered_caller_sig", fx, bad_caller, ("IntInt", "StringInt"))

        # 8. Refusal & Recovery: custom fake local KeyValuePair<TKey, TValue> (not from Runtime/CoreLib)
        fake_cs = variant_dir / "FakeKvp.cs"
        fake_cs.write_text("""
namespace Fake {
    public struct KeyValuePair<TKey, TValue> {
        public TKey Key;
        public TValue Value;
        public KeyValuePair(TKey k, TValue v) { Key = k; Value = v; }
    }
}
public static class Entry {
    public static int BadFake(int x) {
        var p = new Fake.KeyValuePair<string, int>("x", x);
        return p.Value;
    }
    public static int Control(int x) => unchecked(x * 3 + 7);
    public static void Main() {}
}
""", encoding="utf-8")
        fake_dll = variant_dir / "FakeKvp.dll"
        compile_fixture(variant_dir, fake_cs, fake_dll)
        fake_oracle = {"BadFake": [0] * len(INPUTS), "Control": oracle["Control"]}
        check_refusal("refusal_fake_kvp", fx, fake_dll, ("BadFake",), fake_oracle)
    finally:
        mutated.unlink(missing_ok=True)

    print("ALL CLOSED KEYVALUEPAIR CHECKS PASSED")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("--hosts", "--runtime", "--out"):
        parser.add_argument(opt, required=True, type=Path)
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).with_name("ClosedKeyValuePairCases.cs"))
    opts = parser.parse_args()
    verify(opts.hosts, opts.runtime, opts.out, opts.source)
