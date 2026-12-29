"""Differential verification for dynamic type checking, variance, array covariance, and Type assignability."""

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
FX = "10.0.14"
ENTRIES = (
    "CustomCovariantCrossAssembly",
    "CustomContravariantAndDiamond",
    "LocalVarianceAndInvariance",
    "BclGenericInterfaceVariance",
    "ArrayCovarianceIsInstAndCast",
    "CovariantArrayStelemRefMismatch",
    "TypeAssignableCustomInterfaces",
    "TypeAssignableBclAndArrays",
    "NullAndTwinIsolation",
    "RuntimeGetTypeAssignableParity",
)


def run(work, *args, code=0, tier=0):
    ignore = {"lib", "platform", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignore}
    env.update(DOTNET_CLI_HOME=str(work), DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_NOLOGO="1", DOTNET_TieredCompilation=str(tier))
    result = subprocess.run(args, cwd=work, env=env, timeout=240, encoding="utf-8",
                            errors="replace", stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode != code:
        raise RuntimeError(f"{args[0]} exited {result.returncode} (expected {code})\n"
                           f"STDOUT:\n{result.stdout}\nSTDERR:\n{result.stderr}")
    return result.stdout, result.stderr


def build_fixtures(work):
    entries = run(work, "dotnet", "--list-sdks")[0].splitlines()
    sdk = next((Path(m[1]) for line in entries
                if (m := re.fullmatch(re.escape(SDK) + r" \[(.+)\]", line))), None)
    if sdk is None:
        raise RuntimeError(f"requires SDK {SDK}")
    compiler = sdk / SDK / "Roslyn/bincore/csc.dll"
    reference = sdk.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = ["dotnet", compiler, "/noconfig", "/nostdlib", "/nologo", "/parallel-", "/optimize+",
           "/langversion:14", "/deterministic", "/warnaserror+"]
    for name in ("System.Runtime", "System.Console", "System.Collections"):
        csc.append("/r:" + str(reference / (name + ".dll")))

    run(work, *csc, "/target:library", "/out:ContractsLib.dll", CASES / "ContractsLib.cs")
    run(work, *csc, "/target:library", "/define:TWIN", "/out:TwinContractsLib.dll", CASES / "ContractsLib.cs")
    run(work, *csc, "/target:library", "/out:DerivedLib.dll",
        "/r:ContractsLib.dll", CASES / "DerivedLib.cs")
    run(work, *csc, "/target:library", "/out:VarianceClient.dll",
        "/r:ContractsLib.dll", "/r:Twin=TwinContractsLib.dll", "/r:DerivedLib.dll",
        CASES / "VarianceClient.cs")
    run(work, *csc, "/target:exe", "/out:Oracle.dll",
        "/r:ContractsLib.dll", "/r:Twin=TwinContractsLib.dll", "/r:DerivedLib.dll",
        "/r:VarianceClient.dll", CASES / "Oracle.cs")

    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    (work / "Oracle.runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="utf-8")

    t0, _ = run(work, "dotnet", "Oracle.dll", tier=0)
    t1, _ = run(work, "dotnet", "Oracle.dll", tier=1)
    if t0 != t1:
        raise RuntimeError(f"tier-0 vs tier-1 oracle mismatch:\n{t0}\nvs\n{t1}")
    rows = t0.splitlines()
    if len(rows) != len(ENTRIES):
        raise RuntimeError(f"expected {len(ENTRIES)} rows, got {len(rows)}\n{t0}")
    (work / "cases.tsv").write_text(t0, encoding="utf-8")
    print(f"Microsoft .NET {FX} SDK {SDK} entries={len(rows)} tiered=0==1", flush=True)
    for dll in ("ContractsLib.dll", "TwinContractsLib.dll", "DerivedLib.dll", "VarianceClient.dll"):
        print(dll, "SHA256", hashlib.sha256((work / dll).read_bytes()).hexdigest(), flush=True)
    return {line.split("\t")[1]: line for line in rows}


def run_positive(work, host, audit, tag, reverse):
    libs = ("TwinContractsLib.dll", "DerivedLib.dll", "ContractsLib.dll") if reverse else (
        "ContractsLib.dll", "DerivedLib.dll", "TwinContractsLib.dll")
    order = "rev" if reverse else "fwd"
    args = [host, "--load", libs[0], "--load", libs[1], "--load", libs[2], "VarianceClient.dll", "cases.tsv"]
    trace = work / f"{tag}_{order}_trace.tsv"
    managed = work / f"{tag}_{order}_managed.tsv"
    if audit:
        args.extend([trace, managed])
    elif tag == "compat_priority":
        args.append(trace)
    out, err = run(work, *args, code=0)
    lines = out.splitlines()
    expected = [f"PASS VarianceCheckApp::{name} 5" for name in ENTRIES]
    expected.append(f"NovaCLR priority methods={len(ENTRIES)} rows={len(ENTRIES) * 5} exceptions=0")
    if lines != expected or err.strip():
        raise RuntimeError(f"{tag} ({order}) mismatch:\nOUT:\n{out}\nERR:\n{err}")
    if (audit or tag == "compat_priority") and (not trace.is_file() or not trace.stat().st_size):
        raise RuntimeError(f"{tag} ({order}) missing instruction trace")
    if audit:
        m_lines = managed.read_text(encoding="utf-8").splitlines()
        enters = sum(1 for l in m_lines if l.endswith("\tenter"))
        returns = sum(1 for l in m_lines if l.endswith("\treturn"))
        unwinds = sum(1 for l in m_lines if l.endswith("\tunwind"))
        if enters == 0 or enters != returns + unwinds:
            raise RuntimeError(f"{tag} ({order}) unbalanced managed trace: enter={enters} ret={returns} unw={unwinds}")
        print(f"NovaCLR {tag} ({order}) PASS {len(ENTRIES)}/{len(ENTRIES)} managed_enter={enters}", flush=True)
    else:
        print(f"NovaCLR {tag} ({order}) PASS {len(ENTRIES)}/{len(ENTRIES)}", flush=True)


def run_missing_dep(work, host, audit, tag, rows):
    tsv = work / f"{tag}_missing.tsv"
    tsv.write_text(rows["NullAndTwinIsolation"] + "\n" + rows["LocalVarianceAndInvariance"] + "\n", encoding="utf-8")
    args = [host, "--load", "ContractsLib.dll", "--load", "DerivedLib.dll", "VarianceClient.dll", tsv]
    if audit:
        args.extend([work / f"{tag}_missing_trace.tsv", work / f"{tag}_missing_managed.tsv"])
    elif tag == "compat_priority":
        args.append(work / f"{tag}_missing_trace.tsv")
    out, err = run(work, *args, code=1)
    if out.splitlines() != ["PASS VarianceCheckApp::LocalVarianceAndInvariance 5",
                            "NovaCLR priority methods=2 rows=10 exceptions=0"]:
        raise RuntimeError(f"{tag} missing-dep recovery mismatch:\n{out}\n{err}")
    err_lines = err.splitlines()
    if len(err_lines) != 10 or sum("status=5" in l for l in err_lines) != 5:
        raise RuntimeError(f"{tag} missing-dep unexpected errors:\n{err}")
    print(f"NovaCLR {tag} missing_dep=refused recovery=1", flush=True)


def verify(work, plain, native, audit, checks):
    rows = build_fixtures(work)
    for host, is_audit, tag in ((plain, False, "priority_plain"),
                                (native, False, "compat_priority"),
                                (audit, True, "bcl_audit_host")):
        if host is None:
            continue
        resolved = host.resolve(strict=True)
        run_positive(work, resolved, is_audit, tag, False)
        run_positive(work, resolved, is_audit, tag, True)
        run_missing_dep(work, resolved, is_audit, tag, rows)
    if checks is not None:
        out, err = run(work, checks.resolve(strict=True),
                       "ContractsLib.dll", "TwinContractsLib.dll", "DerivedLib.dll", "VarianceClient.dll")
        expected = "VarianceDynamicChecks mutations=7 recovery=1"
        if out.strip() != expected or err.strip():
            raise RuntimeError(f"checks mismatch:\nOUT:{out}\nERR:{err}")
        print("NovaCLR", expected, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--checks", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if not args.reference_only and not (args.plain or args.native or args.audit or args.checks):
        parser.error("specify --reference-only or at least one host")
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args.plain, args.native, args.audit, args.checks)
    else:
        with tempfile.TemporaryDirectory(prefix="novaclr-z826-") as folder:
            verify(Path(folder).resolve(), args.plain, args.native, args.audit, args.checks)
