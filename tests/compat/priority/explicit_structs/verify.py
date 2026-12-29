"""Differential verification of explicit-layout structs (local, cross-assembly, raw IL, and refusals) vs .NET 10.0.14."""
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
    "LocalScalarFloatUnion",
    "LocalNestedOverlapCopy",
    "LocalGcWriteBarrierAndCollect",
    "LocalBoxUnboxMutate",
    "LocalBoxedEqualsAndObjectOps",
    "LocalArrayOpsAndGc",
    "LocalSizeAndRefQuery",
    "CrossScalarFloatUnion",
    "CrossNestedAndLocalEmbed",
    "CrossRefsGcLiveness",
    "CrossBoxUnboxTwinIdentity",
    "CrossArrayOpsAndGc",
    "CrossConstructorsAndMethods",
    "CrossSizeAndRefQuery",
)

RAW_ENTRIES = (
    "Control",
    "UnboxMutate",
    "CopyObjAndInitObj",
    "SizeOfExplicit",
    "UnboxRefStruct",
    "UnboxFaults",
)

# (method_name, expected_status, expected_reason_substring)
CS_REFUSALS = (
    ("RefuseLocalRefOverScalar", 3, "managed reference overlaps scalar storage"),
    ("RefuseLocalRefOverScalarPartial", 3, "managed reference overlaps scalar storage"),
    ("RefuseLocalRefOverRef", 3, "managed reference overlaps managed reference"),
    ("RefuseLocalRefOverRefObjStr", 3, "managed reference overlaps managed reference"),
    ("RefuseLocalRefMisaligned4", 3, "misaligned managed reference"),
    ("RefuseLocalRefMisaligned1", 3, "misaligned managed reference"),
    ("RefuseLocalNestedMisaligned", 3, "misaligned managed reference"),
    ("RefuseLocalScalarOverNestedRef", 3, "managed reference overlaps scalar storage"),
    ("RefuseLocalArrayRefOverRef", 3, "managed reference overlaps managed reference"),
    ("RefuseCrossRefOverScalar", 3, "managed reference overlaps scalar storage"),
    ("RefuseCrossRefOverRef", 3, "managed reference overlaps managed reference"),
    ("RefuseCrossRefMisaligned", 3, "misaligned managed reference"),
    ("RefuseCrossNestedMisaligned", 3, "misaligned managed reference"),
    ("RefuseCrossArrayRefOverScalar", 3, "managed reference overlaps scalar storage"),
)

META_REFUSALS = (
    ("RefuseNegFieldOffset", 7, "value field size limit"),
    ("RefuseSignBitFieldOffset", 7, "value field size limit"),
    ("RefuseOverflowFieldOffset", 7, "value field size limit"),
    ("RefuseNegClassSize", 7, "value size limit"),
    ("RefuseOverflowClassSize", 7, "value size limit"),
    ("RefuseBadPackingSize", 3, "invalid ClassLayout"),
    ("RefuseMissingFieldLayout", 3, "missing explicit field offset"),
    ("RefuseDuplicateFieldLayout", 3, "unexpected FieldLayout"),
    ("RefuseCyclicExplicit", 3, "recursive value type"),
)


def runtimeconfig(work, stem):
    (work / f"{stem}.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App",'
        '"version":"' + RUNTIME + '"},"rollForward":"Disable"}}',
        encoding="ascii",
    )


def check_managed(work, trace):
    images = {hashlib.sha256(p.read_bytes()).hexdigest(): p.name for p in work.glob("*.dll")}
    calls = Counter()
    twin_calls = Counter()
    stack = []
    for line in trace.read_text(encoding="utf-8-sig").splitlines():
        entry, origin, caller, site, operand, target, token, method, action = line.split("\t")
        if images.get(origin) not in {"Cases.dll", "Deps.dll", "Twin.dll"}:
            raise ValueError(f"Unexpected origin image in {line}")
        if images.get(target) not in {"Deps.dll", "Twin.dll"}:
            raise ValueError(f"Unexpected target image in {line}")
        edge = (entry, origin, caller, site, operand, target, token, method)
        if action == "enter":
            if not token.startswith("06"):
                raise ValueError(f"Expected concrete MethodDef target in {line}")
            stack.append(edge)
            if images[target] == "Twin.dll":
                twin_calls[method] += 1
            else:
                calls[method] += 1
        elif action != "return" or not stack or stack.pop() != edge:
            raise ValueError(f"Unmatched return in {line}")
    if stack:
        raise ValueError(f"Unclosed managed call frames: {stack}")
    required_deps = {
        "ExplicitDeps.CrossTagBox::.ctor",
        "ExplicitDeps.CrossUnion::.ctor",
        "ExplicitDeps.CrossUnion::Mix",
        "ExplicitDeps.CrossOps::Make",
        "ExplicitDeps.CrossOps::Mutate",
        "ExplicitDeps.CrossOps::ReadMix",
        "ExplicitDeps.CrossOps::SumArray",
        "ExplicitDeps.CrossOps::BoxRoundtrip",
        "ExplicitDeps.CrossOps::GcSurvive",
    }
    missing = required_deps - set(calls)
    if missing:
        raise ValueError(f"Missing Deps.dll managed calls: {sorted(missing)}; saw {dict(calls)}")
    if twin_calls.get("ExplicitDeps.CrossUnion::.ctor", 0) < 5 or twin_calls.get("ExplicitDeps.CrossUnion::Mix", 0) < 5:
        raise ValueError(f"Missing Twin.dll managed calls: {dict(twin_calls)}")
    return dict(calls), dict(twin_calls)


def check_refusal_run(proc, owner, bad_method, expected_status, expected_reason, recovery_lines, label):
    stdout_lines = proc.stdout.decode("utf-8").splitlines()
    stderr_lines = proc.stderr.decode("utf-8").splitlines()
    if proc.returncode != 1:
        raise ValueError(f"{label}: expected exit code 1, got {proc.returncode}\nout={stdout_lines}\nerr={stderr_lines}")
    if stdout_lines != recovery_lines:
        raise ValueError(f"{label}: recovery stdout mismatch\nwant={recovery_lines}\ngot ={stdout_lines}")
    if len(stderr_lines) != 10:
        raise ValueError(f"{label}: expected 10 stderr lines (5 inputs x 2), got {len(stderr_lines)}:\n{stderr_lines}")
    for i, x in enumerate(INPUTS):
        head = stderr_lines[2 * i]
        detail = stderr_lines[2 * i + 1]
        sentinel = -(2**31)
        want_prefix = f"{owner}::{bad_method} input={x} expected=0 actual={sentinel} status={expected_status}"
        if head != want_prefix:
            raise ValueError(f"{label}: unexpected status line for x={x}\nwant={want_prefix}\ngot ={head}")
        if expected_reason not in detail:
            raise ValueError(f"{label}: expected reason '{expected_reason}' in '{detail}'")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--baseline", type=Path, help="Optional NY19 baseline priority_plain.exe to verify red failures")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    owned = args.output is None
    work = Path(tempfile.mkdtemp(prefix="nclr-explicit-structs-")).resolve() if owned else args.output.resolve()
    if not owned:
        if work.exists():
            shutil.rmtree(work)
        work.mkdir(parents=True)
    (work / "private").mkdir()

    try:
        dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
        compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
        ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / RUNTIME / "ref/net10.0"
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
            "/out:RawIlProbe.dll",
            HERE / "RawIlProbe.cs",
        ]
        run("build-RawIlProbe", *probe_flags)
        runtimeconfig(work, "RawIlProbe")

        for dll in ("Deps.dll", "Twin.dll", "private/Deps.dll", "Cases.dll", "RawIlProbe.dll"):
            p = work / dll
            print(f"SHA256 {dll} {hashlib.sha256(p.read_bytes()).hexdigest()}")

        # 1. Run .NET 10.0.14 oracle for Cases.dll and RawIlProbe.dll
        oracle_out = run("oracle-Cases", dotnet, "--fx-version", RUNTIME, "Cases.dll").stdout.decode("utf-8").splitlines()
        if len(oracle_out) != len(POSITIVE_ENTRIES):
            raise ValueError(f"Expected {len(POSITIVE_ENTRIES)} oracle rows, got {len(oracle_out)}")
        rows = {}
        for name, row in zip(POSITIVE_ENTRIES, oracle_out, strict=True):
            owner, method, *vals = row.split("\t")
            if owner != "ExplicitStructCases" or method != name or len(vals) != 5:
                raise ValueError(f"Malformed oracle row: {row}")
            if any(not -(2**31) <= int(v) < 2**31 for v in vals):
                raise ValueError(f"Out of range oracle row: {row}")
            rows[name] = row
        (work / "cases.tsv").write_text("\n".join(oracle_out) + "\n", encoding="ascii")

        probe_out = run("oracle-RawIlProbe", dotnet, "--fx-version", RUNTIME, "RawIlProbe.dll", str(work)).stdout.decode("utf-8").splitlines()
        raw_rejects = [l for l in probe_out if l.startswith("ORACLE_REJECT\t")]
        if len(raw_rejects) != len(META_REFUSALS):
            raise ValueError(f"Expected {len(META_REFUSALS)} .NET 10 IllegalMeta oracle rejects, got {raw_rejects}")
        for dll in ("RawUnbox.dll", "IllegalMeta.dll"):
            p = work / dll
            print(f"SHA256 {dll} {hashlib.sha256(p.read_bytes()).hexdigest()}")
        print(f"ORACLE .NET {RUNTIME} Cases={len(POSITIVE_ENTRIES)}x5 RawUnbox={len(RAW_ENTRIES)}x5 IllegalMeta_rejects={len(raw_rejects)}")

        # 2. Optional NY19 baseline red-failure check
        if args.baseline:
            bproc = run(
                "baseline-Cases",
                args.baseline.resolve(strict=True),
                "--load", "Deps.dll", "--load", "Twin.dll",
                "Cases.dll", "cases.tsv",
                allow_fail=True,
            )
            if bproc.returncode == 0:
                raise RuntimeError("Expected NY19 baseline to fail on explicit_structs Cases.dll!")
            berr = bproc.stderr.decode("utf-8").splitlines()
            bout = bproc.stdout.decode("utf-8").splitlines()
            braw = run("baseline-RawUnbox", args.baseline.resolve(strict=True), "RawUnbox.dll", "raw_unbox.tsv", allow_fail=True)
            print(f"BASELINE red verified: Cases rc={bproc.returncode} pass={sum(l.startswith('PASS ') for l in bout)}/{len(POSITIVE_ENTRIES)} err_lines={len(berr)}; RawUnbox rc={braw.returncode}")

        # 3. Positive Cases.dll across plain / trace / audit in BOTH load orders
        expected_cases = [f"PASS ExplicitStructCases::{name} 5" for name in POSITIVE_ENTRIES]
        expected_cases.append(f"NovaCLR priority methods={len(POSITIVE_ENTRIES)} rows={len(POSITIVE_ENTRIES) * 5} exceptions=0")
        plain_exe = args.plain.resolve(strict=True)
        hosts = [("plain", plain_exe)]
        if args.native:
            hosts.append(("trace", args.native.resolve(strict=True)))
        if args.audit:
            hosts.append(("audit", args.audit.resolve(strict=True)))

        for mode, host in hosts:
            events = None
            for order, libs in enumerate([("Deps.dll", "Twin.dll"), ("Twin.dll", "Deps.dll")]):
                prefix = f"cases-{mode}-{order}"
                extra = [] if mode == "plain" else [f"{prefix}-trace.tsv"]
                if mode == "audit":
                    extra.append(f"{prefix}-managed.tsv")
                loads = [arg for lib in libs for arg in ("--load", lib)]
                out = run(prefix, host, *loads, "Cases.dll", "cases.tsv", *extra).stdout.decode("utf-8").splitlines()
                if out != expected_cases:
                    raise ValueError(f"{prefix}: unexpected output {out}")
                if extra:
                    cur = [(work / f).read_bytes() for f in extra]
                    if not all(cur):
                        raise ValueError(f"{prefix}: empty trace/audit file")
                    if events is not None and events != cur:
                        raise ValueError(f"{prefix}: load-order divergence in trace/audit output!")
                    events = cur
                    if mode == "audit":
                        deps_calls, twin_calls = check_managed(work, work / extra[-1])
            if mode == "audit":
                print(f"Cases {mode}: {len(POSITIVE_ENTRIES) * 5}x2 PASS (byte-identical across load orders; Deps={sum(deps_calls.values())} Twin={sum(twin_calls.values())} balanced calls)")
            else:
                print(f"Cases {mode}: {len(POSITIVE_ENTRIES) * 5}x2 PASS")

        # 4. Positive RawUnbox.dll (raw IL unbox 0x79, cpobj 0x70, initobj 0xfe15, sizeof 0xfe1c) across all hosts
        expected_raw = [f"PASS RawIlCases::{name} 5" for name in RAW_ENTRIES]
        expected_raw.append(f"NovaCLR priority methods={len(RAW_ENTRIES)} rows={len(RAW_ENTRIES) * 5} exceptions=0")
        for mode, host in hosts:
            prefix = f"raw-{mode}"
            extra = [] if mode == "plain" else [f"{prefix}-trace.tsv"]
            if mode == "audit":
                extra.append(f"{prefix}-managed.tsv")
            out = run(prefix, host, "RawUnbox.dll", "raw_unbox.tsv", *extra).stdout.decode("utf-8").splitlines()
            if out != expected_raw:
                raise ValueError(f"{prefix}: unexpected RawUnbox output {out}")
            print(f"RawUnbox {mode}: {len(RAW_ENTRIES) * 5} PASS")

        # 5. Refusals + same-context recovery for all 14 C# illegal layouts (local + cross-assembly)
        recovery_cases = [
            "PASS ExplicitStructCases::Control 5",
            "PASS ExplicitStructCases::LocalScalarFloatUnion 5",
            "PASS ExplicitStructCases::CrossScalarFloatUnion 5",
            "NovaCLR priority methods=4 rows=20 exceptions=0",
        ]
        for bad_method, exp_status, exp_reason in CS_REFUSALS:
            tsv = work / f"refuse-{bad_method}.tsv"
            tsv.write_text(
                f"ExplicitStructCases\t{bad_method}\t0\t0\t0\t0\t0\n"
                + rows["Control"] + "\n"
                + rows["LocalScalarFloatUnion"] + "\n"
                + rows["CrossScalarFloatUnion"] + "\n",
                encoding="ascii",
            )
            proc = run(
                f"refuse-{bad_method}",
                plain_exe, "--load", "Deps.dll", "--load", "Twin.dll",
                "Cases.dll", tsv.name,
                allow_fail=True,
            )
            check_refusal_run(proc, "ExplicitStructCases", bad_method, exp_status, exp_reason, recovery_cases, bad_method)
        print(f"CS illegal layout refusals + same-context recovery: {len(CS_REFUSALS)}/{len(CS_REFUSALS)} PASS")

        # 6. Refusals + same-context recovery for all 9 crafted IllegalMeta.dll metadata faults
        ctrl_meta = "\t".join(["IllegalMetaCases", "Control"] + [str(x ^ 0x4242) for x in INPUTS])
        recovery_meta = [
            "PASS IllegalMetaCases::Control 5",
            "NovaCLR priority methods=2 rows=10 exceptions=0",
        ]
        for bad_method, exp_status, exp_reason in META_REFUSALS:
            tsv = work / f"meta-{bad_method}.tsv"
            tsv.write_text(
                f"IllegalMetaCases\t{bad_method}\t0\t0\t0\t0\t0\n{ctrl_meta}\n",
                encoding="ascii",
            )
            proc = run(f"meta-{bad_method}", plain_exe, "IllegalMeta.dll", tsv.name, allow_fail=True)
            check_refusal_run(proc, "IllegalMetaCases", bad_method, exp_status, exp_reason, recovery_meta, bad_method)
        print(f"Crafted IllegalMeta.dll refusals + same-context recovery: {len(META_REFUSALS)}/{len(META_REFUSALS)} PASS")

        # 7. Private field refusal (HIDDEN Deps.dll) & missing Deps.dll refusal + same-context recovery
        priv_tsv = work / "refuse-private.tsv"
        priv_tsv.write_text(
            rows["CrossScalarFloatUnion"] + "\n" + rows["CrossConstructorsAndMethods"] + "\n" + rows["Control"] + "\n",
            encoding="ascii",
        )
        pproc = run(
            "refuse-private",
            plain_exe, "--load", "private/Deps.dll", "--load", "Twin.dll",
            "Cases.dll", priv_tsv.name,
            allow_fail=True,
        )
        pout = pproc.stdout.decode("utf-8").splitlines()
        perr = pproc.stderr.decode("utf-8").splitlines()
        if pproc.returncode != 1 or pout != [
            "PASS ExplicitStructCases::CrossConstructorsAndMethods 5",
            "PASS ExplicitStructCases::Control 5",
            "NovaCLR priority methods=3 rows=15 exceptions=0",
        ] or len(perr) != 10 or not all("status=3" in perr[2 * i] and "inaccessible" in perr[2 * i + 1] for i in range(5)):
            raise ValueError(f"Unexpected private field refusal:\nrc={pproc.returncode}\nout={pout}\nerr={perr}")

        miss_tsv = work / "refuse-missing.tsv"
        miss_tsv.write_text(
            rows["CrossScalarFloatUnion"] + "\n" + rows["LocalScalarFloatUnion"] + "\n" + rows["Control"] + "\n",
            encoding="ascii",
        )
        mproc = run(
            "refuse-missing",
            plain_exe, "--load", "Twin.dll",
            "Cases.dll", miss_tsv.name,
            allow_fail=True,
        )
        mout = mproc.stdout.decode("utf-8").splitlines()
        merr = mproc.stderr.decode("utf-8").splitlines()
        if mproc.returncode != 1 or mout != [
            "PASS ExplicitStructCases::LocalScalarFloatUnion 5",
            "PASS ExplicitStructCases::Control 5",
            "NovaCLR priority methods=3 rows=15 exceptions=0",
        ] or len(merr) != 10 or not all("status=5" in merr[2 * i] for i in range(5)):
            raise ValueError(f"Unexpected missing Deps.dll refusal:\nrc={mproc.returncode}\nout={mout}\nerr={merr}")
        print("Private field (HIDDEN) & missing dependency refusals + same-context recovery: 2/2 PASS")
        print("ALL EXPLICIT STRUCT DIFFERENTIAL CHECKS PASSED")
    except BaseException:
        print("Failure artifacts retained in:", work)
        raise
    if owned:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
