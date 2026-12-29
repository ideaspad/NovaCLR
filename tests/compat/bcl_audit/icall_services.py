"""Windows x64 controlled InternalCall VM service checks for JitInfo and Marshal (.NET 10.0.14).

python -B icall_services.py --hosts HOSTS --runtime FX --context icall_services_context.exe
                            --source RuntimeServices.cs --plan-h PLAN_H --out NEW [--baseline OLD_HOSTS]
Verifies:
  - System.Runtime.JitInfo.GetCompiledILBytes (06004D49, 00010A02)
  - System.Runtime.JitInfo.GetCompiledMethodCount (06004D4A, 00010A02)
  - System.Runtime.InteropServices.Marshal.AreComObjectsAvailableForCleanup (06007AFA, 000002)
against SDK 10.0.403 / .NET 10.0.14 on both priority_plain.exe and bcl_audit_host.exe.
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[2] if (HERE.parents[2] / "tools/compat/bcl_audit/joint_pe.py").exists() else Path("F:/NovaCLR")
sys.path.insert(0, str(REPO / "tests/compat/bcl_audit"))
sys.path.insert(0, str(REPO / "tools/compat/bcl_audit"))

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from exit_code import archived_callers, changed_image
from icall_cases import DEFS, INTEROP, MVID
from migration import require
from scalar_cases import framework
from joint_pe import Image
JIT_BYTES = "06004D49"
JIT_METHODS = "06004D4A"
COM_CLEANUP = "06007AFA"
EXIT_GET = "0600054B"
EXIT_SET = "0600054C"
MATH_SIGN = "0600068C"
NAMES = (
    "JitBytesGlobal", "JitBytesThread",
    "JitMethodsGlobal", "JitMethodsThread",
    "JitDynamic", "JitConsistent",
    "ComCleanup", "ComBoolean",
    "Combined", "CaughtAround",
    "GenericCaller", "WithExitCode",
)


def service_opcode_from(plan_h, name):
    source = plan_h.read_text(encoding="utf-8")
    body = source.split("enum class Builtin : uint16_t {")[1].split("};")[0]
    body = "\n".join(line.split("//", 1)[0] for line in body.splitlines())
    value = 0
    for item in body.split(","):
        if not item.strip():
            continue
        label, assigned, number = item.partition("=")
        require(label.strip().isidentifier(), "review builtin numbering")
        if assigned:
            value = int(number.strip(), 0)
        if label.strip() == name:
            return f"{0x10000 + value:05X}"
        value += 1
    raise ValueError("missing builtin " + name)


def compile_cs(runtime, out, name, source_path, extra_refs=()):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    dll = out / (name + ".dll")
    refs = ["/r:" + str(p) for p in sorted(ref.glob("*.dll"))] + ["/r:" + str(p) for p in extra_refs]
    subprocess.run(
        [dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         "/target:exe", "/langversion:14", "/out:" + str(dll), *refs, str(source_path)],
        cwd=out, timeout=120, check=True,
    )
    config = {"runtimeOptions": {"tfm": "net10.0",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    return dll


def prepare(runtime, out, source_path):
    caller = compile_cs(runtime, out, "RuntimeServices", source_path)
    dotnet = runtime.parents[2] / "dotnet.exe"
    reference = subprocess.check_output([dotnet, "exec", "--fx-version", "10.0.14", caller],
                                        cwd=out, timeout=90)
    (out / "reference.tsv").write_bytes(reference)
    rows = [line.split("\t") for line in reference.decode().splitlines()]
    require(tuple(row[:2] for row in rows) == tuple(["Entry", n] for n in NAMES), "reference rows")
    selected = {row[1]: tuple(map(int, row[2:])) for row in rows}
    require(selected["ComCleanup"] == INPUTS and selected["ComBoolean"] == (0, 0, 0, 0, 0),
            "reference ComCleanup semantics")
    require(selected["JitConsistent"] == INPUTS and selected["Combined"] == (0, 1, -1, -1, 1),
            "reference JitInfo semantics")
    return caller, selected


def check_definitions(core):
    with closing(Image(core, CORE)) as image:
        require(image.mvid.lower() == MVID, "CoreLib MVID")
        for token in (JIT_BYTES, JIT_METHODS, COM_CLEANUP):
            m = image.method(token)
            require((m.owner, m.name, m.signature.hex().upper()) == DEFS[token] and
                    (m.impl, m.flags, m.rva, len(m.code)) == (0x1000, 0x0096, 0, 0),
                    f"CoreLib InternalCall definition {token}")


def check_runtime_services_trace(caller, plan_h, raw, managed):
    op_jit = service_opcode_from(plan_h, "LinkedJitInfo")
    op_com = service_opcode_from(plan_h, "LinkedMarshalCleanup")
    op_exit = service_opcode_from(plan_h, "LinkedExitCode")
    expected_ops = {
        "GetCompiledILBytes": (op_jit, JIT_BYTES, "00010a02"),
        "GetCompiledMethodCount": (op_jit, JIT_METHODS, "00010a02"),
        "AreComObjectsAvailableForCleanup": (op_com, COM_CLEANUP, "000002"),
        "get_ExitCode": (op_exit, EXIT_GET, "000008"),
        "set_ExitCode": (op_exit, EXIT_SET, "00010108"),
    }
    service_tokens = {JIT_BYTES, JIT_METHODS, COM_CLEANUP, EXIT_GET, EXIT_SET}
    seen = Counter()
    expected_managed = []

    with closing(Image(caller, digest(caller))) as image:
        for i, row in enumerate(raw):
            name, site, opcode, operand, entry, token = row
            if opcode == "20000":
                # Only System.Math::Sign may produce a linked managed return!
                require(i > 0 and (name, operand) == ("System.Math::Sign", MATH_SIGN) and
                        raw[i - 1][2] == "28" and entry == "Entry::Combined",
                        f"unexpected managed dispatch: {row}")
                continue
            require(image.method(token).full_name == name, f"wrong caller {row}")
            if opcode in (op_jit, op_com, op_exit):
                require(i > 0 and operand in service_tokens and raw[i - 1][2] == "28",
                        f"unexpected service event {row}")
                prev = raw[i - 1]
                require(row[:2] + row[4:] == prev[:2] + prev[4:], "service site mismatch")
                _, actual = image.site(token, site, prev[3])
                _, method_name, sig = DEFS[operand]
                require(actual == (method_name, sig.lower(), ""), f"wrong service signature {actual}")
                require(expected_ops[method_name][0] == opcode, f"wrong service opcode {row}")
                seen[operand] += 1
            elif opcode == "28" and operand.startswith("0A"):
                _, resolved = image.site(token, site, operand)
                member = resolved[0]
                if member in expected_ops:
                    op, target, sig = expected_ops[member]
                    require(resolved == (member, sig, ""), f"member sig mismatch {resolved}")
                    require(i + 1 < len(raw) and raw[i + 1] == [name, site, op, target, entry, token],
                            f"missing exact service dispatch after {row}: got {raw[i + 1] if i + 1 < len(raw) else None}")
                elif member == "Sign":
                    require(i + 1 < len(raw) and raw[i + 1][2] == "20000" and raw[i + 1][3] == MATH_SIGN,
                            "missing Math.Sign linked dispatch")
                    expected_managed.append([entry, image.sha, token, site, operand, CORE,
                                             MATH_SIGN, "System.Math::Sign"])

    # Verify exact service counts across all 12 methods * 5 inputs:
    # JitBytesGlobal(1) + JitBytesThread(1) + JitDynamic(2) + JitConsistent(1) +
    # Combined/Helper(1) + CaughtAround(2) + GenericCaller(1) + WithExitCode(1) = 10 * 5 = 50
    # JitMethodsGlobal(1) + JitMethodsThread(1) + JitDynamic(2) + JitConsistent(1) +
    # Combined/Helper(1) + CaughtAround(1) + GenericCaller(1) + WithExitCode(1) = 9 * 5 = 45
    # ComCleanup(1) + ComBoolean(1) + Combined/Helper(1) + CaughtAround(2) +
    # GenericCaller(1) + WithExitCode(1) = 7 * 5 = 35
    require(seen[JIT_BYTES] == 50 and seen[JIT_METHODS] == 45 and seen[COM_CLEANUP] == 35,
            f"unexpected service counts: {seen}")
    require(seen[EXIT_GET] == 20 and seen[EXIT_SET] == 10, f"unexpected ExitCode counts: {seen}")
    require(managed == expected_managed and len(managed) == 5,
            f"only Math.Sign may appear in managed.tsv; got {len(managed)} rows")
    # Ensure nested Helper and GenericRead callers are attributed distinctly from their Entry roots.
    require(sum(r[0] == "Entry::Helper" and r[4] == "Entry::Combined" and r[2] == op_jit for r in raw) == 10,
            "missing Helper JitInfo attribution")
    require(sum(r[0] == "Entry::Helper" and r[4] == "Entry::Combined" and r[2] == op_com for r in raw) == 5,
            "missing Helper Marshal attribution")
    require(sum(r[0] == "Entry::GenericRead" and r[4] == "Entry::GenericCaller" and r[2] == op_jit for r in raw) == 10,
            "missing GenericRead JitInfo attribution")
    require(sum(r[0] == "Entry::GenericRead" and r[4] == "Entry::GenericCaller" and r[2] == op_com for r in raw) == 5,
            "missing GenericRead Marshal attribution")


def check_archived_trace(caller, variant, plan_h, raw, managed):
    op_jit = service_opcode_from(plan_h, "LinkedJitInfo")
    op_com = service_opcode_from(plan_h, "LinkedMarshalCleanup")
    op_exit = service_opcode_from(plan_h, "LinkedExitCode")
    seen = Counter()
    for i, row in enumerate(raw):
        if row[2] in (op_jit, op_com, op_exit):
            require(i > 0 and raw[i - 1][2] == "28", "archived service predecessor")
            seen[(row[2], row[3], row[4])] += 1
    names = (("ExitRead", "Bytes", "Methods", "ComAvailable"),
             ("State", "Volume", "Count", "Present"))[variant]
    expected = {
        (op_exit, EXIT_GET, "Entry::" + names[0]): 5,
        (op_jit, JIT_BYTES, "Entry::" + names[1]): 5,
        (op_jit, JIT_METHODS, "Entry::" + names[2]): 5,
        (op_com, COM_CLEANUP, "Entry::" + names[3]): 5,
    }
    require(dict(seen) == expected, f"archived trace mismatch: {dict(seen)} vs {expected}")
    require(len(managed) == 5 and all(r[0] == "Entry::Normal" and r[6] == MATH_SIGN for r in managed),
            "archived managed.tsv must contain only Entry::Normal -> System.Math::Sign")


def mutate_memberref_signature(path, out, tag, target_names, old_hex, new_hex):
    data = bytearray(path.read_bytes())
    old_bytes = bytes.fromhex(old_hex)
    new_bytes = bytes.fromhex(new_hex)
    require(len(old_bytes) == len(new_bytes), "signature length")
    found = set()
    with closing(Image(path, digest(path))) as image:
        for row in range(1, image.counts[10] + 1):
            _, name_idx, sig_idx = image.row(10, row)
            name = image.string(name_idx)
            if name in target_names:
                blob = image.blob(sig_idx)
                require(blob == old_bytes, f"unexpected original sig for {name}: {blob.hex()}")
                offset = image.streams["#Blob"][0] + sig_idx
                require(data[offset] == len(old_bytes), "blob length prefix")
                data[offset + 1:offset + 1 + len(old_bytes)] = new_bytes
                found.add(name)
    require(found == set(target_names), f"missing targets {set(target_names) - found}")
    copy = out / f"{tag}-{path.name}"
    copy.write_bytes(data)
    return copy


def mutate_call_to_callvirt(path, out, tag, method_name):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as image:
        target = next(m for rid in range(1, image.counts[6] + 1)
                      for m in (image.method(f"06{rid:06X}"),)
                      if m.name == method_name)
        rva = target.rva
        require(rva != 0, "missing RVA")
        file_off = image.offset(rva)
        header = data[file_off]
        il_start = file_off + (1 if (header & 3) == 2 else 12)
        il_end = il_start + len(target.code)
        patched = False
        for pos in range(il_start, il_end - 4):
            if data[pos] == 0x28 and data[pos + 4] == 0x0A:
                data[pos] = 0x6F  # call -> callvirt
                patched = True
                break
        require(patched, f"no call MemberRef found in {method_name}")
    copy = out / f"{tag}-{path.name}"
    copy.write_bytes(data)
    return copy


def build_unsigned_shadow(runtime, out):
    # Unsigned user assembly declaring identically named System.Runtime.JitInfo and
    # System.Runtime.InteropServices.Marshal must NOT be hijacked by platform InternalCall bindings.
    lib_src = out / "UserShadowLib.cs"
    lib_src.write_text(
        "namespace System.Runtime { public static class JitInfo { "
        "public static long GetCompiledILBytes(bool b) => b ? 123L : 456L; } }\n"
        "namespace System.Runtime.InteropServices { public static class Marshal { "
        "public static bool AreComObjectsAvailableForCleanup() => true; } }\n",
        encoding="ascii",
    )
    app_src = out / "UserShadowApp.cs"
    app_src.write_text(
        "extern alias shadow;\n"
        "public static class Entry {\n"
        "  public static int ShadowJit(int x) => (int)shadow::System.Runtime.JitInfo.GetCompiledILBytes(x != 0);\n"
        "  public static int ShadowCom(int x) => shadow::System.Runtime.InteropServices.Marshal.AreComObjectsAvailableForCleanup() ? 77 : 0;\n"
        "}\n",
        encoding="ascii",
    )
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    lib_dll = out / "UserShadowLib.dll"
    app_dll = out / "UserShadowApp.dll"
    core_ref = ref / "System.Runtime.dll"
    subprocess.run(
        [dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         "/target:library", "/langversion:14", "/out:" + str(lib_dll), "/r:" + str(core_ref), str(lib_src)],
        cwd=out, timeout=120, check=True,
    )
    subprocess.run(
        [dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         "/target:library", "/langversion:14", "/out:" + str(app_dll), "/r:" + str(core_ref),
         "/r:shadow=" + str(lib_dll), str(app_src)],
        cwd=out, timeout=120, check=True,
    )
    return lib_dll, app_dll


def build_direct_corelib_caller(runtime, out):
    # Compile directly against System.Private.CoreLib.dll (no System.Runtime / InteropServices facades).
    src = out / "DirectCoreCaller.cs"
    src.write_text(
        "using System.Runtime;\n"
        "using System.Runtime.InteropServices;\n"
        "public static class Entry {\n"
        "  public static int DirectJitBytes(int x) => JitInfo.GetCompiledILBytes(x != 0) == 0 ? x : ~x;\n"
        "  public static int DirectJitMethods(int x) => JitInfo.GetCompiledMethodCount(x != 0) == 0 ? x : ~x;\n"
        "  public static int DirectCom(int x) => Marshal.AreComObjectsAvailableForCleanup() ? ~x : x;\n"
        "}\n",
        encoding="ascii",
    )
    sdk = runtime.parents[2]
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    dll = out / "DirectCoreCaller.dll"
    subprocess.run(
        [dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         "/target:library", "/langversion:14", "/out:" + str(dll),
         "/r:" + str(runtime / "System.Private.CoreLib.dll"), str(src)],
        cwd=out, timeout=120, check=True,
    )
    return dll


def exercise(hosts, out, tag, images, caller, selected, *, reject=False, expected_reject_names=None):
    results, raw, managed_path = invoke(hosts, out, tag, images, caller, selected)
    managed = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines()]
    reject_set = set(selected) if reject else set(expected_reject_names or ())
    for name, values in selected.items():
        route = "reject" if name in reject_set else "linked"
        expected = answers(name, values, route)
        require([results[name, x] for x in INPUTS] == expected, f"{tag} {name} result or sentinel")
    if reject:
        require(not raw and not managed, f"{tag} dispatched before rejection")
    print(f"PASS {tag}: {len(results)} rows ({'refused' if reject else 'matched'})", flush=True)
    return raw, managed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for opt in ("hosts", "runtime", "context", "out"):
        parser.add_argument("--" + opt, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE / "RuntimeServices.cs")
    parser.add_argument("--plan-h", type=Path, default=REPO / "src/vm/typed/plan.h")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()

    hosts = args.hosts.resolve()
    runtime = args.runtime.resolve()
    context = args.context.resolve()
    plan_h = args.plan_h.resolve()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")

    facade, core = framework(runtime)
    interop = runtime / "System.Runtime.InteropServices.dll"
    require(digest(interop) == INTEROP, "wrong System.Runtime.InteropServices.dll")
    check_definitions(core)
    images = [facade, interop, core]

    caller, selected = prepare(runtime, out, args.source.resolve())
    archived = archived_callers(out)

    # 1. Baseline failure reproduction (before fix).
    dotnet = runtime.parents[2] / "dotnet.exe"
    archived_oracles = []
    for dll, folder in zip(archived, ("orig", "ren"), strict=True):
        proc = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", dll],
                              cwd=out, capture_output=True, timeout=120, check=True)
        lines = [r.split("\t") for r in proc.stdout.decode().splitlines()]
        archived_oracles.append({row[1]: list(map(int, row[2:])) for row in lines})

    if args.baseline:
        baseline = args.baseline.resolve()
        exercise(baseline, out, "baseline-services", images, caller, selected, reject=True)
        for variant, (dll, folder, oracle) in enumerate(zip(archived, ("orig", "ren"), archived_oracles, strict=True)):
            refuse = ("Bytes", "Methods", "ComAvailable") if variant == 0 else ("Volume", "Count", "Present")
            exercise(baseline, out, "baseline-archived-" + folder, images, dll, oracle,
                     expected_reject_names=refuse)

    # 2. Positive dual-host verification + exact audit trace verification.
    forward_raw, forward_managed = exercise(hosts, out, "linked", images, caller, selected)
    check_runtime_services_trace(caller, plan_h, forward_raw, forward_managed)

    # 3. Load-order independence (reverse order produces byte-identical traces).
    rev_raw, rev_managed = exercise(hosts, out, "reverse", images[::-1], caller, selected)
    require((rev_raw, rev_managed) == (forward_raw, forward_managed), "load order trace drift")

    # 4. Archived TASK-054 callers (ReadOnlyCalls.dll + OtherQueries.dll): all 8 methods pass on both hosts!
    for variant, (dll, folder, oracle) in enumerate(zip(archived, ("orig", "ren"), archived_oracles, strict=True)):
        a_raw, a_managed = exercise(hosts, out, "archived-" + folder, images, dll, oracle)
        check_archived_trace(dll, variant, plan_h, a_raw, a_managed)
        ar_raw, ar_managed = exercise(hosts, out, "archived-rev-" + folder, images[::-1], dll, oracle)
        require((ar_raw, ar_managed) == (a_raw, a_managed), "archived reverse order drift")

    # 5. Direct CoreLib caller (no facade loaded, authentic CoreLib only -> passes; tampered CoreLib -> refuses).
    direct_dll = build_direct_corelib_caller(runtime, out)
    direct_cases = {"DirectJitBytes": INPUTS, "DirectJitMethods": INPUTS, "DirectCom": INPUTS}
    d_raw, d_managed = exercise(hosts, out, "direct-corelib", [core], direct_dll, direct_cases)
    require(not d_managed and len(d_raw) == 30, "direct CoreLib trace check")
    tampered_core = changed_image(core, out)
    exercise(hosts, out, "direct-tampered-corelib", [tampered_core], direct_dll, direct_cases, reject=True)

    # 6. Unsigned user-defined shadow types are NOT hijacked by platform InternalCall bindings!
    shadow_lib, shadow_app = build_unsigned_shadow(runtime, out)
    shadow_cases = {"ShadowJit": (456, 123, 123, 123, 123), "ShadowCom": (77, 77, 77, 77, 77)}
    s_raw, s_managed = exercise(hosts, out, "unsigned-shadow", [*images, shadow_lib], shadow_app, shadow_cases)
    op_jit = service_opcode_from(plan_h, "LinkedJitInfo")
    op_com = service_opcode_from(plan_h, "LinkedMarshalCleanup")
    require(all(row[2] not in (op_jit, op_com) for row in s_raw), "unsigned shadow hijacked by VM service")
    shadow_sha = digest(shadow_lib)
    require(len(s_managed) == 20 and sum(r[-1] == "return" for r in s_managed) == 10 and
            all(r[5] == shadow_sha for r in s_managed),
            f"unsigned shadow should execute managed user IL: {s_managed[:4]}")

    # 7. Refusal matrix (missing, duplicate, tampered facades/CoreLib, wrong signatures, callvirt).
    tampered_runtime = changed_image(facade, out)
    tampered_interop = changed_image(interop, out)
    jit_subset = {k: selected[k] for k in ("JitBytesGlobal", "JitMethodsGlobal")}
    com_subset = {k: selected[k] for k in ("ComCleanup", "ComBoolean")}
    both_subset = jit_subset | com_subset

    bad_jit_arg = mutate_memberref_signature(
        caller, out, "bad-jit-arg", ("GetCompiledILBytes", "GetCompiledMethodCount"), "00010a02", "00010a08")
    bad_jit_ret = mutate_memberref_signature(
        caller, out, "bad-jit-ret", ("GetCompiledILBytes", "GetCompiledMethodCount"), "00010a02", "00010b02")
    bad_com_ret = mutate_memberref_signature(
        caller, out, "bad-com-ret", ("AreComObjectsAvailableForCleanup",), "000002", "000008")
    bad_jit_virt = mutate_call_to_callvirt(caller, out, "bad-jit-virt", "JitBytesGlobal")
    bad_com_virt = mutate_call_to_callvirt(caller, out, "bad-com-virt", "ComBoolean")

    for tag, deps, app, rows in (
        ("refuse-none", [], caller, both_subset),
        ("refuse-missing-core", [facade, interop], caller, both_subset),
        ("refuse-missing-runtime", [interop, core], caller, jit_subset),
        ("refuse-missing-interop", [facade, core], caller, com_subset),
        ("refuse-dup-core", [*images, core], caller, both_subset),
        ("refuse-dup-runtime", [*images, facade], caller, jit_subset),
        ("refuse-dup-interop", [*images, interop], caller, com_subset),
        ("refuse-tampered-core", [facade, interop, tampered_core], caller, both_subset),
        ("refuse-tampered-runtime", [tampered_runtime, interop, core], caller, jit_subset),
        ("refuse-tampered-interop", [facade, tampered_interop, core], caller, com_subset),
        ("refuse-wrong-jit-arg", images, bad_jit_arg, jit_subset),
        ("refuse-wrong-jit-ret", images, bad_jit_ret, jit_subset),
        ("refuse-wrong-com-ret", images, bad_com_ret, com_subset),
        ("refuse-callvirt-jit", images, bad_jit_virt, {"JitBytesGlobal": selected["JitBytesGlobal"]}),
        ("refuse-callvirt-com", images, bad_com_virt, {"ComBoolean": selected["ComBoolean"]}),
    ):
        exercise(hosts, out, tag, deps, app, rows, reject=True)

    # Partial dependency isolation: missing interop still allows JitInfo; missing runtime still allows Marshal.
    exercise(hosts, out, "partial-jit-only", [facade, core], caller, jit_subset)
    exercise(hosts, out, "partial-com-only", [interop, core], caller, com_subset)

    # 8. C++ public ABI lifecycle, incremental recovery, and verifier/executor tamper tests.
    proc = subprocess.run(
        [str(context), str(caller), str(facade), str(interop), str(core), str(archived[0]), str(archived[1])],
        cwd=out, capture_output=True, text=True, timeout=120,
    )
    (out / "context.out").write_text(proc.stdout, encoding="utf-8")
    (out / "context.err").write_text(proc.stderr, encoding="utf-8")
    require(proc.returncode == 0 and not proc.stderr and proc.stdout.strip().startswith("PASS "),
            f"context probe failed rc={proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    print(proc.stdout.strip(), flush=True)
    print("PASS ALL JitInfo and Marshal InternalCall VM service boundary checks")


if __name__ == "__main__":
    main()
