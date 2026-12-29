"""TASK-030/038/054. Differential and audit verification for System.AggregateException on .NET 10.0.14.

python -B tests/compat/bcl_audit/aggregate_exception.py --hosts HOSTS --runtime FX --out NEW
HOSTS contains priority_plain.exe and bcl_audit_host.exe. FX is Windows x64
shared/Microsoft.NETCore.App/10.0.14 with matching SDK 10.0.403 and ref pack.
Verifies original CoreLib IL execution across all constructors, ReadOnlyCollection<Exception>,
InnerException, Flatten, Handle, GetBaseException, Message/ValueStringBuilder, GC rooting,
live CoreLib #US reads, preflight refusals and same-context recovery.
"""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import subprocess
import sys

RUNTIME = "System.Runtime.dll"
CORE = "System.Private.CoreLib.dll"
IMAGES = {
    RUNTIME: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    CORE: "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
}
METHODS = (
    "CtorOverloads",
    "CtorValidation",
    "ReadOnlyView",
    "FlattenDeep",
    "FlattenDerived",
    "HandleBehavior",
    "BaseException",
    "MessageFormatting",
    "GcNestedTree",
    "RecoveryProbe",
)
INPUTS = (0, 1, -1, -2147483648, 2147483647)

# Same-image CoreLib virtual dispatches where declared operand differs from runtime target.
VIRTUAL_CALLS = {
    (IMAGES[CORE], "06000BFE", "IL_004B", "060005AE", IMAGES[CORE], "06000C00", "System.AggregateException::get_Message"),
    (IMAGES[CORE], "06000C00", "IL_0058", "060005AE", IMAGES[CORE], "06000C00", "System.AggregateException::get_Message"),
    (IMAGES[CORE], "06000C00", "IL_0090", "060006EF", IMAGES[CORE], "06004C07", "System.Text.ValueStringBuilder::ToString"),
}

REQUIRED_CORELIB_METHODS = {
    ("06000BF0", "System.AggregateException::.ctor"),
    ("06000BF1", "System.AggregateException::.ctor"),
    ("06000BF2", "System.AggregateException::.ctor"),
    ("06000BF3", "System.AggregateException::.ctor"),
    ("06000BF4", "System.AggregateException::.ctor"),
    ("06000BF5", "System.AggregateException::.ctor"),
    ("06000BF6", "System.AggregateException::.ctor"),
    ("06000BF7", "System.AggregateException::.ctor"),
    ("06000BFC", "System.AggregateException::GetBaseException"),
    ("06000BFD", "System.AggregateException::get_InnerExceptions"),
    ("06000BFE", "System.AggregateException::Handle"),
    ("06000BFF", "System.AggregateException::Flatten"),
    ("06000C00", "System.AggregateException::get_Message"),
    ("0600A1A4", "System.Collections.ObjectModel.ReadOnlyCollection`1::.ctor"),
    ("0600A1A6", "System.Collections.ObjectModel.ReadOnlyCollection`1::get_Count"),
    ("0600A1A7", "System.Collections.ObjectModel.ReadOnlyCollection`1::get_Item"),
    ("06000311", "System.SZArrayHelper::get_Count"),
    ("06000312", "System.SZArrayHelper::get_Item"),
    ("06002452", "System.ThrowHelper::ThrowArgumentOutOfRange_IndexMustBeLessException"),
    ("06000C95", "System.ArgumentNullException::.ctor"),
    ("06000C99", "System.ArgumentNullException::ThrowIfNull"),
    ("06000C9D", "System.ArgumentNullException::Throw"),
    ("06000C87", "System.ArgumentException::.ctor"),
    ("06000C8A", "System.ArgumentException::.ctor"),
    ("0600243E", "System.SystemException::.ctor"),
    ("060005AA", "System.Exception::.ctor"),
    ("060005AB", "System.Exception::.ctor"),
    ("060005AC", "System.Exception::.ctor"),
    ("060005AE", "System.Exception::get_Message"),
    ("060005B2", "System.Exception::get_InnerException"),
    ("060005BC", "System.Exception::set_HResult"),
    ("060005BD", "System.Exception::GetType"),
    ("060006ED", "System.Object::.ctor"),
    ("06001F66", "System.SR::get_AggregateException_ctor_DefaultMessage"),
    ("06001F67", "System.SR::get_AggregateException_ctor_InnerExceptionNull"),
    ("06002132", "System.SR::get_ArgumentNull_Generic"),
    ("06004BFE", "System.Text.ValueStringBuilder::.ctor"),
    ("06004C00", "System.Text.ValueStringBuilder::get_Length"),
    ("06004C01", "System.Text.ValueStringBuilder::set_Length"),
    ("06004C07", "System.Text.ValueStringBuilder::ToString"),
    ("06004C0D", "System.Text.ValueStringBuilder::Append"),
    ("06004C0E", "System.Text.ValueStringBuilder::Append"),
    ("06004C0F", "System.Text.ValueStringBuilder::AppendSlow"),
    ("06004C14", "System.Text.ValueStringBuilder::Grow"),
    ("06004C15", "System.Text.ValueStringBuilder::Dispose"),
}

REQUIRED_THROWS = {
    ("06000BF3", "IL_0015", "System.AggregateException::.ctor"),
    ("06000BF4", "IL_0015", "System.AggregateException::.ctor"),
    ("06000BF6", "IL_0011", "System.AggregateException::.ctor"),
    ("06000BF7", "IL_004C", "System.AggregateException::.ctor"),
    ("06000BFE", "IL_005C", "System.AggregateException::Handle"),
    ("06000C9D", "IL_0006", "System.ArgumentNullException::Throw"),
    ("06002452", "IL_0008", "System.ThrowHelper::ThrowArgumentOutOfRange_IndexMustBeLessException"),
}


def require(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def find_parse_events():
    candidates = [
        Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit",
    ]
    for folder in candidates:
        if (folder / "linked_events.py").is_file():
            sys.path.insert(0, str(folder))
            from linked_events import parse_events
            return parse_events
    raise RuntimeError("unable to locate tools/compat/bcl_audit/linked_events.py")


def child_env(out):
    tmp = out / "_tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["TEMP"] = env["TMP"] = env["DOTNET_CLI_HOME"] = str(tmp)
    return env


def prepare(runtime, out):
    for name, expected in IMAGES.items():
        require(digest(runtime / name) == expected, f"unexpected {name} digest")
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = Path(__file__).resolve().with_name("AggregateChecks.cs.in")
    require(source.is_file(), f"missing {source}")
    caller = out / "AggregateChecks.dll"
    refs = [
        f"/r:{pack / (name + '.dll')}"
        for name in (
            "System.Runtime",
            "System.Console",
            "System.Collections",
            "System.ObjectModel",
            "System.Diagnostics.StackTrace",
        )
    ]
    env = child_env(out)
    subprocess.run(
        [
            str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+",
            "/optimize+", "/deterministic+", "/langversion:14", "/parallel-",
            "/target:exe", f"/out:{caller}", *refs, str(source),
        ],
        cwd=out, env=env, timeout=120, check=True,
    )
    caller.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii",
    )
    oracle = subprocess.run(
        [str(dotnet), "exec", "--fx-version", "10.0.14", str(caller)],
        cwd=out, env=env, capture_output=True, timeout=90, check=True,
    )
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(METHODS) and all(r[0] == "AggregateChecks" and len(r) == 7 for r in rows),
            f"unexpected oracle rows: {rows}")
    expected = {r[1]: [int(v) for v in r[2:]] for r in rows}
    require(expected["BaseException"] == [1, 2, 3, 4, 5], f"BaseException oracle drift: {expected['BaseException']}")
    require(expected["ReadOnlyView"][2:] == [-100, -100, 100], f"ReadOnlyView OOR drift: {expected['ReadOnlyView']}")
    require(expected["RecoveryProbe"] == [7, 10, 4, -2147483641, -2147483644],
            f"RecoveryProbe oracle drift: {expected['RecoveryProbe']}")
    return caller, expected


def write_cases(path, names, values):
    text = "".join(
        "AggregateChecks\t" + name + "\t" + "\t".join(str(v) for v in values[name]) + "\n"
        for name in names
    )
    path.write_text(text, encoding="ascii")
    return path


def run_dual(hosts, deps, caller, cases, out, label, expect_rc=0):
    loads = [item for dep in deps for item in ("--load", str(dep))]
    env = child_env(out)
    logs = {}
    dispatch = out / f"{label}.dispatch.tsv"
    managed = out / f"{label}.managed.tsv"
    for name in ("priority_plain.exe", "bcl_audit_host.exe"):
        extra = [str(dispatch), str(managed)] if "audit" in name else []
        proc = subprocess.run(
            [str(hosts / name), *loads, str(caller), str(cases), *extra],
            cwd=out, env=env, capture_output=True, timeout=180,
        )
        combined = proc.stdout + proc.stderr
        (out / f"{label}.{name}.log").write_bytes(combined)
        require(proc.returncode == expect_rc, f"{label} {name} rc={proc.returncode} (want {expect_rc})\n{combined.decode(errors='replace')}")
        require(b"sentinel overwritten" not in combined, f"{label} {name} sentinel overwritten")
        logs[name] = combined
    require(logs["priority_plain.exe"] == logs["bcl_audit_host.exe"], f"{label} plain/audit output divergence")
    return logs["priority_plain.exe"].decode("utf-8"), dispatch, managed


def audit_traces(parse_events, dispatch_path, managed_path):
    mrows = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines()]
    drows = [line.split("\t") for line in dispatch_path.read_text(encoding="utf-8").splitlines()]
    require(mrows and all(len(r) == 9 for r in mrows), "malformed managed trace")
    frames = list(parse_events(mrows, virtual_calls=VIRTUAL_CALLS))
    require(len(frames) > 0, "no linked root frames")

    entered = {(r[6], r[7]) for r in mrows if r[8] == "enter"}
    missing_methods = REQUIRED_CORELIB_METHODS - entered
    require(not missing_methods, f"missing CoreLib IL methods: {sorted(missing_methods)}")

    throws = {(r[2], r[3], r[7]) for r in mrows if r[8] == "throw"}
    missing_throws = REQUIRED_THROWS - throws
    require(not missing_throws, f"missing CoreLib throw sites: {sorted(missing_throws)}")

    ev = Counter(r[8] for r in mrows)
    require(ev["enter"] == ev["return"] + ev["unwind"], f"unbalanced enter/return/unwind: {ev}")
    require(ev["throw"] == ev["suspend"] == ev["resume"], f"unbalanced throw/suspend/resume: {ev}")
    require(ev["callback"] == ev["callback-return"] + ev["callback-unwind"], f"unbalanced callbacks: {ev}")
    require(ev["callback-return"] >= 14 and ev["callback-unwind"] == 1, f"unexpected callback counts: {ev}")

    # Confirm zero legacy native dispatch for AggregateException / ReadOnlyCollection / InnerException.
    # 10047 is ExceptionInner (only called on AggregateException in AggregateChecks).
    # 10048 in CtorOverloads / FlattenDeep / FlattenDerived / MessageFormatting would indicate legacy Message.
    for row in drows:
        op, arg, entry = row[2], row[3], row[4]
        require(op != "10047", f"legacy ExceptionInner dispatch survived: {row}")
        if op == "10048":
            require(entry in ("AggregateChecks::CtorValidation", "AggregateChecks::ReadOnlyView",
                              "AggregateChecks::HandleBehavior"),
                    f"legacy ExceptionMessage dispatch on AggregateException: {row}")
        if op == "10089":
            # 10089 ExceptionExtra: Aggregate ops are InnerList(0x01)/ListCount(0x02)/ListItem(0x03)/
            # Handle(0x04)/Flatten(0x05)/Base(0x06)/Message(0x07). None may fire in CoreLib mode.
            require(int(arg, 16) not in (1, 2, 3, 4, 5, 6, 7), f"legacy AggregateException extra op: {row}")
    return len(frames), len(mrows), len(drows), ev


def verify_refusal_recovery(hosts, deps, caller, expected, out, label, expect_status=5):
    cases = write_cases(out / f"{label}.tsv", ("BaseException", "RecoveryProbe"), expected)
    log, dispatch, managed = run_dual(hosts, deps, caller, cases, out, label, expect_rc=1)
    lines = log.splitlines()
    require("PASS AggregateChecks::RecoveryProbe 5" in lines, f"{label} RecoveryProbe failed:\n{log}")
    require(log.count("AggregateChecks::BaseException") >= 5 and log.count(f"status={expect_status}") == 5,
            f"{label} expected 5 status={expect_status} refusals for BaseException:\n{log}")
    require("String comparison" not in log, f"{label} refused by unrelated String comparison check:\n{log}")
    require(not any(line.startswith("PASS AggregateChecks::BaseException") for line in lines),
            f"{label} BaseException unexpectedly passed:\n{log}")
    d_lines = [l for l in dispatch.read_text(encoding="utf-8").splitlines()
               if "\tAggregateChecks::BaseException\t" in l]
    m_lines = [l for l in managed.read_text(encoding="utf-8").splitlines()
               if l.startswith("AggregateChecks::BaseException\t")]
    require(not d_lines and not m_lines, f"{label} BaseException executed before preflight refusal")


MUTATE_PROBE_SOURCE = r"""using System;
public static class MutateProbe
{
    public static int ParamChar(int x)
    {
        try { _ = new AggregateException("m", (Exception)null); return -1; }
        catch (ArgumentNullException e) { return e.ParamName[13] + (x & 0); }
    }
    public static int MsgBracketChars(int x)
    {
        var e = new AggregateException("a", new Exception("b"));
        string m = e.Message;
        return (m[2] << 8) | m[m.Length - 1] | (x & 0);
    }
}
"""


def compile_mutate_probe(runtime, out):
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    src = out / "MutateProbe.cs"
    src.write_text(MUTATE_PROBE_SOURCE, encoding="utf-8")
    dll = out / "MutateProbe.dll"
    subprocess.run(
        [
            str(dotnet), str(csc), "/nologo", "/noconfig", "/nostdlib+",
            "/optimize+", "/deterministic+", "/langversion:14", "/parallel-",
            "/target:library", f"/out:{dll}", f"/r:{pack / 'System.Runtime.dll'}", str(src),
        ],
        cwd=out, env=child_env(out), timeout=120, check=True,
    )
    return dll


def replace_unique(data, old, new, label):
    require(len(old) == len(new), f"{label} length mismatch")
    require(data.count(old) == 1, f"{label} pattern count={data.count(old)} (want 1)")
    return data.replace(old, new, 1)


def verify(hosts, runtime, out):
    require(not out.is_relative_to(runtime), "output directory must be outside runtime")
    out.mkdir(parents=True)
    parse_events = find_parse_events()
    caller, expected = prepare(runtime, out)
    facade = runtime / RUNTIME
    core = runtime / CORE
    tracked = [facade, core, caller, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in tracked}
    (out / "inputs.sha256").write_text(
        "".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii"
    )

    # 1. Normal forward run on both hosts + full linked_events audit.
    fwd_cases = write_cases(out / "forward.tsv", METHODS, expected)
    fwd_log, fwd_disp, fwd_mgr = run_dual(hosts, (facade, core), caller, fwd_cases, out, "normal", expect_rc=0)
    want_fwd = [f"PASS AggregateChecks::{m} 5" for m in METHODS] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"
    ]
    require(fwd_log.splitlines() == want_fwd, f"normal output mismatch:\n{fwd_log}")
    roots, mcount, dcount, ev = audit_traces(parse_events, fwd_disp, fwd_mgr)
    print(f"PASS normal dual-host: 10 methods, 50 rows, roots={roots}, managed={mcount}, "
          f"dispatch={dcount}, throws={ev['throw']}, callbacks={ev['callback']}", flush=True)

    # 2. Reversed dependency load order + reversed method order.
    rev_methods = tuple(reversed(METHODS))
    rev_cases = write_cases(out / "reverse.tsv", rev_methods, expected)
    rev_log, rev_disp, rev_mgr = run_dual(hosts, (core, facade), caller, rev_cases, out, "reverse", expect_rc=0)
    want_rev = [f"PASS AggregateChecks::{m} 5" for m in rev_methods] + [
        f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0"
    ]
    require(rev_log.splitlines() == want_rev, f"reverse output mismatch:\n{rev_log}")
    audit_traces(parse_events, rev_disp, rev_mgr)
    print("PASS reverse load+method order dual-host: 10 methods, 50 rows", flush=True)

    # 3. Live CoreLib #US + IL behavioral mutation proof (no String comparison calls).
    core_bytes = core.read_bytes()
    rt_bytes = facade.read_bytes()
    probe_dll = compile_mutate_probe(runtime, out)
    base_probe_cases = out / "probe_base.tsv"
    base_probe_cases.write_text(
        f"MutateProbe\tParamChar\t" + "\t".join(["110"] * 5) + "\n"
        f"MutateProbe\tMsgBracketChars\t" + "\t".join([str((ord("(") << 8) | ord(")"))] * 5) + "\n",
        encoding="ascii",
    )
    base_probe_log, _, _ = run_dual(hosts, (facade, core), probe_dll, base_probe_cases, out, "probe_base", expect_rc=0)
    require("PASS MutateProbe::ParamChar 5" in base_probe_log and
            "PASS MutateProbe::MsgBracketChars 5" in base_probe_log, base_probe_log)

    us_param_old = b"\x1d" + "innerException".encode("utf-16le") + b"\x00"
    us_param_new = b"\x1d" + "innerExceptioX".encode("utf-16le") + b"\x00"
    us_close_old = b"\x05" + ") ".encode("utf-16le") + b"\x00"
    us_close_new = b"\x05" + "] ".encode("utf-16le") + b"\x00"
    il_open_old = bytes.fromhex("12001F28280D4C00061200027B9F030004")
    il_open_new = bytes.fromhex("12001F5B280D4C00061200027B9F030004")
    mutated = replace_unique(core_bytes, us_param_old, us_param_new, "us_innerException")
    mutated = replace_unique(mutated, us_close_old, us_close_new, "us_close_paren")
    mutated = replace_unique(mutated, il_open_old, il_open_new, "il_open_paren")
    mut_core = out / "core_live_mutated.dll"
    mut_core.write_bytes(mutated)
    mut_probe_cases = out / "probe_mutated.tsv"
    mut_probe_cases.write_text(
        f"MutateProbe\tParamChar\t" + "\t".join([str(ord("X"))] * 5) + "\n"
        f"MutateProbe\tMsgBracketChars\t" + "\t".join([str((ord("[") << 8) | ord("]"))] * 5) + "\n",
        encoding="ascii",
    )
    mut_log, _, _ = run_dual(hosts, (facade, mut_core), probe_dll, mut_probe_cases, out, "mutate_live", expect_rc=0)
    require("PASS MutateProbe::ParamChar 5" in mut_log and
            "PASS MutateProbe::MsgBracketChars 5" in mut_log, mut_log)
    print("PASS live CoreLib #US + IL mutation proof: 'innerException'->'X', '(...)'->'[...]'", flush=True)

    # 4. Refusal + same-context RecoveryProbe controls (8 controls).
    verify_refusal_recovery(hosts, (facade,), caller, expected, out, "refusal_no_core")
    verify_refusal_recovery(hosts, (core,), caller, expected, out, "refusal_no_facade")

    decoy_src = out / "DecoyCore.cs"
    decoy_src.write_text("namespace System { public class AggregateException { } }\n", encoding="utf-8")
    decoy_core = out / "System.Private.CoreLib.dll"
    root = runtime.parents[2]
    subprocess.run(
        [
            str(root / "dotnet.exe"), str(root / "sdk/10.0.403/Roslyn/bincore/csc.dll"),
            "/nologo", "/noconfig", "/nostdlib+", "/target:library",
            f"/out:{decoy_core}",
            f"/r:{root / 'packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll'}",
            str(decoy_src),
        ],
        cwd=out, env=child_env(out), timeout=120, check=True,
    )
    verify_refusal_recovery(hosts, (facade, decoy_core), caller, expected, out, "refusal_decoy_core")

    bad_rt = out / "bad_runtime.dll"
    bad_rt.write_bytes(replace_unique(rt_bytes, b"\x00AggregateException\x00", b"\x00AggregateExceptioX\x00", "rt_fwd"))
    verify_refusal_recovery(hosts, (bad_rt, core), caller, expected, out, "refusal_tamper_forwarder")

    tamper_specs = (
        ("refusal_tamper_handle",
         bytes.fromhex("0372410E007028990C0006140A160B2B2B"),
         bytes.fromhex("0372410E007028990C0006140A160BFF2B"),
         3),
        ("refusal_tamper_flatten",
         bytes.fromhex("732C02000A0A732E02000A25026F2F02000A"),
         bytes.fromhex("732C02000A0A732E02000A2502FF2F02000A"),
         3),
        ("refusal_tamper_roc",
         bytes.fromhex("32027BC61E000A6FAE14000A2A"),
         bytes.fromhex("32027BC61E000A28AE14000A2A"),
         5),
        ("refusal_tamper_sr",
         bytes.fromhex("72BD25007028561F00062A"),
         bytes.fromhex("72BD250070FF561F00062A"),
         3),
    )
    for label, old_il, new_il, expect_status in tamper_specs:
        bad_core = out / f"{label}.dll"
        bad_core.write_bytes(replace_unique(core_bytes, old_il, new_il, label))
        verify_refusal_recovery(hosts, (facade, bad_core), caller, expected, out, label, expect_status=expect_status)
    print("PASS 8 refusal + same-context RecoveryProbe controls (both hosts)", flush=True)

    # 5. Restored control and input integrity verification.
    rest_log, _, _ = run_dual(hosts, (facade, core), caller, fwd_cases, out, "restored", expect_rc=0)
    require(rest_log == fwd_log, "restored run diverged from normal run")
    require(all(digest(p) == h for p, h in hashes.items()), "input file drift detected")
    print("PASS AggregateException full differential, audit, mutation and refusal suite", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, required=True, type=Path)
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve())
