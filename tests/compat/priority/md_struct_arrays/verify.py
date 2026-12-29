"""Differential verification of multidimensional value-type, generic-struct, rank-3, and cross-assembly arrays vs .NET 10.0.14."""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
RUNTIME = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)

POSITIVE_ENTRIES = (
    "Control",
    "IntRank3Full",
    "PointMatrix2DAnd3D",
    "RefPointMatrixGcAndReclaim",
    "GenericBox1Matrices",
    "GenericPair2DAnd3D",
    "GenericPairGcReclaim",
    "CrossPoint2DAnd3DDirect",
    "CrossMatrixMethodCalls",
    "CrossRefMatrixGcReclaim",
)

TAMPERED_REFUSALS = (
    "RefuseWrongRankGet",
    "RefuseWrongElementSet",
    "RefuseWrongGenericArg",
    "RefuseNonCanonicalLocal",
    "RefuseWrongCtorArity",
    "RefuseRank33",
)


def runtimeconfig(work, stem):
    (work / f"{stem}.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}',
        encoding="ascii",
    )


def check_managed(work, trace):
    images = {hashlib.sha256(p.read_bytes()).hexdigest(): p.name for p in work.glob("*.dll")}
    deps_calls = Counter()
    twin_calls = Counter()
    core_calls = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, origin, caller, site, operand, target, token, method, action = line.split("\t")
        tgt_name = images.get(target, "CoreLib")
        edge = (entry, origin, caller, site, operand, target, token, method)
        if action == "enter":
            if not token.startswith("06"):
                raise ValueError(f"Expected concrete MethodDef target in {line}")
            stack.append(edge)
            if tgt_name == "Deps.dll":
                deps_calls[method] += 1
            elif tgt_name == "Twin.dll":
                twin_calls[method] += 1
            else:
                core_calls[method] += 1
        elif action == "return" or action == "unwind":
            if not stack or stack.pop() != edge:
                raise ValueError(f"Unmatched {action} in {line}")
        elif action in ("service", "throw"):
            if not token.startswith("06"):
                raise ValueError(f"Expected concrete MethodDef target in {line}")
        else:
            raise ValueError(f"Unknown action in {line}")
    if stack:
        raise ValueError(f"Unclosed managed call frames: {stack}")
    required_deps = {
        "MdDeps.CrossPoint::.ctor",
        "MdDeps.CrossPoint::Score",
        "MdDeps.CrossMatrixOps::MakeGrid",
        "MdDeps.CrossMatrixOps::MutateCell",
        "MdDeps.CrossMatrixOps::SumGrid",
        "MdDeps.CrossMatrixOps::CopyAndClear",
        "MdDeps.CrossMatrixOps::MakeRefGrid",
        "MdDeps.CrossMatrixOps::ReadRefGrid",
    }
    missing = required_deps - set(deps_calls)
    if missing:
        raise ValueError(f"Missing Deps.dll managed calls: {sorted(missing)}; saw {dict(deps_calls)}")
    if twin_calls.get("MdDeps.CrossMatrixOps::MakeGrid", 0) < 5 or twin_calls.get("MdDeps.CrossMatrixOps::SumGrid", 0) < 5:
        raise ValueError(f"Missing Twin.dll managed calls: {dict(twin_calls)}")
    return dict(deps_calls), dict(twin_calls), sum(core_calls.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--baseline", type=Path, help="Optional NY20 baseline priority_plain.exe to verify red failures")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    owned = args.output is None
    work = Path(tempfile.mkdtemp(prefix="nclr-md-structs-")).resolve() if owned else args.output.resolve()
    if not owned:
        if work.exists():
            shutil.rmtree(work)
        work.mkdir(parents=True)
    (work / "private").mkdir()

    try:
        dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
        compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
        ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
        shared = dotnet.parent / "shared/Microsoft.NETCore.App" / RUNTIME
        env = dict(os.environ, DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")

        def run(label, *cmd, allow_fail=False):
            proc = subprocess.run(cmd, cwd=work, env=env, timeout=180, capture_output=True)
            (work / f"{label}.out").write_bytes(proc.stdout)
            (work / f"{label}.err").write_bytes(proc.stderr)
            if not allow_fail and (proc.returncode or proc.stderr):
                raise RuntimeError(
                    f"{label} failed rc={proc.returncode}\nout={proc.stdout.decode(errors='replace')}\n"
                    f"err={proc.stderr.decode(errors='replace')}"
                )
            return proc

        flags = [
            dotnet, compiler, "/nostdlib+", "/nologo", "/optimize+", "/deterministic+",
            "/langversion:14",
            f"/reference:{ref}/System.Runtime.dll",
            f"/reference:{ref}/System.Console.dll",
        ]
        for lib in ("Deps", "Twin"):
            run("build-" + lib, *flags, "/target:library", f"/out:{lib}.dll", HERE / "Deps.cs")
        run("build-private", *flags, "/target:library", "/define:HIDDEN", "/out:private/Deps.dll", HERE / "Deps.cs")
        run("build-Cases", *flags, "/target:exe", "/reference:Deps.dll", "/reference:Twin=Twin.dll",
            "/out:Cases.dll", HERE / "Cases.cs")
        runtimeconfig(work, "Cases")

        probe_flags = [
            *flags,
            f"/reference:{ref}/System.Collections.Immutable.dll",
            f"/reference:{ref}/System.Reflection.Metadata.dll",
            f"/reference:{ref}/System.Runtime.Loader.dll",
            "/target:exe",
            "/out:TamperedProbe.dll",
            HERE / "TamperedProbe.cs",
        ]
        run("build-TamperedProbe", *probe_flags)
        runtimeconfig(work, "TamperedProbe")

        for dll in ("Deps.dll", "Twin.dll", "private/Deps.dll", "Cases.dll", "TamperedProbe.dll"):
            p = work / dll
            print(f"SHA256 {dll} {hashlib.sha256(p.read_bytes()).hexdigest()}")

        # 1. Run .NET 10.0.14 reference oracle
        oracle_out = run("oracle-Cases", dotnet, "--fx-version", RUNTIME, "Cases.dll").stdout.decode("utf-8").splitlines()
        if len(oracle_out) != len(POSITIVE_ENTRIES):
            raise ValueError(f"Expected {len(POSITIVE_ENTRIES)} oracle rows, got {len(oracle_out)}")
        rows = {}
        for name, row in zip(POSITIVE_ENTRIES, oracle_out, strict=True):
            owner, method, *vals = row.split("\t")
            if owner != "MdStructArrayCases" or method != name or len(vals) != 5:
                raise ValueError(f"Malformed oracle row: {row}")
            if any(not -(2**31) <= int(v) < 2**31 for v in vals):
                raise ValueError(f"Out of range oracle row: {row}")
            rows[name] = row
        (work / "cases.tsv").write_text("\n".join(oracle_out) + "\n", encoding="ascii")

        tprobe_out = run("oracle-TamperedProbe", dotnet, "--fx-version", RUNTIME, "TamperedProbe.dll", str(work)).stdout.decode("utf-8").splitlines()
        oracle_rejects = [l for l in tprobe_out if l.startswith("ORACLE_REJECT\t")]
        if len(oracle_rejects) != 5:
            raise ValueError(f"Expected 5 .NET 10 TamperedMatrix oracle rejects, got {oracle_rejects}")
        print(f"SHA256 TamperedMatrix.dll {hashlib.sha256((work / 'TamperedMatrix.dll').read_bytes()).hexdigest()}")
        print(f"ORACLE .NET {RUNTIME} Cases={len(POSITIVE_ENTRIES)}x5 TamperedMatrix_rejects={len(oracle_rejects)}")

        # 2. Optional NY20 baseline red-failure check
        if args.baseline:
            bproc = run(
                "baseline-Cases",
                args.baseline.resolve(strict=True),
                "--load", "Deps.dll", "--load", "Twin.dll",
                "Cases.dll", "cases.tsv",
                allow_fail=True,
            )
            if bproc.returncode == 0:
                raise RuntimeError("Expected NY20 baseline to fail on md_struct_arrays Cases.dll!")
            bout = bproc.stdout.decode("utf-8").splitlines()
            berr = bproc.stderr.decode("utf-8").splitlines()
            print(f"BASELINE NY20 red verified: rc={bproc.returncode} pass={sum(l.startswith('PASS ') for l in bout)}/{len(POSITIVE_ENTRIES)} err_lines={len(berr)}")

        # 3. Positive Cases.dll across plain / trace / audit (bare + CoreLib-loaded) in BOTH load orders
        expected = [f"PASS MdStructArrayCases::{name} 5" for name in POSITIVE_ENTRIES]
        expected.append(f"NovaCLR priority methods={len(POSITIVE_ENTRIES)} rows={len(POSITIVE_ENTRIES) * 5} exceptions=0")
        plain_exe = args.plain.resolve(strict=True)
        hosts = [("plain", plain_exe, False)]
        if args.native:
            hosts.append(("trace", args.native.resolve(strict=True), False))
        if args.audit:
            hosts.append(("audit-bare", args.audit.resolve(strict=True), False))
            hosts.append(("audit-corelib", args.audit.resolve(strict=True), True))

        core_loads = [
            "--load", str(shared / "System.Private.CoreLib.dll"),
            "--load", str(shared / "System.Runtime.dll"),
        ]

        for mode, host, with_core in hosts:
            events = None
            for order, libs in enumerate([("Deps.dll", "Twin.dll"), ("Twin.dll", "Deps.dll")]):
                prefix = f"cases-{mode}-{order}"
                extra = [] if mode == "plain" else [f"{prefix}-trace.tsv"]
                if mode.startswith("audit"):
                    extra.append(f"{prefix}-managed.tsv")
                loads = [arg for lib in libs for arg in ("--load", lib)]
                if with_core:
                    loads = loads + core_loads if order == 0 else core_loads + loads
                out = run(prefix, host, *loads, "Cases.dll", "cases.tsv", *extra).stdout.decode("utf-8").splitlines()
                if out != expected:
                    raise ValueError(f"{prefix}: unexpected output {out}")
                if extra:
                    cur = [(work / f).read_bytes() for f in extra]
                    if not all(cur):
                        raise ValueError(f"{prefix}: empty trace/audit file")
                    if events is not None and events != cur:
                        raise ValueError(f"{prefix}: load-order divergence in trace/audit output!")
                    events = cur
                    if mode.startswith("audit"):
                        deps_calls, twin_calls, core_n = check_managed(work, work / extra[-1])
            if mode.startswith("audit"):
                print(f"Cases {mode}: {len(POSITIVE_ENTRIES) * 5}x2 PASS (byte-identical; Deps={sum(deps_calls.values())} Twin={sum(twin_calls.values())} CoreLib={core_n})")
            else:
                print(f"Cases {mode}: {len(POSITIVE_ENTRIES) * 5}x2 PASS")

        # 4. Tampered signature/rank/element/generic-arg refusals + same-context Control recovery
        ctrl_tampered = "\t".join(["TamperedMatrixCases", "Control"] + [str(x ^ 0x3333) for x in INPUTS])
        recovery_tampered = [
            "PASS TamperedMatrixCases::Control 5",
            "NovaCLR priority methods=2 rows=10 exceptions=0",
        ]
        for bad_method in TAMPERED_REFUSALS:
            tsv = work / f"tampered-{bad_method}.tsv"
            tsv.write_text(f"TamperedMatrixCases\t{bad_method}\t0\t0\t0\t0\t0\n{ctrl_tampered}\n", encoding="ascii")
            proc = run(f"tampered-{bad_method}", plain_exe, "TamperedMatrix.dll", tsv.name, allow_fail=True)
            out = proc.stdout.decode("utf-8").splitlines()
            err = proc.stderr.decode("utf-8").splitlines()
            if proc.returncode != 1 or out != recovery_tampered or len(err) != 10:
                raise ValueError(f"{bad_method}: unexpected refusal/recovery rc={proc.returncode}\nout={out}\nerr={err}")
            for i, x in enumerate(INPUTS):
                want_head = f"TamperedMatrixCases::{bad_method} input={x} expected=0 actual={-(2**31)} status="
                if not err[2 * i].startswith(want_head) or err[2 * i][-1] not in {"3", "5"}:
                    raise ValueError(f"{bad_method}: unexpected status line {err[2 * i]}")
        print(f"Tampered matrix signature/rank refusals + same-context recovery: {len(TAMPERED_REFUSALS)}/{len(TAMPERED_REFUSALS)} PASS")

        # 5. Private field (HIDDEN Deps.dll) & missing Deps.dll refusal + same-context recovery
        priv_tsv = work / "refuse-private.tsv"
        priv_tsv.write_text(
            rows["CrossPoint2DAnd3DDirect"] + "\n" + rows["CrossMatrixMethodCalls"] + "\n" + rows["Control"] + "\n",
            encoding="ascii",
        )
        pproc = run("refuse-private", plain_exe, "--load", "private/Deps.dll", "--load", "Twin.dll",
                    "Cases.dll", priv_tsv.name, allow_fail=True)
        pout = pproc.stdout.decode("utf-8").splitlines()
        perr = pproc.stderr.decode("utf-8").splitlines()
        if pproc.returncode != 1 or pout != [
            "PASS MdStructArrayCases::CrossMatrixMethodCalls 5",
            "PASS MdStructArrayCases::Control 5",
            "NovaCLR priority methods=3 rows=15 exceptions=0",
        ] or len(perr) != 10 or not all("status=3" in perr[2 * i] and "inaccessible" in perr[2 * i + 1] for i in range(5)):
            raise ValueError(f"Unexpected HIDDEN private refusal:\nrc={pproc.returncode}\nout={pout}\nerr={perr}")

        miss_tsv = work / "refuse-missing.tsv"
        miss_tsv.write_text(
            rows["CrossPoint2DAnd3DDirect"] + "\n" + rows["PointMatrix2DAnd3D"] + "\n" +
            rows["GenericPair2DAnd3D"] + "\n" + rows["Control"] + "\n",
            encoding="ascii",
        )
        mproc = run("refuse-missing", plain_exe, "--load", "Twin.dll", "Cases.dll", miss_tsv.name, allow_fail=True)
        mout = mproc.stdout.decode("utf-8").splitlines()
        merr = mproc.stderr.decode("utf-8").splitlines()
        if mproc.returncode != 1 or mout != [
            "PASS MdStructArrayCases::PointMatrix2DAnd3D 5",
            "PASS MdStructArrayCases::GenericPair2DAnd3D 5",
            "PASS MdStructArrayCases::Control 5",
            "NovaCLR priority methods=4 rows=20 exceptions=0",
        ] or len(merr) != 10 or not all("status=5" in merr[2 * i] for i in range(5)):
            raise ValueError(f"Unexpected missing Deps refusal:\nrc={mproc.returncode}\nout={mout}\nerr={merr}")

        print("Private field (HIDDEN) & missing dependency refusals + same-context recovery: 2/2 PASS")
        print("ALL MULTIDIMENSIONAL STRUCT ARRAY DIFFERENTIAL CHECKS PASSED")
    except BaseException:
        print("Failure artifacts retained in:", work)
        raise
    if owned:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
