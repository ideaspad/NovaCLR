"""TASK-041/054. Original .NET 10.0.14 CoreLib IL for System.Text.Rune comparison, equality, hash, and IComparable.

Use --host bcl_audit_host.exe --plain priority_plain.exe --runtime FX --out NEW
[--source RuneEquality.cs.in] with Windows x64 SDK 10.0.403 and .NET 10.0.14.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import subprocess
import sys

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tests/compat/bcl_audit"))
sys.path.insert(0, str(REPO / "tools/compat/bcl_audit"))

from decimal_cases import CORE, digest
from joint_pe import Image
from linked_events import LinkedFrame, parse_events
from migration import require
from rune_utf16_decode import invoke, rows
from scalar_cases import framework

INPUTS = (0, 1, -1, -2147483648, 2147483647)
POSITIVE_METHODS = (
    "CompareTyped",
    "CompareSelf",
    "EqualsTyped",
    "HashCode",
    "EqualsBoxed",
    "EqualsNonRune",
    "ComparableBoxed",
    "ComparableNull",
    "ComparableWrongType",
    "ComparableNullReceiver",
    "SpecialObjects",
    "EndToEndPipeline",
    "RecoveryControl",
)

MIGRATED = {
    "06004AD1": "System.Text.Rune::CompareTo",
    "06004AD8": "System.Text.Rune::Equals",
    "06004AD9": "System.Text.Rune::Equals",
    "06004ADA": "System.Text.Rune::GetHashCode",
    "06004B08": "System.Text.Rune::System.IComparable.CompareTo",
}
GET_VALUE = "06004ACF"
OP_EQ = "06004ABF"
ARG_EX_CTOR = "06000C86"


def check_migrated_tree(frame):
    method = frame.row[6]
    children = [c for c in frame.children if isinstance(c, LinkedFrame)]
    services = [e for e in frame.events() if e.event == "service"]
    if method == "06004AD1":
        require(frame.outcome == "return" and len(children) == 2 and
                all(c.row[6] == GET_VALUE and c.outcome == "return" and not c.children for c in children),
                f"CompareTo(Rune) tree mismatch: {frame.row}")
    elif method == "06004AD9":
        require(frame.outcome == "return" and len(children) == 1 and
                children[0].row[6] == OP_EQ and children[0].outcome == "return" and not children[0].children,
                f"Equals(Rune) tree mismatch: {frame.row}")
    elif method == "06004ADA":
        require(frame.outcome == "return" and len(children) == 1 and
                children[0].row[6] == GET_VALUE and children[0].outcome == "return" and not children[0].children,
                f"GetHashCode() tree mismatch: {frame.row}")
    elif method == "06004AD8":
        require(frame.outcome == "return", f"Equals(object) outcome mismatch: {frame.row}")
        if children:
            require(len(children) == 1 and children[0].row[6] == "06004AD9",
                    f"Equals(object) child mismatch: {frame.row}")
            check_migrated_tree(children[0])
    elif method == "06004B08":
        if frame.outcome == "unwind":
            require(not children and len(services) == 1 and services[0].row[6] == ARG_EX_CTOR,
                    f"IComparable.CompareTo unwind mismatch: {frame.row}")
        else:
            require(frame.outcome == "return" and not services, f"IComparable.CompareTo return mismatch: {frame.row}")
            if children:
                require(len(children) == 1 and children[0].row[6] == "06004AD1",
                        f"IComparable.CompareTo child mismatch: {frame.row}")
                check_migrated_tree(children[0])


def check_positive(dll, out, label):
    app = digest(dll)
    managed_rows = rows(out / (label + ".managed"))
    audit_rows = rows(out / (label + ".audit"))
    require(managed_rows and audit_rows, label + " empty trace")

    virtual_calls = {
        (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    }
    frames = list(parse_events(managed_rows, virtual_calls=virtual_calls))
    migrated_counts = Counter()
    migrated_outcomes = Counter()
    expected_dispatch = []
    for frame in frames:
        require(isinstance(frame, LinkedFrame) and frame.row[1] == app and frame.row[5] == CORE,
                label + " root origin")
        for ev in frame.events():
            require(ev.row[5] == CORE, label + " foreign callee")
        method = frame.row[6]
        if method in MIGRATED:
            require(frame.row[7] == MIGRATED[method], label + " method label")
            check_migrated_tree(frame)
            migrated_counts[method] += 1
            migrated_outcomes[method, frame.outcome] += 1
            route = "20001" if frame.outcome == "unwind" else "20000"
            expected_dispatch.append((frame.row[0], frame.row[2], frame.row[3], frame.row[4],
                                      frame.row[7], route, method))

    # Every single one of the 5 migrated CoreLib MethodDefs must execute across the fixture.
    require(set(migrated_counts) == set(MIGRATED), f"{label} missing migrated methods: {migrated_counts}")
    require(migrated_counts["06004AD1"] == 25, f"{label} CompareTo(Rune) root count: {migrated_counts}")
    require(migrated_counts["06004AD9"] == 20, f"{label} Equals(Rune) root count: {migrated_counts}")
    require(migrated_counts["06004ADA"] == 25, f"{label} GetHashCode() root count: {migrated_counts}")
    require(migrated_counts["06004AD8"] == 45, f"{label} Equals(object) root count: {migrated_counts}")
    require(migrated_counts["06004B08"] == 25, f"{label} IComparable.CompareTo root count: {migrated_counts}")
    require(migrated_outcomes["06004B08", "return"] == 10 and
            migrated_outcomes["06004B08", "unwind"] == 15,
            f"{label} IComparable outcomes: {migrated_outcomes}")

    actual_dispatch = []
    for i, (name, site, route, token, entry, owner) in enumerate(audit_rows):
        require(route != "10082", f"{label} leaked native Builtin::Rune dispatch: {audit_rows[i]}")
        if route not in ("20000", "20001") or token not in MIGRATED:
            continue
        require(i > 0, label + " missing call site row")
        prev = audit_rows[i - 1]
        # Constrained Object::Equals/GetHashCode has raw callvirt at site+6; IComparable::CompareTo is 6F at site.
        require(prev[0] == entry and prev[4] == entry and prev[5] == owner and prev[3].startswith("0A"),
                f"{label} unpaired audit site: {prev} -> {audit_rows[i]}")
        if token in ("06004AD8", "06004ADA"):
            require(prev[2] in ("28", "6F"), f"{label} bad opcode for override: {prev}")
        elif token == "06004B08":
            require(prev[2] == "6F" and prev[1] == site, f"{label} bad opcode for IComparable: {prev}")
        else:
            require(prev[2] == "28" and prev[1] == site, f"{label} bad opcode for direct call: {prev}")
        actual_dispatch.append((entry, owner, site, prev[3], name, route, token))
    require(actual_dispatch == expected_dispatch,
            f"{label} audit vs managed mismatch ({len(actual_dispatch)} != {len(expected_dispatch)})")
    return migrated_counts


def run_refusals(host, plain, images, dll, out):
    table_lines = (out / "cases.tsv").read_bytes().splitlines(keepends=True)
    row_by_name = {line.split(b"\t")[1].decode("ascii"): line for line in table_lines}
    core_bytes = images[1].read_bytes()
    app_bytes = dll.read_bytes()

    def expect_refusal(label, method, status, loads=images, fixture=dll, check_plain=False, allow_audit=False):
        selected = out / (label + ".tsv")
        if method in row_by_name:
            selected.write_bytes(row_by_name[method])
            answers = row_by_name[method].decode("ascii").strip().split("\t")[2:]
        else:
            selected.write_text(f"Entry\t{method}\t0\t0\t0\t0\t0\n", encoding="ascii")
            answers = ["0"] * 5
        result = invoke(host, loads, fixture, selected, out, label)
        log = result.stdout + result.stderr
        audit = rows(out / (label + ".audit"))
        managed = rows(out / (label + ".managed"))
        require(result.returncode == 1 and b"sentinel overwritten" not in log, f"{label} must fail")
        if not allow_audit:
            require(not audit and not managed, f"{label} entered execution (audit={len(audit)}, managed={len(managed)})")
        else:
            require(not any(r[6] == "06004B08" for r in managed) and
                    not any(r[2] == "10082" for r in audit),
                    f"{label} entered Rune IComparable or native fallback")
        for value, answer in zip(INPUTS, answers, strict=True):
            sentinel = 2147483647 if int(answer) == -2147483648 else -2147483648
            line = f"Entry::{method} input={value} expected={answer} actual={sentinel} status={status}"
            require(log.splitlines().count(line.encode("ascii")) == 1, f"{label} missing status line: {line}")
        if check_plain:
            p = subprocess.run([plain, *[a for img in loads for a in ("--load", img)], fixture, selected],
                               cwd=out, capture_output=True, timeout=120)
            require(p.returncode == 1 and p.stdout == result.stdout and p.stderr == result.stderr,
                    f"{label} plain/audit mismatch")

    # 1. Missing dependency combinations across all 5 migrated roots.
    for method in ("CompareTyped", "EqualsTyped", "HashCode", "EqualsBoxed", "ComparableBoxed"):
        expect_refusal(f"no_core_{method}", method, 5, loads=images[:1], check_plain=(method == "ComparableBoxed"))
        expect_refusal(f"no_facade_{method}", method, 5, loads=images[1:])
        expect_refusal(f"bare_{method}", method, 5, loads=(), check_plain=(method == "HashCode"))

    # 2. Non-Rune IComparable receivers.
    expect_refusal("non_rune_comparable_local", "NonRuneComparableLocal", 5, check_plain=True)
    expect_refusal("non_rune_comparable_direct", "NonRuneComparable", 5, check_plain=True, allow_audit=True)

    # 3. Tampered CoreLib copies (original CoreLib untouched).
    with closing(Image(images[1], CORE)) as core, closing(Image(dll, digest(dll))) as client:
        def il_pos(rid, offset, expected_hex):
            code = core.method(f"06{rid:06X}").code
            expected = bytes.fromhex(expected_hex)
            require(core_bytes.count(code) == 1 and code[offset:offset + len(expected)] == expected,
                    f"unexpected IL at 06{rid:06X}+{offset}")
            return core_bytes.index(code) + offset

        m_table, m_stride, _ = core.tables[6]
        mi_table, mi_stride, _ = core.tables[25]
        # MethodDef flags are at offset +6 (RVA:4 + ImplFlags:2).
        flags_hash = m_table + (0x4ADA - 1) * m_stride + 6
        flags_eq_obj = m_table + (0x4AD8 - 1) * m_stride + 6
        require(core_bytes[flags_hash:flags_hash + 2] == b"\xc6\x00", "expected 0x00c6 on GetHashCode")
        require(core_bytes[flags_eq_obj:flags_eq_obj + 2] == b"\xc6\x00", "expected 0x00c6 on Equals(object)")

        # Locate MethodImpl row for Rune -> 06004B08 -> 06001590.
        mi_row_idx = None
        for r in range(1, core.counts[25] + 1):
            cls, body, decl = core.row(25, r)
            if cls == 0x4F8 and body == (0x4B08 << 1) and decl == (0x1590 << 1):
                mi_row_idx = r
                break
        require(mi_row_idx is not None, "MethodImpl row for Rune.IComparable.CompareTo not found")
        mi_pos = mi_table + (mi_row_idx - 1) * mi_stride
        mi_raw = core_bytes[mi_pos:mi_pos + mi_stride]
        # In CoreLib, TypeDef index is 2 bytes, MethodDefOrRef coded index is 4 bytes -> cls(2), body(4), decl(4).
        require(mi_stride == 10 and int.from_bytes(mi_raw[0:2], "little") == 0x4F8 and
                int.from_bytes(mi_raw[2:6], "little") == (0x4B08 << 1) and
                int.from_bytes(mi_raw[6:10], "little") == (0x1590 << 1), "unexpected MethodImpl layout")

        core_mutations = [
            ("core_wrong_isinst_equals", "EqualsBoxed", il_pos(0x4AD8, 2, "f8040002"), "01000002", 5),
            ("core_wrong_unbox_equals", "EqualsBoxed", il_pos(0x4AD8, 10, "f8040002"), "01000002", 5),
            ("core_wrong_ldobj", "EqualsTyped", il_pos(0x4AD9, 2, "f8040002"), "01000002", 5),
            ("core_newslot_hash", "HashCode", flags_hash, "c601", 5),
            ("core_newslot_eq_obj", "EqualsBoxed", flags_eq_obj, "c601", 5),
            ("core_wrong_hash_callee", "HashCode", il_pos(0x4ADA, 2, "cf4a0006"), "cd4a0006", 3),
            ("core_wrong_comp_body", "ComparableBoxed", mi_pos + 2, (0x4AE1 << 1).to_bytes(4, "little").hex(), 5),
            ("core_wrong_comp_decl", "ComparableBoxed", mi_pos + 6, (0x18D5 << 1).to_bytes(4, "little").hex(), 5),
            ("core_wrong_comp_isinst", "ComparableBoxed", il_pos(0x4B08, 7, "f8040002"), "01000002", 5),
            ("core_wrong_comp_ctor", "ComparableWrongType", il_pos(0x4B08, 29, "860c0006"), "8a0c0006", 3),
        ]
        mutated_core = out / "mutated_core.dll"
        try:
            for label, method, pos, repl_hex, expected_status in core_mutations:
                repl = bytes.fromhex(repl_hex)
                mutated_core.write_bytes(core_bytes[:pos] + repl + core_bytes[pos + len(repl):])
                expect_refusal(label, method, expected_status, loads=(images[0], mutated_core))

            # Same-context recovery with tampered CoreLib (EqualsBoxed fails 5/5, RecoveryControl passes 5/5).
            pos_eq = il_pos(0x4AD8, 2, "f8040002")
            mutated_core.write_bytes(core_bytes[:pos_eq] + bytes.fromhex("01000002") + core_bytes[pos_eq + 4:])
            rec_tsv = out / "recovery_core.tsv"
            rec_tsv.write_bytes(row_by_name["EqualsBoxed"] + row_by_name["RecoveryControl"])
            for tag, exe in (("audit", host), ("plain", plain)):
                args = [exe, "--load", images[0], "--load", mutated_core, dll, rec_tsv]
                if tag == "audit":
                    args += [out / "recovery_core.audit", out / "recovery_core.managed"]
                res = subprocess.run(args, cwd=out, capture_output=True, timeout=120)
                require(res.returncode == 1 and b"PASS Entry::RecoveryControl 5" in res.stdout and
                        b"methods=2 rows=10 exceptions=0" in res.stdout and
                        res.stderr.count(b"Entry::EqualsBoxed input=") == 5 and
                        res.stderr.count(b"status=5") == 5,
                        f"same-context core recovery failed ({tag}): {res.stdout} {res.stderr}")
        finally:
            mutated_core.unlink(missing_ok=True)

        # 4. Tampered caller PE images + same-context recovery.
        mutated_app = out / "mutated_app.dll"
        try:
            # 4a. Mutate constrained. Rune in HashCode to constrained. Object.
            rune_rid = obj_rid = None
            for i in range(1, client.counts[1] + 1):
                _, n, ns = client.row(1, i)
                name, space = client.string(n), client.string(ns)
                if name == "Rune" and space == "System.Text":
                    rune_rid = i
                elif name == "Object" and space == "System":
                    obj_rid = i
            require(rune_rid and obj_rid, "missing Rune/Object TypeRefs")
            hash_m = next(client.method(f"06{i:06X}") for i in range(1, client.counts[6] + 1)
                          if client.method(f"06{i:06X}").full_name == "Entry::HashCode")
            prefix = b"\xfe\x16" + (0x01000000 | rune_rid).to_bytes(4, "little")
            require(app_bytes.count(hash_m.code) == 1 and hash_m.code.count(prefix) == 1, "missing HashCode prefix")
            pos = app_bytes.index(hash_m.code) + hash_m.code.index(prefix) + 2
            mutated_app.write_bytes(app_bytes[:pos] + (0x01000000 | obj_rid).to_bytes(4, "little") + app_bytes[pos + 4:])
            expect_refusal("app_wrong_constraint", "HashCode", 5, fixture=mutated_app)

            # 4b. Mutate callvirt (0x6f) -> call (0x28) on IComparable::CompareTo in ComparableNull.
            comp_ref = next(i for i in range(1, client.counts[10] + 1)
                            if client.string(client.row(10, i)[1]) == "CompareTo" and
                            client.blob(client.row(10, i)[2]) == bytes([0x20, 1, 8, 0x1c]))
            comp_null = next(client.method(f"06{i:06X}") for i in range(1, client.counts[6] + 1)
                             if client.method(f"06{i:06X}").full_name == "Entry::ComparableNull")
            callvirt_pat = b"\x6f" + (0x0A000000 | comp_ref).to_bytes(4, "little")
            require(app_bytes.count(comp_null.code) == 1 and comp_null.code.count(callvirt_pat) == 1,
                    "missing ComparableNull callvirt")
            pos = app_bytes.index(comp_null.code) + comp_null.code.index(callvirt_pat)
            mutated_app.write_bytes(app_bytes[:pos] + b"\x28" + app_bytes[pos + 1:])
            expect_refusal("app_direct_comparable", "ComparableNull", 3, fixture=mutated_app)

            # 4c. Mutate CompareTo(Rune) MemberRef signature return type I4(08) -> U4(09) + same-context recovery.
            ct_ref = next(i for i in range(1, client.counts[10] + 1)
                          if client.string(client.row(10, i)[1]) == "CompareTo" and
                          client.blob(client.row(10, i)[2]).startswith(bytes([0x20, 1, 8, 0x11])))
            sig_blob = client.blob(client.row(10, ct_ref)[2])
            sig_with_len = bytes([len(sig_blob)]) + sig_blob
            require(app_bytes.count(sig_with_len) == 1, "non-unique CompareTo(Rune) signature blob")
            pos = app_bytes.index(sig_with_len) + 3  # index of return type 0x08
            require(app_bytes[pos] == 0x08, "expected I4 return tag")
            mutated_app.write_bytes(app_bytes[:pos] + b"\x09" + app_bytes[pos + 1:])
            expect_refusal("app_wrong_compare_sig", "CompareTyped", 5, fixture=mutated_app)

            # Same-context recovery on mutated caller PE: CompareTyped fails 5/5, RecoveryControl passes 5/5.
            rec_app = out / "recovery_app.tsv"
            rec_app.write_bytes(row_by_name["CompareTyped"] + row_by_name["RecoveryControl"])
            for tag, exe in (("audit", host), ("plain", plain)):
                args = [exe, "--load", images[0], "--load", images[1], mutated_app, rec_app]
                if tag == "audit":
                    args += [out / "recovery_app.audit", out / "recovery_app.managed"]
                res = subprocess.run(args, cwd=out, capture_output=True, timeout=120)
                require(res.returncode == 1 and b"PASS Entry::RecoveryControl 5" in res.stdout and
                        b"methods=2 rows=10 exceptions=0" in res.stdout and
                        res.stderr.count(b"Entry::CompareTyped input=") == 5 and
                        res.stderr.count(b"status=5") == 5,
                        f"same-context app recovery failed ({tag}): {res.stdout} {res.stderr}")
        finally:
            mutated_app.unlink(missing_ok=True)

        # Same-context recovery on NonRuneComparableLocal + RecoveryControl on clean images.
        rec_local = out / "recovery_local.tsv"
        rec_local.write_bytes(b"Entry\tNonRuneComparableLocal\t0\t0\t0\t0\t0\n" + row_by_name["RecoveryControl"])
        for tag, exe in (("audit", host), ("plain", plain)):
            args = [exe, "--load", images[0], "--load", images[1], dll, rec_local]
            if tag == "audit":
                args += [out / "recovery_local.audit", out / "recovery_local.managed"]
            res = subprocess.run(args, cwd=out, capture_output=True, timeout=120)
            require(res.returncode == 1 and b"PASS Entry::RecoveryControl 5" in res.stdout and
                    b"methods=2 rows=10 exceptions=0" in res.stdout and
                    res.stderr.count(b"Entry::NonRuneComparableLocal input=") == 5 and
                    res.stderr.count(b"status=5") == 5,
                    f"same-context local recovery failed ({tag}): {res.stdout} {res.stderr}")

    # Verify original CoreLib on disk is untouched.
    require(digest(images[1]) == CORE, "original CoreLib SHA-256 changed")


def run(host, plain, runtime, out, source):
    images = framework(runtime)
    require(digest(images[1]) == CORE, "unexpected CoreLib SHA-256")
    out.mkdir(parents=True)
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    compiler = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "RuneEquality.dll"
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-deterministic+",
                    "-optimize+", "-langversion:14", "-target:exe", "-out:" + str(dll),
                    *["-r:" + str(refs / (n + ".dll")) for n in ("System.Runtime", "System.Console", "System.Memory")],
                    source], cwd=out, check=True, timeout=120)
    dll.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")
    ref = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", dll],
                         cwd=out, check=True, capture_output=True, timeout=90)
    require(not ref.stderr, "reference runtime diagnostic")
    table = out / "cases.tsv"
    table.write_bytes(ref.stdout)
    parsed = rows(table)
    require(len(parsed) == len(POSITIVE_METHODS) and
            tuple(r[1] for r in parsed) == POSITIVE_METHODS, "unexpected oracle table")

    for label, order in (("forward", images), ("reverse", images[::-1])):
        audit_res = invoke(host, order, dll, table, out, label)
        plain_res = subprocess.run([plain, *[a for img in order for a in ("--load", img)], dll, table],
                                   cwd=out, capture_output=True, timeout=240)
        (out / (label + ".plain.log")).write_bytes(plain_res.stdout + plain_res.stderr)
        require(audit_res.returncode == plain_res.returncode == 0 and
                not audit_res.stderr and not plain_res.stderr and
                audit_res.stdout == plain_res.stdout and
                f"methods={len(POSITIVE_METHODS)} rows={len(POSITIVE_METHODS) * 5} exceptions=0".encode("ascii")
                in audit_res.stdout,
                f"{label} host failure or plain/audit divergence")
        counts = check_positive(dll, out, label)

    require((out / "forward.managed").read_bytes() == (out / "reverse.managed").read_bytes(),
            "load-order divergence in managed trace")
    require((out / "forward.audit").read_bytes() == (out / "reverse.audit").read_bytes(),
            "load-order divergence in audit trace")

    run_refusals(host, plain, images, dll, out)
    total_migrated = sum(counts.values())
    print(f"PASS {len(POSITIVE_METHODS) * 5} Rune equality/comparison/hash/IComparable rows "
          f"(forward+reverse dual-host, {total_migrated} migrated CoreLib roots, 0 native 10082 hits, "
          f"30 refusal cases, 3 same-context recovery checks)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("host", "plain", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--source", default=Path(__file__).with_name("RuneEquality.cs.in"), type=Path)
    args = parser.parse_args()
    run(args.host.resolve(), args.plain.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve())
