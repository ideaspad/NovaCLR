"""Verify local Nullable<Enum> boxing, unboxing, identity, casts and CoreLib equality."""

import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile


SOURCE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)
CORE = "System.Private.CoreLib.dll"
DLL = "OptionalEnumBoxes.dll"
CASES = (
    "Lifted", "RoundTrip", "Empty", "Zero", "Exact", "NullableTypeTest",
    "SafeCast", "Mismatch", "NullUnbox", "DirectUnboxRules", "Containers",
    "GarbageSweep", "BoxedEquality", "InstanceEquality", "InstanceHash",
    "GenericEquality", "WideEquality", "Wide", "WideMismatch",
    "SignedByteSlot", "UnsignedByteSlot", "SignedShortSlot",
    "UnsignedShortSlot", "UnsignedWordSlot",
)


def check(ok, detail):
    if not ok:
        raise ValueError(detail)


def table(path):
    return [line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines()]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(work, *args, tiered=None, status=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           {"LIB", "PLATFORM", "COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION"}}
    env.update(DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1", DOTNET_CLI_UI_LANGUAGE="en")
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    result = subprocess.run(args, cwd=work, env=env, timeout=300, capture_output=True)
    output = result.stdout.decode("utf-8").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    if result.returncode != status:
        raise RuntimeError(f"{args[0]} returned {result.returncode}\n" + "\n".join(output + errors))
    return output, errors


def prepare(work):
    versions, _ = run(work, "dotnet", "--list-sdks")
    folders = [Path(row[len(SDK) + 2:-1]) for row in versions if row.startswith(f"{SDK} [")]
    if len(folders) != 1:
        raise ValueError(f"Need SDK {SDK}, found {versions}")
    csc = folders[0] / SDK / "Roslyn/bincore/csc.dll"
    refs = folders[0].parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Reflection", "System.Linq",
                 "System.Reflection.Metadata", "System.Collections.Immutable",
                 "System.Runtime.InteropServices", "System.IO", "System.IO.FileSystem", "System.Runtime.Extensions")
    dll = work / DLL
    args = ["dotnet", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14", "-deterministic+",
            "-optimize+", "-debug-", "-warnaserror+"]
    references = [f"-r:{refs / (lib + '.dll')}" for lib in libraries]
    run(work, *args, "-target:exe", f"-out:{dll}", *references, SOURCE / "OptionalEnumBoxes.cs", SOURCE / "Program.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": RUNTIME}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework, "rollForward": "Disable"}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    rows, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=1)
    check(not errors, errors)
    repeated, errors = run(work, "dotnet", "--fx-version", RUNTIME, dll, tiered=0)
    check(repeated == rows and not errors, "Reference behavior changed with tiering disabled")
    parsed = [row.split("\t") for row in rows]
    check(tuple(row[1] for row in parsed) == CASES and
          all(len(row) == 7 and row[0] == "OptionalEnumBoxes" for row in parsed), "Incomplete reference rows")
    print("reference", RUNTIME, len(rows) * len(INPUTS), "observations", digest(dll))
    return parsed


def invoke(work, label, host, libs, rows, audit=False):
    cases = work / f"{label}.tsv"
    trace = work / f"{label}-raw.tsv"
    events = work / f"{label}-events.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    command = [host.resolve()]
    for lib in libs:
        command.extend(["--load", lib])
    command.extend([DLL, cases, trace])
    if audit:
        command.append(events)
    output, errors = run(work, *command, status=0)
    (work / f"{label}.log").write_text("\n".join(output + errors) + "\n", encoding="utf-8")
    expected = [f"PASS OptionalEnumBoxes::{row[1]} 5" for row in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows) * len(INPUTS)} exceptions=0")
    check(output == expected, (label, output, errors[:6]))
    check(not errors, errors)
    print(label, output[-1])
    return table(trace), table(events) if audit else []


def methods(work):
    app, core = {}, {}
    for module, token, name, arity, body in table(work / "methods.tsv"):
        check(module in (DLL, CORE), module)
        records = core if module == CORE else app
        check(token not in records, token)
        records[token] = name, int(arity), bytes.fromhex(body)
    check(len(core) >= 13, f"Missing CoreLib methods: {len(core)}")
    return app, core


def dispatch(work, raw, app, core):
    references = {ref: (token, owner) for ref, token, owner in table(work / "references.tsv")}
    collect = (work / "gc.txt").read_text(encoding="ascii")
    pending = Counter()
    calls = Counter()
    collections = Counter()
    services = set()
    linked_owners = {
        "Mode", "State", "SignedByte", "UnsignedByte", "SignedShort",
        "UnsignedShort", "UnsignedWord", "SignedLong", "UnsignedLong",
        "Int32", "Int64",
    }
    for source, offset, opcode, operand, entry, caller in raw:
        if int(opcode, 16) >= 0x10000:
            services.add((entry, caller, offset))
        elif opcode == "28" and operand == collect:
            name, _, body = app[caller]
            il = int(offset[3:], 16)
            check(source == name and body[il:il + 5] == b"\x28" + int(collect, 16).to_bytes(4, "little"),
                  f"Wrong GC caller {source} {offset}")
            collections[entry] += 1
        elif opcode in ("28", "73", "6F") and operand in references:
            token, owner = references[operand]
            if owner.startswith("Object."):
                # Only count constrained Nullable<Enum> calls (preceded by FE 16).
                _, _, body = app[caller]
                il = int(offset[3:], 16)
                if il < 6 or body[il - 6:il - 4] != b"\xfe\x16":
                    continue
                target_name = "System.Nullable`1::" + owner.split(".")[1]
                target_token = next(t for t, (n, _, _) in core.items() if n == target_name)
                calls[owner, target_name.split("::")[1]] += 1
                pending[entry, caller, offset, operand, target_token] += 1
            elif owner in linked_owners or owner.startswith("Nullable.Equals<"):
                name, _, _ = core[token]
                calls[owner, name.split("::")[1]] += 1
                pending[entry, caller, offset, operand, token] += 1
    expected_gc = {
        "OptionalEnumBoxes::RoundTrip": 5, "OptionalEnumBoxes::Empty": 5,
        "OptionalEnumBoxes::NullableTypeTest": 5, "OptionalEnumBoxes::Containers": 5,
        "OptionalEnumBoxes::GarbageSweep": 10, "OptionalEnumBoxes::BoxedEquality": 5,
        "OptionalEnumBoxes::Wide": 5, "OptionalEnumBoxes::WideMismatch": 5,
        "OptionalEnumBoxes::SignedByteSlot": 5, "OptionalEnumBoxes::UnsignedByteSlot": 5,
        "OptionalEnumBoxes::SignedShortSlot": 5, "OptionalEnumBoxes::UnsignedShortSlot": 5,
        "OptionalEnumBoxes::UnsignedWordSlot": 5,
    }
    check(collections == expected_gc, f"Wrong GC calls {collections}")
    check(not any(key[:3] in services for key in pending), "Native replacement at nullable call")
    print("GC.Collect", sum(collections.values()), "calls to Nullable/Enum CoreLib roots", sum(calls.values()))
    return pending


def audit(work, raw, events, path):
    app, core = methods(work)
    pending = dispatch(work, raw, app, core)
    app_id, core_id = digest(work / DLL), digest(path)
    stack = []
    calls = Counter()
    services = Counter()
    initializers = 0
    for row in events:
        entry, source, caller, offset, operand, target, callee, name, action = row
        check(target == core_id, f"Wrong target {name}")
        if action == "service":
            check(source == core_id and stack and entry == stack[-1][0] and caller == stack[-1][6],
                  f"Service outside CoreLib frame {row}")
            services[name] += 1
            continue
        if action == "enter":
            if stack:
                check(source == core_id and entry == stack[-1][0] and caller == stack[-1][6],
                      f"Broken nested call chain {row} under {stack[-1]}")
                if name == "System.Collections.Generic.EqualityComparer`1::.cctor":
                    initializers += 1
            else:
                key = entry, caller, offset, operand, callee
                check(source == app_id and pending[key] > 0, f"Unexpected root caller {key}")
                pending[key] -= 1
                body = app[caller][2]
                il = int(offset[3:], 16)
                check(body[il] in (0x28, 0x73, 0x6f) and body[il + 1:il + 5] == int(operand, 16).to_bytes(4, "little"),
                      f"Wrong caller IL {row}")
            calls[name] += 1
            stack.append(row[:-1])
        else:
            check(action in ("return", "unwind") and stack and row[:-1] == stack.pop(), f"Unbalanced calls {row}")
    check(not stack and not any(pending.values()), f"Missing managed calls or returns: stack={len(stack)} pending={pending}")
    check(calls["System.Nullable`1::Equals"] > 0, "Missing Nullable<T>::Equals CoreLib calls")
    check(calls["System.Nullable`1::GetHashCode"] > 0, "Missing Nullable<T>::GetHashCode CoreLib calls")
    check(calls["System.Nullable::Equals"] > 0, "Missing Nullable::Equals CoreLib calls")
    check(calls["System.Enum::Equals"] > 0, "Missing Enum::Equals CoreLib calls")
    check(calls["System.Enum::GetHashCode"] > 0, "Missing Enum::GetHashCode CoreLib calls")
    check(calls["System.Collections.Generic.EqualityComparer`1::get_Default"] > 0,
          "Missing EqualityComparer<T>::get_Default CoreLib calls")
    check(calls["System.Collections.Generic.EnumEqualityComparer`1::Equals"] > 0,
          "Missing EnumEqualityComparer<T>::Equals CoreLib calls")
    # Four distinct enum types invoke Nullable.Equals<E>: Mode, SignedByte, SignedLong, UnsignedLong.
    # Each EqualityComparer<E>.Default initializes exactly once across all 5 inputs and repeated calls.
    check(initializers == 4 and
          calls["System.Collections.Generic.ComparerHelpers::CreateDefaultEqualityComparer"] == 4 and
          calls["System.Collections.Generic.EnumEqualityComparer`1::.ctor"] == 4,
          f"Expected 4 one-time comparer initializations, got {initializers}")
    print("CoreLib calls", sum(calls.values()), "services", sum(services.values()),
          "comparer initializers", initializers)


def find_cor_metadata(data):
    pe_off = struct.unpack_from("<I", data, 0x3C)[0]
    opt_off = pe_off + 24
    magic = struct.unpack_from("<H", data, opt_off)[0]
    dd_off = opt_off + (96 if magic == 0x10B else 112)
    cli_rva = struct.unpack_from("<I", data, dd_off + 14 * 8)[0]
    nsec = struct.unpack_from("<H", data, pe_off + 6)[0]
    sec_off = opt_off + struct.unpack_from("<H", data, pe_off + 20)[0]
    sections = []
    for i in range(nsec):
        s = sec_off + i * 40
        vsize, va, rsize, raw = struct.unpack_from("<IIII", data, s + 8)
        sections.append((va, max(vsize, rsize), raw))

    def rva_to_off(rva):
        for va, sz, raw in sections:
            if va <= rva < va + sz:
                return raw + (rva - va)
        raise ValueError(f"Unmapped RVA {hex(rva)}")

    cli_off = rva_to_off(cli_rva)
    md_rva = struct.unpack_from("<I", data, cli_off + 8)[0]
    md_off = rva_to_off(md_rva)
    ver_len = struct.unpack_from("<I", data, md_off + 12)[0]
    pos = md_off + 16 + ver_len
    nstreams = struct.unpack_from("<H", data, pos + 2)[0]
    pos += 4
    streams = {}
    for _ in range(nstreams):
        soff, ssize = struct.unpack_from("<II", data, pos)
        pos += 8
        end = data.index(b"\x00", pos)
        name = data[pos:end].decode("ascii")
        pos = (end + 4) & ~3
        streams[name] = (md_off + soff, ssize)
    return streams, rva_to_off


def controls(work, host, runtime, rows):
    app, core = methods(work)
    definitions = {name.split("::")[1]: token for token, (name, _, _) in app.items()
                   if name.startswith("OptionalEnumBoxes::")}
    specs = {label: token for token, label in table(work / "typespecs.tsv")}
    refs = {owner: ref for ref, _, owner in table(work / "references.tsv") if owner.startswith("Nullable.Equals<")}
    image = (work / DLL).read_bytes()
    core_bytes = (runtime / CORE).read_bytes()
    loaded = ("--load", runtime / "System.Runtime.dll", "--load", runtime / CORE)

    def reject(label, entry, dll, dependencies, code, expect_reason=None):
        method = f"OptionalEnumBoxes::{entry}"
        row = next(row for row in rows if row[1] == entry)
        cases = work / f"{label}.tsv"
        cases.write_text("\t".join(row) + "\n", encoding="ascii")
        raw = work / f"{label}-raw.tsv"
        events = work / f"{label}-events.tsv"
        out, errors = run(work, host.resolve(), *dependencies, dll, cases, raw, events, status=1)
        (work / f"{label}.log").write_text("\n".join(out + errors) + "\n", encoding="utf-8")
        check(out == ["NovaCLR priority methods=1 rows=5 exceptions=0"], (label, out, errors))
        check(len(errors) == 10, (label, errors))
        for i, (x, value) in enumerate(zip(INPUTS, row[2:])):
            sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
            check(errors[2 * i] == f"{method} input={x} expected={value} actual={sentinel} status={code}",
                  (label, errors[2 * i]))
            if expect_reason is not None:
                check(expect_reason in errors[2 * i + 1], (label, errors[2 * i + 1]))
        check(not table(raw) and not table(events), f"{label} reached execution")
        print(label, "rejected before execution")

    def tok(hex_str):
        return int(hex_str, 16).to_bytes(4, "little")

    mode_spec = tok(specs["Nullable<Mode>"])
    state_spec = tok(specs["Nullable<State>"])
    int_spec = tok(specs["Nullable<Int32>"])
    long_spec = tok(specs["Nullable<SignedLong>"])

    # 1. Swap box Nullable<Mode> to Nullable<State> and Nullable<Int32>.
    for label, target in (("box-swap-enum", state_spec), ("box-swap-primitive", int_spec)):
        body = app[definitions["Box"]][2]
        check(body.count(b"\x8c" + mode_spec) == 1 and image.count(body) == 1, label)
        changed = body.replace(b"\x8c" + mode_spec, b"\x8c" + target, 1)
        dll = work / f"{label}.dll"
        dll.write_bytes(image.replace(body, changed, 1))
        reject(label, "RoundTrip", dll, loaded, 3, "operand type mismatch")

    # 2. Swap unbox.any Nullable<Mode> to Nullable<State> in Restore.
    body = app[definitions["Restore"]][2]
    check(body.count(b"\xa5" + mode_spec) == 1 and image.count(body) == 1, "unbox-swap-enum")
    changed = body.replace(b"\xa5" + mode_spec, b"\xa5" + state_spec, 1)
    dll = work / "unbox-swap-enum.dll"
    dll.write_bytes(image.replace(body, changed, 1))
    reject("unbox-swap-enum", "RoundTrip", dll, loaded, 3, "operand type mismatch")

    # 3. Swap constrained. Nullable<Mode> to Nullable<State> in InstanceEquality.
    body = app[definitions["InstanceEquality"]][2]
    needle = b"\xfe\x16" + mode_spec
    check(body.count(needle) >= 1 and image.count(body) == 1, "constrained-swap-enum")
    changed = body.replace(needle, b"\xfe\x16" + state_spec, 1)
    dll = work / "constrained-swap-enum.dll"
    dll.write_bytes(image.replace(body, changed, 1))
    reject("constrained-swap-enum", "InstanceEquality", dll, loaded, 3, "operand type mismatch")

    # 4. Swap Nullable.Equals<Mode> MethodSpec to Nullable.Equals<SignedLong> in GenericEquality.
    body = app[definitions["GenericEquality"]][2]
    src_ref = tok(refs["Nullable.Equals<Mode>"])
    dst_ref = tok(refs["Nullable.Equals<SignedLong>"])
    check(body.count(b"\x28" + src_ref) >= 1 and image.count(body) == 1, "static-swap-enum")
    changed = body.replace(b"\x28" + src_ref, b"\x28" + dst_ref, 1)
    dll = work / "static-swap-enum.dll"
    dll.write_bytes(image.replace(body, changed, 1))
    reject("static-swap-enum", "GenericEquality", dll, loaded, 3, "operand type mismatch")

    # 5. Explicitly verify castclass (0x74) on Nullable<Mode>: patch Cast's isinst (0x75) to castclass (0x74).
    # On Empty (null): castclass Nullable<Mode> succeeds (returns null) -> PASS!
    # On SafeCast (boxed State?): castclass Nullable<Mode> throws System.InvalidCastException (status=6)!
    cast_body = app[definitions["Cast"]][2]
    check(cast_body.count(b"\x75" + mode_spec) == 1 and image.count(cast_body) == 1, "castclass-patch")
    cast_dll = work / "castclass-mode.dll"
    cast_dll.write_bytes(image.replace(cast_body, cast_body.replace(b"\x75" + mode_spec, b"\x74" + mode_spec, 1), 1))
    empty_row = [next(r for r in rows if r[1] == "Empty")]
    cases_ok = work / "castclass-empty.tsv"
    cases_ok.write_text("\t".join(empty_row[0]) + "\n", encoding="ascii")
    out, err = run(work, host.resolve(), *loaded, cast_dll, cases_ok, work / "castclass-empty-raw.tsv",
                   work / "castclass-empty-events.tsv", status=0)
    check(out == ["PASS OptionalEnumBoxes::Empty 5", "NovaCLR priority methods=1 rows=5 exceptions=0"] and not err,
          ("castclass-empty", out, err))
    safe_row = next(r for r in rows if r[1] == "SafeCast")
    cases_fail = work / "castclass-mismatch.tsv"
    cases_fail.write_text("\t".join(safe_row) + "\n", encoding="ascii")
    out, err = run(work, host.resolve(), *loaded, cast_dll, cases_fail, work / "castclass-mismatch-raw.tsv",
                   work / "castclass-mismatch-events.tsv", status=1)
    check(out == ["NovaCLR priority methods=1 rows=5 exceptions=5"] and
          all("status=6" in err[2 * i] and "System.InvalidCastException" in err[2 * i + 1] for i in range(5)),
          ("castclass-mismatch", out, err))
    print("castclass-nullable-enum verified (null=pass, mismatch=InvalidCastException)")

    # 6. Unregistered CoreLib refusal on direct, constrained, and static Nullable<Enum> calls.
    for label, entry in (
        ("unregistered-direct", "RoundTrip"),
        ("unregistered-instance", "InstanceEquality"),
        ("unregistered-hash", "InstanceHash"),
        ("unregistered-generic", "GenericEquality"),
    ):
        reject(label, entry, DLL, (), 5)

    # 7. Corrupt Mode's value__ field attributes (0x0606 -> 0x0600) in an isolated copy.
    # Find the first field row (value__ of Mode) in the #~ stream.
    # Easier and exact: verify our app's value__ row directly from Field table.
    streams, _ = find_cor_metadata(image)
    tilde_off, _ = streams["#~"]
    heap_sizes = image[tilde_off + 6]
    valid = struct.unpack_from("<Q", image, tilde_off + 8)[0]
    counts = {}
    pos = tilde_off + 24
    for tid in range(64):
        if valid & (1 << tid):
            counts[tid] = struct.unpack_from("<I", image, pos)[0]
            pos += 4
    str_w = 4 if (heap_sizes & 1) else 2
    guid_w = 4 if (heap_sizes & 2) else 2
    blob_w = 4 if (heap_sizes & 4) else 2
    # Table 0 (Module): 2 + str + 3*guid
    # Table 1 (TypeRef): 2(ResScope) + str + str
    # Table 2 (TypeDef): 4 + str + str + 2(Extends) + 2(FieldList) + 2(MethodList)
    # Table 4 (Field): 2(Flags) + str + blob
    check(counts.get(0, 0) == 1 and all(counts.get(k, 0) < 0x4000 for k in (1, 2, 4, 6)), "Unexpected small PE table")
    field_off = pos + counts[0] * (2 + str_w + 3 * guid_w)
    if 1 in counts:
        field_off += counts[1] * (2 + 2 * str_w)
    if 2 in counts:
        field_off += counts[2] * (4 + 2 * str_w + 6)
    check(image[field_off:field_off + 2] == b"\x06\x06", f"Unexpected value__ flags {image[field_off:field_off+2].hex()}")
    bad_enum = work / "invalid-backing.dll"
    bad_enum.write_bytes(image[:field_off] + b"\x06\x00" + image[field_off + 2:])
    reject("invalid-backing", "RoundTrip", bad_enum, loaded, 5)

    # 8. Tamper CoreLib Nullable`1::Equals IL in an isolated CoreLib copy.
    eq_token = next(t for t, (n, _, _) in core.items() if n == "System.Nullable`1::Equals")
    eq_il = core[eq_token][2]
    check(core_bytes.count(eq_il) == 1 and eq_il[-1] == 0x2A, "Ambiguous Nullable`1::Equals IL")
    bad_core = work / "bad-core-equals.dll"
    # Mutate ldc.i4.0 (0x16) to ldc.i4.2 (0x18) inside Nullable`1::Equals -> rejected by LinkedNullable::Binder!
    idx = core_bytes.index(eq_il)
    pos_zero = eq_il.index(b"\x16\x2a")
    mutated = eq_il[:pos_zero] + b"\x18\x2a" + eq_il[pos_zero + 2:]
    bad_core.write_bytes(core_bytes[:idx] + mutated + core_bytes[idx + len(eq_il):])
    reject("tampered-core-nullable-equals", "InstanceEquality", DLL,
           ("--load", runtime / "System.Runtime.dll", "--load", bad_core), 5)

    # 9. Tamper CoreLib System.Nullable::Equals IL in an isolated CoreLib copy.
    seq_token = next(t for t, (n, _, _) in core.items() if n == "System.Nullable::Equals")
    seq_il = core[seq_token][2]
    check(core_bytes.count(seq_il) == 1, "Ambiguous Nullable::Equals IL")
    bad_core2 = work / "bad-core-static-equals.dll"
    idx2 = core_bytes.index(seq_il)
    pos_zero2 = seq_il.index(b"\x16\x2a")
    mutated2 = seq_il[:pos_zero2] + b"\x18\x2a" + seq_il[pos_zero2 + 2:]
    bad_core2.write_bytes(core_bytes[:idx2] + mutated2 + core_bytes[idx2 + len(seq_il):])
    reject("tampered-core-static-equals", "GenericEquality", DLL,
           ("--load", runtime / "System.Runtime.dll", "--load", bad_core2), 5)
    # Clean up large temporary CoreLib copies to save disk space.
    bad_core.unlink(missing_ok=True)
    bad_core2.unlink(missing_ok=True)


def check_baseline(work, baseline_host, runtime, rows):
    cases = work / "baseline.tsv"
    trace = work / "baseline-raw.tsv"
    cases.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    out, err = run(work, baseline_host.resolve(), "--load", runtime / "System.Runtime.dll",
                   "--load", runtime / CORE, DLL, cases, trace, status=1)
    (work / "baseline.log").write_text("\n".join(out + err) + "\n", encoding="utf-8")
    passed = [line for line in out if line.startswith("PASS ")]
    check(len(passed) < len(rows), f"Baseline unexpectedly passed all cases: {passed}")
    print(f"baseline {baseline_host.name}: {len(passed)}/{len(rows)} passed (reproduced pre-fix failures)")


def verify(work, options):
    rows = prepare(work)
    runtime = options.runtime.resolve(strict=True)
    core = runtime / CORE
    libs_fwd = [runtime / "System.Runtime.dll", core]
    libs_rev = [core, runtime / "System.Runtime.dll"]
    if options.baseline:
        check_baseline(work, options.baseline, runtime, rows)
    audit_logs = {}
    for label, host, libs in (
        ("plain", options.plain, libs_fwd),
        ("plain-rev", options.plain, libs_rev),
        ("trace", options.native, libs_fwd),
        ("audit", options.audit, libs_fwd),
        ("audit-rev", options.audit, libs_rev),
    ):
        raw, events = invoke(work, label, host, libs, rows, audit=label.startswith("audit"))
        if label.startswith("audit"):
            audit(work, raw, events, core)
            audit_logs[label] = (work / f"{label}-events.tsv").read_bytes()
        elif label == "trace":
            dispatch(work, raw, *methods(work))
        else:
            check(not raw, "Unexpected plain trace")
    check(audit_logs["audit"] == audit_logs["audit-rev"], "Forward and reverse audit event traces diverged")
    controls(work, options.audit, runtime, rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--audit", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path, help="Microsoft.NETCore.App 10.0.14 directory")
    parser.add_argument("--baseline", type=Path, help="Optional pre-fix priority_plain.exe for reproduction")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True, exist_ok=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-nullable-enum-boxes-") as temp:
            verify(Path(temp), args)
