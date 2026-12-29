"""Compare cross-image and non-generic [ThreadStatic] class/struct/vector slots against .NET 10.0.14."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


CASES = Path(__file__).resolve().parent / "cases"
SDK = "10.0.403"
VERSION = "10.0.14"
INPUTS = (0, 1, -1, -(2 ** 31), 2 ** 31 - 1)


def run(work, *args, code=0):
    env = {k: v for k, v in os.environ.items() if k.casefold() not in {"lib", "platform"}}
    env.update(DOTNET_CLI_HOME=str(work), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    result = subprocess.run(args, cwd=work, env=env, timeout=240, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode != code:
        raise RuntimeError(f"{args[0]} exited {result.returncode} (expected {code})\n"
                           f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}")
    return result.stdout, result.stderr


def build_fixtures(work):
    entries = run(work, "dotnet", "--list-sdks")[0].splitlines()
    sdk = next((Path(match[1]) for line in entries
                if (match := re.fullmatch(re.escape(SDK) + r" \[(.+)\]", line))), None)
    if sdk is None:
        raise RuntimeError(f"requires SDK {SDK}")
    compiler = sdk / SDK / "Roslyn/bincore/csc.dll"
    reference = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / VERSION / "ref/net10.0"
    csc = ["dotnet", compiler, "/noconfig", "/nostdlib", "/nologo", "/parallel-", "/optimize+",
           "/langversion:14", "/deterministic", "/warnaserror+"]
    for name in ("System.Runtime", "System.Console", "System.Threading.Thread"):
        csc.append("/r:" + str(reference / (name + ".dll")))

    run(work, *csc, "/target:library", "/out:Store.dll", CASES / "Store.cs")
    run(work, *csc, "/target:library", "/out:Client.dll", "/r:Store.dll", CASES / "Client.cs")
    run(work, *csc, "/target:exe", "/out:Oracle.dll", "/r:Store.dll", "/r:Client.dll", CASES / "Oracle.cs")
    run(work, *csc, "/target:library", "/out:LocalPlain.dll", CASES / "LocalPlain.cs")
    run(work, *csc, "/target:exe", "/out:LocalOracle.dll", "/r:LocalPlain.dll", CASES / "LocalOracle.cs")

    framework = {"name": "Microsoft.NETCore.App", "version": VERSION}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    for name in ("Oracle", "LocalOracle"):
        (work / f"{name}.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")

    trace, _ = run(work, "dotnet", "Oracle.dll")
    rows = [line.split() for line in trace.splitlines()]
    phases = [sum(r[0] == str(p) for r in rows) for p in range(6)]
    if any(c == 0 for c in phases):
        raise RuntimeError(f"unexpected phase counts {phases}\n{trace}")
    # Sanity-check key .NET 10 oracle invariants:
    # Phase 1 CheckRecycledAlive == 1, Phase 5 WorkerAlive == 0, Phase 5 CheckRecycledAlive == 1.
    p1_recycled = [r[5] for r in rows if r[0] == "1" and r[2] == "CheckRecycledAlive"]
    p5_worker = [r[5] for r in rows if r[0] == "5" and r[2] == "WorkerAlive"]
    p5_recycled = [r[5] for r in rows if r[0] == "5" and r[2] == "CheckRecycledAlive"]
    if p1_recycled != ["1"] or p5_worker != ["0"] or p5_recycled != ["1"]:
        raise RuntimeError(f"unexpected oracle GC observations: p1={p1_recycled} p5w={p5_worker} p5r={p5_recycled}")
    (work / "trace.txt").write_text(trace, encoding="utf-8")

    local_tsv, _ = run(work, "dotnet", "LocalOracle.dll")
    local_rows = local_tsv.splitlines()
    if len(local_rows) != 7:
        raise RuntimeError(f"unexpected local oracle rows {len(local_rows)}\n{local_tsv}")
    (work / "local_cases.tsv").write_text(local_tsv, encoding="utf-8")

    print(f"Microsoft .NET {VERSION} SDK {SDK} cross_rows={len(rows)} local_rows={len(local_rows)}", flush=True)
    for dll in ("Store.dll", "Client.dll", "LocalPlain.dll"):
        print(dll, "SHA256", hashlib.sha256((work / dll).read_bytes()).hexdigest(), flush=True)


def run_host(work, host, audit, tag):
    out, err = run(work, host, "LocalPlain.dll", "local_cases.tsv",
                   *([f"{tag}_trace.tsv"] if audit else []), code=0)
    lines = out.splitlines()
    expected = "NovaCLR priority methods=7 rows=35 exceptions=0"
    if len(lines) != 8 or lines[-1] != expected or not all(l.startswith("PASS LocalCases::") and l.endswith(" 5") for l in lines[:-1]) or err.strip():
        raise RuntimeError(f"{tag} mismatch: out={out!r} err={err!r}")
    if audit:
        events = (work / f"{tag}_trace.tsv").read_text(encoding="utf-8").splitlines()
        if not events:
            raise RuntimeError(f"{tag} audit trace empty")
        print(f"NovaCLR {tag} {expected} audit_events={len(events)}", flush=True)
    else:
        print(f"NovaCLR {tag} {expected}", flush=True)

    # Controlled refusal + same-context recovery on LocalPlain.dll:
    # First two rows refuse with status=5; third row (InitAndRead) must succeed cleanly in the same context!
    good_row = (work / "local_cases.tsv").read_text(encoding="utf-8").splitlines()[0]
    refuse_tsv = work / f"{tag}_refuse.tsv"
    refuse_tsv.write_text(
        "RefusedSlots\tRejectErasedStruct\t0\t0\t0\t0\t0\n"
        "RefusedSlots\tRejectUntypedObject\t0\t0\t0\t0\t0\n"
        + good_row + "\n",
        encoding="utf-8",
    )
    out_r, err_r = run(work, host, "LocalPlain.dll", refuse_tsv,
                       *([f"{tag}_refuse_trace.tsv"] if audit else []), code=1)
    out_lines = out_r.splitlines()
    if out_lines != ["PASS LocalCases::InitAndRead 5", "NovaCLR priority methods=3 rows=15 exceptions=0"]:
        raise RuntimeError(f"{tag} refusal summary mismatch: {out_r!r}\n{err_r}")
    err_lines = err_r.splitlines()
    if len(err_lines) != 20:
        raise RuntimeError(f"{tag} expected 20 error lines (10 refused invocations), got {len(err_lines)}:\n{err_r}")
    if sum("unsupported static value layout" in l for l in err_lines) != 5:
        raise RuntimeError(f"{tag} missing erased struct refusal:\n{err_r}")
    if sum("unsupported thread static reference" in l for l in err_lines) != 5:
        raise RuntimeError(f"{tag} missing untyped object refusal:\n{err_r}")
    if any("InitAndRead" in l for l in err_lines):
        raise RuntimeError(f"{tag} recovery row InitAndRead failed:\n{err_r}")
    if audit:
        refuse_events = (work / f"{tag}_refuse_trace.tsv").read_text(encoding="utf-8").splitlines()
        if any("RefusedSlots::" in e for e in refuse_events):
            raise RuntimeError(f"{tag} refused method executed before validation")
    print(f"NovaCLR {tag} refusal=2 recovery=1", flush=True)


def verify(work, native, plain, audit):
    build_fixtures(work)
    if native is not None:
        out, err = run(work, native.resolve(strict=True), "Store.dll", "Client.dll", "trace.txt", "LocalPlain.dll")
        expected = "ThreadClassRoots contexts=2 phases=6 recycled=1 peer_gc=1 invalid=8 local_plain=1"
        if out.strip() != expected or err.strip():
            raise RuntimeError(f"unexpected native output: out={out!r} err={err!r}")
        print("NovaCLR", expected, flush=True)
    if plain is not None:
        run_host(work, plain.resolve(strict=True), False, "priority_plain")
    if audit is not None:
        run_host(work, audit.resolve(strict=True), True, "bcl_audit_host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--native", type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--output", type=Path, help="keep fixtures and traces in a new directory")
    args = parser.parse_args()
    if not args.reference_only and not (args.native or args.plain or args.audit):
        parser.error("specify --reference-only or at least one host (--native/--plain/--audit)")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.native, args.plain, args.audit)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-thread-class-roots-") as folder:
            verify(Path(folder).resolve(), args.native, args.plain, args.audit)
