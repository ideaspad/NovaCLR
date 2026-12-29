"""Verify System.Lazy<T> & System.LazyHelper execution via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/lazy_linked.py --hosts DIR --runtime FX --out NEW [--recovery EXE]
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
RT_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)

POSITIVE_NAMES = (
    "Control",
    "IntValue",
    "LongFactory",
    "StructFactory",
    "StringFactory",
    "NullPayloadAndToString",
    "ClassDefaultAndDerived",
    "NoDefaultCtorThrows",
    "AllConstructorsAndModes",
    "RecursiveThrows",
    "RecursivePublicationOnly",
    "ExceptionCacheVsPubOnly",
    "ArgumentAndNullGuards",
    "FactoryClosureReleased",
    "MetadataUpcast",
)


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run_dotnet(cmd, cwd, tiered=None):
    env = {k: v for k, v in os.environ.items()
           if k.upper() not in {"COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION"}}
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    env["DOTNET_NOLOGO"] = "1"
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    res = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, timeout=180)
    if res.returncode != 0:
        raise RuntimeError(f"Command failed (rc={res.returncode}): {cmd}\n{res.stdout}\n{res.stderr}")
    return res.stdout


def build_and_oracle(runtime: Path, out: Path, source: Path):
    sdk_root = runtime.parents[2]
    csc = sdk_root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = sdk_root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dotnet = sdk_root / "dotnet.exe"

    app = out / "LazyCases.dll"
    run_dotnet([
        str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+", "/deterministic+",
        "/optimize+", "/debug-", "/langversion:14", "/warnaserror+", "/target:library",
        f"/out:{app}", f"/r:{ref / 'System.Runtime.dll'}", str(source),
    ], out)

    runner_cs = out / "OracleRunner.cs"
    names_lit = ", ".join(f'"{n}"' for n in POSITIVE_NAMES)
    runner_cs.write_text(f"""using System;
using System.IO;
using System.Reflection;

class OracleRunner
{{
    static readonly int[] Inputs = {{ 0, 1, -1, int.MinValue, int.MaxValue }};
    static readonly string[] Names = {{ {names_lit} }};
    static void Main(string[] args)
    {{
        var asm = Assembly.LoadFrom(args[0]);
        var t = asm.GetType("LazyCases");
        foreach (var n in Names)
        {{
            var m = t.GetMethod(n);
            var vals = new string[Inputs.Length];
            for (int i = 0; i < Inputs.Length; i++)
                vals[i] = ((int)m.Invoke(null, new object[] {{ Inputs[i] }})).ToString();
            Console.WriteLine($"LazyCases\\t{{n}}\\t{{string.Join("\\t", vals)}}");
        }}
    }}
}}
""", encoding="utf-8")

    runner_dll = out / "OracleRunner.dll"
    run_dotnet([
        str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+", "/optimize+",
        "/target:exe", f"/out:{runner_dll}",
        f"/r:{ref / 'System.Runtime.dll'}", f"/r:{ref / 'System.Console.dll'}", str(runner_cs),
    ], out)
    runner_dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({
        "runtimeOptions": {
            "tfm": "net10.0",
            "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"},
        }
    }), encoding="ascii")

    t1 = run_dotnet([str(dotnet), "exec", "--fx-version", "10.0.14", str(runner_dll), str(app)], out, tiered=1)
    t0 = run_dotnet([str(dotnet), "exec", "--fx-version", "10.0.14", str(runner_dll), str(app)], out, tiered=0)
    require(t1 == t0, f"Oracle tiered=1 vs tiered=0 mismatch!\nt1:\n{t1}\nt0:\n{t0}")
    cases_tsv = out / "cases.tsv"
    cases_tsv.write_text(t1.replace("\r\n", "\n"), encoding="ascii")

    oracle = {}
    for line in t1.strip().splitlines():
        cls, name, *vals = line.split("\t")
        require(cls == "LazyCases" and len(vals) == 5, f"bad oracle row: {line}")
        oracle[name] = [int(v) for v in vals]
    require(tuple(oracle.keys()) == POSITIVE_NAMES, "oracle method mismatch")
    print(f"ORACLE .NET 10.0.14 (tiered=1==0) PASS: {len(oracle)} methods, {len(oracle) * 5} rows")
    return app, cases_tsv, oracle


def run_host(host: Path, deps, app: Path, tsv: Path, raw: Path = None, managed: Path = None):
    cmd = [str(host)]
    for d in deps:
        cmd += ["--load", str(d)]
    cmd += [str(app), str(tsv)]
    if raw is not None:
        cmd.append(str(raw))
    if managed is not None:
        cmd.append(str(managed))
    return subprocess.run(cmd, capture_output=True, text=True, timeout=180)


def run_dual(hosts: Path, deps, app: Path, tsv: Path, out: Path, tag: str, expect_ok=True):
    plain_exe = hosts / "priority_plain.exe"
    audit_exe = hosts / "bcl_audit_host.exe"
    raw = out / f"{tag}_raw.tsv"
    managed = out / f"{tag}_managed.tsv"
    r_plain = run_host(plain_exe, deps, app, tsv)
    r_audit = run_host(audit_exe, deps, app, tsv, raw, managed)
    require(r_plain.returncode == r_audit.returncode,
            f"{tag}: plain rc={r_plain.returncode} != audit rc={r_audit.returncode}")
    require(r_plain.stdout == r_audit.stdout,
            f"{tag}: plain vs audit stdout mismatch!\nPLAIN:\n{r_plain.stdout}\nAUDIT:\n{r_audit.stdout}")
    if expect_ok:
        require(r_plain.returncode == 0,
                f"{tag}: failed rc={r_plain.returncode}\nSTDOUT:\n{r_plain.stdout}\nSTDERR:\n{r_plain.stderr}")
        require(not r_plain.stderr.strip() and not r_audit.stderr.strip(),
                f"{tag}: unexpected stderr:\n{r_plain.stderr}\n{r_audit.stderr}")
    return r_plain, r_audit, raw, managed


def audit_managed_events(managed: Path, raw: Path, core_sha: str):
    raw_lines = [l.split("\t") for l in raw.read_text(encoding="utf-8").splitlines() if l.strip()]
    # Ensure ZERO native SyncPrimitive (10131) Lazy hits anywhere in raw.tsv!
    sync_hits = [r for r in raw_lines if len(r) >= 3 and r[2].upper() == "10131"]
    require(not sync_hits, f"Found forbidden native SyncPrimitive 10131 fallback hits: {sync_hits[:5]}")

    lines = [l.split("\t") for l in managed.read_text(encoding="utf-8").splitlines() if l.strip()]
    require(len(lines) > 0, "managed.tsv is empty")

    # Verify balanced enter/(return|unwind) and callback/(callback-return|callback-unwind) stack per entry
    stacks = {}
    counts = Counter()
    services = Counter()
    callbacks = Counter()
    lazy_events = 0
    for row in lines:
        require(len(row) == 9, f"malformed managed.tsv row: {row}")
        entry, src_sha, caller, site, operand, tgt_sha, callee, member, ev = row
        require(ev in ("enter", "return", "unwind", "service", "throw",
                       "callback", "callback-return", "callback-unwind"),
                f"unexpected event: {ev}")
        if member.startswith(("System.Lazy`1::", "System.Lazy`2::", "System.LazyHelper::",
                              "System.SR::get_Lazy_", "System.Threading.Monitor::",
                              "System.Runtime.ExceptionServices.ExceptionDispatchInfo::",
                              "System.ArgumentNullException::Throw")):
            require(tgt_sha == core_sha, f"wrong CoreLib target hash on {member}: {tgt_sha}")
            lazy_events += 1
        st = stacks.setdefault(entry, [])
        if ev == "enter":
            st.append(("frame", callee, member))
            counts[member] += 1
        elif ev in ("return", "unwind"):
            require(st, f"unmatched {ev} for {member} in {entry}")
            top_kind, top_callee, top_member = st.pop()
            require((top_kind, top_callee, top_member) == ("frame", callee, member),
                    f"mismatched stack in {entry}: expected {(top_kind, top_callee, top_member)}, got {('frame', callee, member)}")
        elif ev == "callback":
            st.append(("callback", callee, member))
            callbacks[member] += 1
        elif ev in ("callback-return", "callback-unwind"):
            require(st, f"unmatched {ev} for {member} in {entry}")
            top_kind, top_callee, top_member = st.pop()
            require((top_kind, top_callee, top_member) == ("callback", callee, member),
                    f"mismatched callback stack in {entry}: expected {(top_kind, top_callee, top_member)}, got {('callback', callee, member)}")
        elif ev == "service":
            services[member] += 1

    for entry, st in stacks.items():
        require(not st, f"unclosed frames in {entry}: {st}")

    # Assert EVERY core Lazy<T> / LazyHelper / SR / Monitor / EDI / ArgNull method genuinely executed!
    required_methods = [
        "System.Lazy`1::.ctor",
        "System.Lazy`1::get_Value",
        "System.Lazy`1::get_IsValueCreated",
        "System.Lazy`1::ToString",
        "System.Lazy`1::CreateValue",
        "System.Lazy`1::ViaConstructor",
        "System.Lazy`1::ViaFactory",
        "System.Lazy`1::ExecutionAndPublication",
        "System.Lazy`1::PublicationOnly",
        "System.Lazy`1::PublicationOnlyViaConstructor",
        "System.Lazy`1::PublicationOnlyViaFactory",
        "System.Lazy`1::CreateViaDefaultConstructor",
        "System.Lazy`2::.ctor",
        "System.Lazy`2::get_Metadata",
        "System.LazyHelper::.cctor",
        "System.LazyHelper::.ctor",
        "System.LazyHelper::get_State",
        "System.LazyHelper::Create",
        "System.LazyHelper::ThrowException",
        "System.LazyHelper::CreateViaDefaultConstructor",
        "System.LazyHelper::GetModeFromIsThreadSafe",
        "System.SR::get_Lazy_ToString_ValueNotCreated",
        "System.SR::get_Lazy_Value_RecursiveCallsToValue",
        "System.SR::get_Lazy_ctor_ModeInvalid",
        "System.SR::get_Lazy_CreateValue_NoParameterlessCtorForT",
        "System.ArgumentNullException::ThrowIfNull",
        "System.ArgumentNullException::Throw",
        "System.Threading.Monitor::Enter",
        "System.Threading.Monitor::Exit",
        "System.Runtime.ExceptionServices.ExceptionDispatchInfo::Capture",
        "System.Runtime.ExceptionServices.ExceptionDispatchInfo::Throw",
    ]
    missing = [m for m in required_methods if counts[m] == 0]
    require(not missing, f"Missing expected CoreLib IL executions in managed.tsv: {missing}")

    required_services = [
        "System.Threading.Monitor::TryEnter_FastPath",
        "System.Threading.Monitor::Exit_FastPath",
        "System.Threading.Interlocked::CompareExchange",
        "System.Activator::CreateInstance",
        "System.SR::GetResourceString",
    ]
    missing_svc = [s for s in required_services if services[s] == 0]
    require(not missing_svc, f"Missing expected CoreLib service boundaries: {missing_svc}")

    print(f"AUDIT PASS: {len(lines)} total managed events ({lazy_events} Lazy/CoreLib events), "
          f"{len(required_methods)}/{len(required_methods)} CoreLib methods executed, "
          f"0 native 10131 fallbacks, 100% balanced enter/return/unwind!")
    return counts, services


def write_subset_tsv(path: Path, oracle: dict, names):
    lines = []
    for n in names:
        vals = "\t".join(str(v) for v in oracle[n])
        lines.append(f"LazyCases\t{n}\t{vals}\n")
    path.write_text("".join(lines), encoding="ascii")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--hosts", type=Path, required=True)
    p.add_argument("--runtime", type=Path, required=True)
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--source", type=Path, default=Path(__file__).with_name("LazyCases.cs"))
    p.add_argument("--recovery", type=Path, default=None)
    args = p.parse_args()

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    rt = args.runtime / "System.Runtime.dll"
    core = args.runtime / "System.Private.CoreLib.dll"
    require(sha256_file(rt) == RT_SHA, "System.Runtime.dll digest mismatch")
    require(sha256_file(core) == CORE_SHA, "System.Private.CoreLib.dll digest mismatch")

    app, cases_tsv, oracle = build_and_oracle(args.runtime, out, args.source.resolve())

    # 1. Positive dual-host forward + reverse load order
    fwd_p, fwd_a, fwd_raw, fwd_mgr = run_dual(args.hosts, [rt, core], app, cases_tsv, out, "forward", expect_ok=True)
    rev_p, rev_a, rev_raw, rev_mgr = run_dual(args.hosts, [core, rt], app, cases_tsv, out, "reverse", expect_ok=True)
    require(fwd_p.stdout == rev_p.stdout, "forward vs reverse stdout mismatch")
    require(fwd_mgr.read_bytes() == rev_mgr.read_bytes(), "forward vs reverse managed.tsv mismatch")
    audit_managed_events(fwd_mgr, fwd_raw, CORE_SHA)
    print("DUAL-HOST FORWARD & REVERSE PARITY PASS (byte-identical)")

    # 2. Refusal controls (no CoreLib, standalone, no Runtime) -> IntValue status=5, Control PASS 5/5!
    refuse_tsv = out / "refuse_cases.tsv"
    write_subset_tsv(refuse_tsv, oracle, ("IntValue", "StructFactory", "Control"))
    for tag, deps in (
        ("missing_corelib", [rt]),
        ("standalone_none", []),
        ("missing_runtime", [core]),
    ):
        rp, ra, rraw, rmgr = run_dual(args.hosts, deps, app, refuse_tsv, out, tag, expect_ok=False)
        require(rp.returncode != 0, f"{tag}: expected failure rc")
        require("PASS LazyCases::Control 5" in rp.stdout, f"{tag}: Control did not recover\n{rp.stdout}")
        require("PASS LazyCases::IntValue" not in rp.stdout and "PASS LazyCases::StructFactory" not in rp.stdout,
                f"{tag}: Lazy unexpectedly passed!\n{rp.stdout}")
        require(rp.stderr.count("status=5") == 10, f"{tag}: expected 10 status=5 refusals\n{rp.stderr}")
        require(not rmgr.read_text(encoding="utf-8").strip(), f"{tag}: emitted managed events on refusal!")
        print(f"REFUSAL {tag} PASS (10/10 status=5, Control 5/5 recovered, 0 events)")

    # 3. Structural CoreLib tamper refusals
    core_bytes = core.read_bytes()
    # Exact locked .NET 10.0.14 IL bytes of Lazy`1::get_IsValueCreated (0x060018FF) & get_Value (0x06001900)
    il_is_created = bytes.fromhex("02FE137B4207000A14FE012A")
    il_get_value = bytes.fromhex("02FE137B4207000A2C0702284E07000A2A027B4007000A2A")
    il_get_mode_bool = bytes.fromhex("022D02162A182A")
    require(core_bytes.count(il_is_created) == 1, "unique get_IsValueCreated IL")
    require(core_bytes.count(il_get_value) == 1, "unique get_Value IL")
    require(core_bytes.count(il_get_mode_bool) == 1, "unique GetModeFromIsThreadSafe IL")

    tamper_bad_op = out / "tampered_bad_op_corelib.dll"
    # Replace final ret (2A) in get_Value with invalid opcode 0xFF -> status=3 (INVALID_IMAGE)
    tamper_bad_op.write_bytes(core_bytes.replace(il_get_value, il_get_value[:-1] + b"\xff"))
    rp, ra, _, rmgr = run_dual(args.hosts, [rt, tamper_bad_op], app, refuse_tsv, out, "tamper_bad_op", expect_ok=False)
    require("PASS LazyCases::Control 5" in rp.stdout and rp.stderr.count("status=3") == 10,
            f"tamper_bad_op mismatch:\n{rp.stdout}\n{rp.stderr}")
    require(not rmgr.read_text(encoding="utf-8").strip(), "tamper_bad_op executed CoreLib IL!")
    print("REFUSAL tamper_bad_op PASS (10/10 status=3 INVALID_IMAGE, Control 5/5 recovered, 0 events)")

    # Tamper #2: stack mismatch (pop extra value in get_IsValueCreated: replace ldnull 14 with pop 26) -> status=5
    tamper_stack = out / "tampered_stack_corelib.dll"
    tamper_stack.write_bytes(core_bytes.replace(il_is_created, il_is_created[:8] + b"\x26" + il_is_created[9:]))
    rp, ra, _, rmgr = run_dual(args.hosts, [rt, tamper_stack], app, refuse_tsv, out, "tamper_stack", expect_ok=False)
    require("PASS LazyCases::Control 5" in rp.stdout and rp.stderr.count("status=5") == 10,
            f"tamper_stack mismatch:\n{rp.stdout}\n{rp.stderr}")
    require(not rmgr.read_text(encoding="utf-8").strip(), "tamper_stack executed CoreLib IL!")
    print("REFUSAL tamper_stack PASS (10/10 status=5 UNSUPPORTED, Control 5/5 recovered, 0 events)")

    # Tamper #3a: CoreLib strong-name identity tamper (corrupt public key blob -> wrong PKT) -> refused at load
    core_pk_prefix = bytes.fromhex("00240000048000009400000006020000002400005253413100040000010001008d56c76f9e864938")
    require(core_bytes.count(core_pk_prefix) == 1, "expected unique CoreLib public key prefix")
    tamper_id = out / "tampered_identity_corelib.dll"
    tamper_id.write_bytes(core_bytes.replace(core_pk_prefix, core_pk_prefix[:-1] + b"\x39", 1))
    rp, ra, _, rmgr = run_dual(args.hosts, [rt, tamper_id], app, refuse_tsv, out, "tamper_identity", expect_ok=False)
    require(rp.returncode != 0 and "status=3" in rp.stderr,
            f"tamper_identity mismatch:\n{rp.stdout}\n{rp.stderr}")
    require("PASS LazyCases::IntValue" not in rp.stdout and "PASS LazyCases::StructFactory" not in rp.stdout,
            f"tamper_identity unexpectedly ran Lazy!\n{rp.stdout}")
    require((not rmgr.exists()) or (not rmgr.read_text(encoding="utf-8").strip()),
            "tamper_identity executed CoreLib IL!")
    print("REFUSAL tamper_identity PASS (forged CoreLib PKT refused at load status=3, 0 events)")

    # Tamper #3b: Valid spoof assembly named System.Private.CoreLib.dll (unsigned, wrong PKT) -> 10/10 status=5, Control 5/5!
    spoof_dir = out / "spoof_corelib"
    spoof_dir.mkdir(parents=True, exist_ok=True)
    (spoof_dir / "System.Private.CoreLib.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <AssemblyName>System.Private.CoreLib</AssemblyName>\n"
        "    <Version>10.0.0.0</Version>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    (spoof_dir / "Spoof.cs").write_text("public static class SpoofMarker { public static int Ping(int x) => x; }\n",
                                         encoding="utf-8")
    r_spoof = subprocess.run(["dotnet", "build", str(spoof_dir / "System.Private.CoreLib.csproj"),
                              "-c", "Release", "--nologo", "-v", "quiet"],
                             capture_output=True, text=True, timeout=120)
    require(r_spoof.returncode == 0, f"spoof CoreLib build failed:\n{r_spoof.stdout}\n{r_spoof.stderr}")
    spoof_dll = spoof_dir / "bin" / "Release" / "net10.0" / "System.Private.CoreLib.dll"
    rp, ra, _, rmgr = run_dual(args.hosts, [rt, spoof_dll], app, refuse_tsv, out, "spoof_corelib", expect_ok=False)
    require("PASS LazyCases::Control 5" in rp.stdout and rp.stderr.count("status=5") == 10,
            f"spoof_corelib mismatch:\n{rp.stdout}\n{rp.stderr}")
    require(not rmgr.read_text(encoding="utf-8").strip(), "spoof_corelib executed CoreLib IL!")
    print("REFUSAL spoof_corelib PASS (unsigned System.Private.CoreLib.dll refused 10/10 status=5, Control 5/5 recovered, 0 events)")

    # 4. LIVE SEMANTIC CORELIB IL MUTATION PROOF (proves zero shadow C++ implementation!)
    # Flip `ceq` (FE 01) -> `cgt.un` (FE 03) in Lazy<T>::get_IsValueCreated!
    # Valid IL, reverses IsValueCreated -> MetadataUpcast and AllConstructorsAndModes
    # both flip from their normal oracle results to -1 on all 5 inputs!
    mut_is_created = il_is_created[:-3] + b"\xfe\x03\x2a"
    mut_core = out / "mutated_semantic_corelib.dll"
    mut_core.write_bytes(core_bytes.replace(il_is_created, mut_is_created))
    mut_tsv = out / "mut_cases.tsv"
    mut_tsv.write_text(
        "LazyCases\tMetadataUpcast\t-1\t-1\t-1\t-1\t-1\n"
        "LazyCases\tAllConstructorsAndModes\t-1\t-1\t-1\t-1\t-1\n"
        f"LazyCases\tControl\t" + "\t".join(str(v) for v in oracle["Control"]) + "\n",
        encoding="ascii",
    )
    rp, ra, _, mmgr = run_dual(args.hosts, [rt, mut_core], app, mut_tsv, out, "live_mutation", expect_ok=True)
    require("PASS LazyCases::MetadataUpcast 5" in rp.stdout and
            "PASS LazyCases::AllConstructorsAndModes 5" in rp.stdout and
            "PASS LazyCases::Control 5" in rp.stdout,
            f"live semantic mutation did not observe flipped CoreLib IL!\n{rp.stdout}\n{rp.stderr}")
    print("LIVE SEMANTIC IL MUTATION PROOF PASS (flipped get_IsValueCreated ceq->cgt.un => MetadataUpcast & AllConstructorsAndModes==-1 on all 5 inputs!)")

    # 5. Public C ABI same-context recovery test
    recovery_exe = args.recovery or (args.hosts / "lazy_recovery.exe")
    if recovery_exe.exists():
        res = subprocess.run([str(recovery_exe), str(app), str(rt), str(core), str(tamper_bad_op)],
                             capture_output=True, text=True, timeout=120)
        require(res.returncode == 0, f"lazy_recovery failed rc={res.returncode}\n{res.stdout}\n{res.stderr}")
        print(res.stdout.strip())

    # Cleanup large CoreLib copies
    for tmp in (tamper_bad_op, tamper_stack, tamper_id, mut_core):
        tmp.unlink(missing_ok=True)

    print("ALL Z807 LINKED LAZY<T> CHECKS PASSED!")


if __name__ == "__main__":
    main()
