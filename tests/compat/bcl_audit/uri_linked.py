"""TASK-047/054. Verify System.Uri execution via original .NET 10.0.14 System.Private.Uri.dll IL.

python -B tests/compat/bcl_audit/uri_linked.py --hosts NEW --runtime FX --out OUT [--before OLD]
NEW and OLD contain priority_plain.exe and bcl_audit_host.exe. FX is a Windows
x64 shared/Microsoft.NETCore.App/10.0.14 folder with the matching pack and SDK
10.0.403 installed in the same dotnet root.
"""
import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import subprocess
import sys

TOOLS = Path(__file__).resolve().parents[3] / "tools/compat/bcl_audit"
sys.path.insert(0, str(TOOLS))
import joint_pe
import linked_events

RUNTIME = "System.Runtime.dll"
CORE = "System.Private.CoreLib.dll"
URI = "System.Private.Uri.dll"
IMAGES = {
    RUNTIME: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    CORE: "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    URI: "eb07de9b8f80dbc1c2cad80598e184a8369f6cbd9d105d50bcc6cd3428e61ce8",
}
INPUTS = (0, 1, -1, -2147483648, 2147483647)
URI_METHODS = (
    "HttpParts",
    "FileAndUnc",
    "RelativeAndTryCreate",
    "EqualityAndGc",
    "ExceptionsAndUnwind",
)
ALL_METHODS = (*URI_METHODS, "Control")

DIRECT_CS = r"""#nullable disable
using System;

public static class Entry
{
    public static int DirectUri(int x)
    {
        string raw = x == 0 ? "https://direct.test:8443/a/b?q=1#f"
            : x > 0 ? "file:///C:/direct/item.txt"
            : "http://direct.test/default";
        Uri u = new Uri(raw);
        if (!u.IsAbsoluteUri) return -1;
        return unchecked(u.Port + u.Scheme.Length * 7 + u.Host.Length * 13 + u.AbsolutePath.Length * 31) ^ x;
    }

    public static int Control(int x) => unchecked((x ^ 0x1357) + 11);
}
"""

DIRECT_DRIVER_CS = r"""using System;
public static class DirectDriver
{
    public static void Main()
    {
        int[] xs = new int[] { 0, 1, -1, -2147483648, 2147483647 };
        Console.Write("Entry\tDirectUri");
        foreach (int x in xs) Console.Write("\t" + Entry.DirectUri(x));
        Console.WriteLine();
        Console.Write("Entry\tControl");
        foreach (int x in xs) Console.Write("\t" + Entry.Control(x));
        Console.WriteLine();
    }
}
"""


def require(cond, detail):
    if not cond:
        raise RuntimeError(str(detail))


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def sentinel(value):
    return 2147483647 if value == -2147483648 else -2147483648


def compile_and_oracle(runtime, out, source, dll_name, refs, ref_name):
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    caller = out / dll_name
    ref_tsv = out / ref_name
    if not caller.exists() or not ref_tsv.exists():
        cmd = [
            str(dotnet), str(csc), "/nologo", "/langversion:14", "/optimize+",
            "/target:exe", "/deterministic+", f"/out:{caller}",
            *(f"/r:{r}" for r in refs), str(source),
        ]
        subprocess.run(cmd, cwd=out, timeout=120, check=True)
        caller.with_suffix(".runtimeconfig.json").write_text(
            '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
            '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
            encoding="ascii",
        )
        oracle = subprocess.run([str(dotnet), str(caller)], cwd=out, capture_output=True, timeout=90, check=True)
        ref_tsv.write_bytes(oracle.stdout)
    expected = {}
    for line in ref_tsv.read_text(encoding="ascii").splitlines():
        owner, name, *vals = line.split("\t")
        require(owner == "Entry" and len(vals) == len(INPUTS), line)
        expected[name] = [int(v) for v in vals]
    return caller, ref_tsv, expected


def verify_pe_edges(rows, image_paths):
    imgs = {}
    for p in image_paths:
        d = digest(p)
        imgs[d] = joint_pe.Image(p, d)
    seen = set()
    for idx, r in enumerate(rows, 1):
        entry, src_sha, caller_tok, site, operand, tgt_sha, tgt_tok, tgt_name, ev = r
        key = (src_sha, caller_tok, site, operand, tgt_sha, tgt_tok, tgt_name, ev)
        if key in seen:
            continue
        seen.add(key)
        require(src_sha in imgs and tgt_sha in imgs, f"row {idx}: unknown digest")
        cm = imgs[src_sha].method(caller_tok)
        tm = imgs[tgt_sha].method(tgt_tok)
        require(tm.full_name == tgt_name, f"row {idx}: name mismatch {tm.full_name} != {tgt_name}")
        il = int(site[3:], 16)
        require(il < len(cm.code), f"row {idx}: IL OOB {site}")
        op = cm.code[il]
        if ev in ("throw", "rethrow"):
            require(op in (0x7a, 0xfe), f"row {idx}: throw at non-throw op 0x{op:02x}")
        else:
            require(op in (0x28, 0x6f, 0x73, 0x7e, 0x7f, 0x80), f"row {idx}: op 0x{op:02x}")
            actual_op = int.from_bytes(cm.code[il + 1:il + 5], "little")
            require(f"{actual_op:08X}" == operand, f"row {idx}: operand {actual_op:08X} != {operand}")
    return len(seen)


def run_dual(hosts, caller, cases, dep_paths, out, name):
    loads = [item for p in dep_paths for item in ("--load", str(p))]
    raw = out / f"{name}.dispatch.tsv"
    calls = out / f"{name}.managed.tsv"
    outputs = {}
    for audit in (False, True):
        host = hosts / ("bcl_audit_host.exe" if audit else "priority_plain.exe")
        cmd = [str(host), *loads, str(caller), str(cases)]
        if audit:
            cmd.extend([str(raw), str(calls)])
        run = subprocess.run(cmd, capture_output=True, timeout=180)
        log = out / f"{name}-{'audit' if audit else 'plain'}.log"
        log.write_bytes(run.stdout + run.stderr)
        outputs[audit] = (run.returncode, run.stdout.decode("utf-8"), run.stderr.decode("utf-8"))
    require(outputs[False] == outputs[True], f"dual-host divergence in {name}")
    rc, stdout, stderr = outputs[True]
    return rc, stdout, stderr, raw, calls


def check_refusal(hosts, caller, cases, expected, dep_paths, out, name, refused_methods, status):
    rc, stdout, stderr, raw, calls = run_dual(hosts, caller, cases, dep_paths, out, name)
    require(rc == 1, f"{name}: expected rc=1 got {rc}")
    require("sentinel overwritten" not in stderr, f"{name}: sentinel overwritten")
    lines = stdout.splitlines()
    require("PASS Entry::Control 5" in lines, f"{name}: Control did not recover: {lines}")
    for m in refused_methods:
        require(f"PASS Entry::{m} 5" not in lines, f"{name}: {m} unexpectedly passed")
        for x, exp in zip(INPUTS, expected[m]):
            needle = f"Entry::{m} input={x} expected={exp} actual={sentinel(exp)} status={status}"
            require(needle in stderr, f"{name}: missing refusal line: {needle}\n{stderr[:600]}")
    traces = [r.split("\t") for r in calls.read_text(encoding="utf-8").splitlines() if r]
    uri_rows = [r for r in traces if IMAGES[URI] in (r[1], r[5]) or r[7].startswith("System.Uri")]
    require(not uri_rows, f"{name}: unexpected Uri audit rows on refusal ({len(uri_rows)})")
    print(f"PASS refusal {name} (status={status}, refused={len(refused_methods)*5}, Control=5/5 recovered)", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--before", type=Path)
    opts = parser.parse_args()

    out = opts.out.resolve()
    runtime = opts.runtime.resolve()
    hosts = opts.hosts.resolve()
    out.mkdir(parents=True, exist_ok=True)

    for fname, expected_sha in IMAGES.items():
        require(digest(runtime / fname) == expected_sha, f"unexpected digest for {fname}")

    pack = runtime.parents[2] / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    src = Path(__file__).resolve().with_name("UriLinkedCases.cs")
    caller, ref_tsv, expected = compile_and_oracle(
        runtime, out, src, "UriLinkedCases.dll",
        [pack / RUNTIME, pack / "System.Console.dll"], "reference.tsv",
    )

    direct_src = out / "UriDirectCases.cs"
    direct_src.write_text(DIRECT_CS, encoding="utf-8")
    direct_dll = out / "UriDirectCases.dll"
    direct_tsv = out / "direct_reference.tsv"
    if not direct_dll.exists() or not direct_tsv.exists():
        root = runtime.parents[2]
        dotnet = root / "dotnet.exe"
        csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
        subprocess.run([
            str(dotnet), str(csc), "/nologo", "/langversion:14", "/optimize+",
            "/target:library", "/deterministic+", f"/out:{direct_dll}",
            f"/r:{runtime / CORE}", f"/r:{runtime / URI}", str(direct_src),
        ], cwd=out, timeout=120, check=True)
        drv_src = out / "DirectDriver.cs"
        drv_src.write_text(DIRECT_DRIVER_CS, encoding="utf-8")
        drv_dll = out / "DirectDriver.dll"
        subprocess.run([
            str(dotnet), str(csc), "/nologo", "/langversion:14", "/optimize+",
            "/target:exe", "/deterministic+", f"/out:{drv_dll}",
            f"/r:{runtime / CORE}", f"/r:{runtime / RUNTIME}", f"/r:{runtime / 'System.Console.dll'}",
            f"/r:{direct_dll}", str(drv_src),
        ], cwd=out, timeout=120, check=True)
        drv_dll.with_suffix(".runtimeconfig.json").write_text(
            '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
            '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
            encoding="ascii",
        )
        oracle = subprocess.run([str(dotnet), str(drv_dll)], cwd=out, capture_output=True, timeout=90, check=True)
        direct_tsv.write_bytes(oracle.stdout)
    direct_expected = {}
    for line in direct_tsv.read_text(encoding="ascii").splitlines():
        owner, name, *vals = line.split("\t")
        require(owner == "Entry" and len(vals) == len(INPUTS), line)
        direct_expected[name] = [int(v) for v in vals]

    deps = (runtime / RUNTIME, runtime / CORE, runtime / URI)

    # 1. Optional pre-fix baseline check
    if opts.before:
        rc, stdout, stderr, raw, calls = run_dual(opts.before.resolve(), caller, ref_tsv, deps, out, "before")
        require(rc == 1, "baseline unexpectedly passed")
        require("PASS Entry::FileAndUnc 5" not in stdout, "baseline should fail FileAndUnc")
        traces = [r.split("\t") for r in calls.read_text(encoding="utf-8").splitlines() if r]
        require(not any(IMAGES[URI] in (r[1], r[5]) for r in traces), "baseline had System.Private.Uri events")
        dlines = raw.read_text(encoding="utf-8").splitlines()
        require(any("\t100BF\t" in l or "\t100C0\t" in l for l in dlines), "baseline missing legacy Uri trace")
        print(f"PASS before-baseline (rc=1, legacy Uri dispatch confirmed, 0 System.Private.Uri events)", flush=True)

    # 2. Positive 3-pack (forward order)
    rc, stdout, stderr, raw_fwd, calls_fwd = run_dual(hosts, caller, ref_tsv, deps, out, "after")
    require(rc == 0 and not stderr, f"after failed rc={rc}\n{stdout}\n{stderr}")
    for m in ALL_METHODS:
        require(f"PASS Entry::{m} 5" in stdout, f"missing PASS {m}")
    traces = [r.split("\t") for r in calls_fwd.read_text(encoding="utf-8").splitlines() if r]
    roots = list(linked_events.parse_events(traces))
    unique_edges = verify_pe_edges(traces, (caller, *deps))
    uri_rows = [r for r in traces if IMAGES[URI] in (r[1], r[5])]
    seen_targets = {r[7] for r in uri_rows}
    for req_method in (
        "System.Uri::.ctor", "System.Uri::TryCreate", "System.Uri::get_Scheme",
        "System.Uri::get_Host", "System.Uri::get_Port", "System.Uri::get_AbsolutePath",
        "System.Uri::get_Query", "System.Uri::get_Fragment", "System.Uri::get_IsAbsoluteUri",
        "System.Uri::get_IsDefaultPort", "System.Uri::get_OriginalString",
        "System.Uri::get_AbsoluteUri", "System.Uri::get_IsFile", "System.Uri::get_IsUnc",
        "System.Uri::op_Equality", "System.Uri::op_Inequality", "System.Uri::Equals",
        "System.Uri::ToString", "System.Uri::GetHashCode",
        "System.UriParser::.cctor", "System.Uri::.cctor", "System.SR::GetResourceString",
    ):
        require(req_method in seen_targets, f"missing executed IL target {req_method}")
    require(any(r[8] == "throw" for r in traces), "missing throw event")
    require(any(r[8] == "unwind" for r in uri_rows), "missing Uri unwind event")
    dlines = raw_fwd.read_text(encoding="utf-8").splitlines()
    require(not any("\t100BF\t" in l or "\t100C0\t" in l or "\t10023\t" in l for l in dlines),
            "legacy Uri/ToString dispatch leaked in after")
    print(f"PASS after 3-pack (30/30 rows, dual-host identical, {len(uri_rows)} Uri events, "
          f"{len(roots)} roots, {unique_edges} PE-verified edges, 0 legacy)", flush=True)

    # 3. Reversed load order (Uri, CoreLib, Runtime) — byte-identical logs + dispatch + managed!
    rc_rev, out_rev, err_rev, raw_rev, calls_rev = run_dual(hosts, caller, ref_tsv, tuple(reversed(deps)), out, "reversed")
    require(rc_rev == 0 and out_rev == stdout and not err_rev, "reversed order output mismatch")
    require(raw_rev.read_bytes() == raw_fwd.read_bytes(), "reversed order dispatch.tsv mismatch")
    require(calls_rev.read_bytes() == calls_fwd.read_bytes(), "reversed order managed.tsv mismatch")
    print("PASS reversed load order (byte-identical logs, dispatch.tsv, managed.tsv)", flush=True)

    # 4. Direct-reference caller (positive with CoreLib+Uri, refusal with CoreLib only)
    rc_d, out_d, err_d, raw_d, calls_d = run_dual(
        hosts, direct_dll, direct_tsv, (runtime / CORE, runtime / URI), out, "direct-ok",
    )
    require(rc_d == 0 and not err_d and "PASS Entry::DirectUri 5" in out_d, f"direct-ok failed: {out_d}\n{err_d}")
    d_traces = [r.split("\t") for r in calls_d.read_text(encoding="utf-8").splitlines() if r]
    list(linked_events.parse_events(d_traces))
    verify_pe_edges(d_traces, (direct_dll, runtime / CORE, runtime / URI))
    print(f"PASS direct-ref positive (10/10 rows, {len(d_traces)} managed events)", flush=True)

    check_refusal(hosts, direct_dll, direct_tsv, direct_expected, (runtime / CORE,), out,
                  "direct-missing-uri", ("DirectUri",), status=5)

    # 5. Refusal + same-context recovery matrix
    check_refusal(hosts, caller, ref_tsv, expected, (runtime / RUNTIME, runtime / URI), out,
                  "missing-core", URI_METHODS, status=5)
    check_refusal(hosts, caller, ref_tsv, expected, (runtime / CORE, runtime / URI), out,
                  "missing-runtime", URI_METHODS, status=5)
    dup_uri = out / "dup_uri.dll"
    shutil.copyfile(runtime / URI, dup_uri)
    check_refusal(hosts, caller, ref_tsv, expected, (*deps, dup_uri), out,
                  "duplicate-uri", URI_METHODS, status=5)

    # 6. Tampered System.Private.Uri.dll mutations
    uri_bytes = (runtime / URI).read_bytes()
    # get_IsAbsoluteUri (0600004C, 10 bytes): 02 7b 29000004 14 fe03 2a
    is_abs = bytes.fromhex("027b2900000414fe032a")
    require(uri_bytes.count(is_abs) == 1, "get_IsAbsoluteUri IL pattern drift")

    # 6a. Invalid opcode mutation -> status=3
    bad_op = out / "bad_opcode_uri.dll"
    bad_op.write_bytes(uri_bytes.replace(is_abs, bytes.fromhex("027b2900000414feff2a"), 1))
    check_refusal(hosts, caller, ref_tsv, expected, (runtime / RUNTIME, runtime / CORE, bad_op), out,
                  "tamper-bad-opcode", URI_METHODS, status=3)

    # 6b. Stack underflow mutation (ldarg.0 -> pop) -> status=3
    underflow = out / "underflow_uri.dll"
    underflow.write_bytes(uri_bytes.replace(is_abs, bytes.fromhex("267b2900000414fe032a"), 1))
    check_refusal(hosts, caller, ref_tsv, expected, (runtime / RUNTIME, runtime / CORE, underflow), out,
                  "tamper-stack-underflow", URI_METHODS, status=3)

    # 6c. Observable valid IL mutation (flip cgt.un fe03 -> ceq fe01 in get_IsAbsoluteUri)
    # Proves original System.Private.Uri.dll IL actually controls runtime results!
    flipped = out / "flipped_isabs_uri.dll"
    flipped.write_bytes(uri_bytes.replace(is_abs, bytes.fromhex("027b2900000414fe012a"), 1))
    rc_f, out_f, err_f, _, _ = run_dual(hosts, caller, ref_tsv, (runtime / RUNTIME, runtime / CORE, flipped), out,
                                        "observable-il-flip")
    require(rc_f == 1, "flipped IL unexpectedly passed")
    require("Entry::HttpParts input=0 expected=" in err_f and "actual=-1 status=0" in err_f,
            f"flipped IL did not produce expected mutated return -1:\n{err_f[:600]}")
    require("PASS Entry::Control 5" in out_f, "Control failed on flipped IL")
    print("PASS observable IL mutation proof (flipped get_IsAbsoluteUri fe03->fe01 => HttpParts returns -1, status=0)", flush=True)

    # 7. Restored clean 3-pack + verify framework DLL untouched
    require(digest(runtime / URI) == IMAGES[URI], "System.Private.Uri.dll modified")
    rc_r, out_r, err_r, _, _ = run_dual(hosts, caller, ref_tsv, deps, out, "restored")
    require(rc_r == 0 and out_r == stdout and not err_r, "restored run failed")
    print("PASS restored 3-pack (30/30 rows)", flush=True)


if __name__ == "__main__":
    main()
