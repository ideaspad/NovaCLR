"""Compare cross-assembly generic overload, arity, version, constraint, and GC isolation against .NET 10."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)

FLOW_CASES = (
    "Control", "Simple", "Higher", "Initial", "Updated",
    "AritiesInitial", "AritiesUpdated", "Parallel",
    "Lower", "Missing", "Retry", "ExactRetry", "ControlBeforeHigher",
    "Save", "Recall", "Drop",
)
FLOW_REFUSALS = ("FinalizerCollect", "WaitFinalizers")
OVERLOAD_PLAIN = (
    "SameAsmOverload", "CrossAsmSameName", "NestedCrossAsm",
    "ConstrainedCrossAsm", "StaticRootsSave", "StaticRootsCheck",
)
OVERLOAD_ALL = (*OVERLOAD_PLAIN, "CastAndTypeof")


def fingerprint(path):
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    print(f"{path} SHA256 {digest}", flush=True)


def run(work, label, *command, expected_exit=0, tiered=None):
    env = dict(os.environ)
    if tiered is not None:
        env["DOTNET_TieredCompilation"] = str(tiered)
    proc = subprocess.run(command, cwd=work, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    (work / f"{label}.out").write_bytes(proc.stdout)
    (work / f"{label}.err").write_bytes(proc.stderr)
    out = proc.stdout.decode("utf-8", errors="replace").splitlines()
    err = proc.stderr.decode("utf-8", errors="replace").splitlines()
    if proc.returncode != expected_exit:
        raise RuntimeError(
            f"{label} exited {proc.returncode} (expected {expected_exit})\n"
            f"STDOUT:\n" + "\n".join(out) + "\nSTDERR:\n" + "\n".join(err)
        )
    return out, err


def prepare(work, dotnet_root):
    work.mkdir(parents=True, exist_ok=True)
    dotnet = dotnet_root / ("dotnet.exe" if os.name == "nt" else "dotnet")
    csc = dotnet_root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet_root / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    refs = ("System.Runtime", "System.Runtime.Loader", "System.Console", "System.IO")

    def build(folder, name, source, *options, exe=False):
        target = work / folder / (name + ".dll")
        target.parent.mkdir(parents=True, exist_ok=True)
        run(work, f"build-{folder}-{name}", dotnet, csc, "-noconfig", "-nologo", "-nostdlib+",
            "-langversion:14", "-optimize+", "-deterministic+", "-warnaserror+",
            "-target:exe" if exe else "-target:library",
            *(f"-r:{pack / (r + '.dll')}" for r in refs), f"-out:{target}", *options, HERE / source)
        fingerprint(target)
        return target

    first = build("first", "Nodes", "Nodes.cs")
    later = build("later", "Nodes", "Nodes.cs", "-define:NEWER")
    alpha = build("alpha", "Alpha", "Nodes.cs")
    beta = build("beta", "Beta", "Nodes.cs", "-define:NEWER")
    links = build("links", "Links", "Links.cs")
    links_stub = build("stub", "Links", "Links.cs", "-define:UNCONSTRAINED")
    worker = build("worker", "Worker", "Worker.cs", f"-r:{first}", f"-r:{links}")
    strict = build("strict", "StrictWorker", "Worker.cs", f"-r:{later}", f"-r:{links}")
    bad_worker = build("bad_worker", "BadWorker", "Worker.cs", "-define:BAD_COLLECT")
    flow = build(
        "flow", "Flow", "Flow.cs",
        f"-resource:{first},First.dll",
        f"-resource:{later},Later.dll",
        f"-resource:{links},Links.dll",
        f"-resource:{worker},Worker.dll",
        f"-resource:{strict},StrictWorker.dll",
        f"-resource:{bad_worker},BadWorker.dll",
        exe=True,
    )
    if set(flow.parent.glob("*.dll")) != {flow} or first.read_bytes() == later.read_bytes():
        raise ValueError("unexpected adjacent or identical Flow fixtures")

    probe = build(
        "probe", "OverloadProbe", "OverloadProbe.cs",
        f"-r:A={alpha}", f"-r:B={beta}", f"-r:{links}",
        exe=True,
    )
    bad_constraints = build(
        "bad_constraints", "BadConstraints", "OverloadProbe.cs",
        "-define:BAD_CONSTRAINTS",
        f"-r:A={alpha}", f"-r:B={beta}", f"-r:{links_stub}",
    )

    cfg = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": FX},
                              "rollForward": "Disable"}}
    flow.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")
    probe.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="utf-8")

    # Verify Flow reference on .NET 10.0.14 tier=0 and tier=1
    flow_rows = None
    for tier in (0, 1):
        out, _ = run(work, f"flow-ref-{tier}", dotnet, "--fx-version", FX, flow, tiered=tier)
        if not out or out[0] != FX or len(out) != 1 + len(FLOW_CASES) + len(FLOW_REFUSALS):
            raise ValueError(f"unexpected Flow reference tier={tier}\n" + "\n".join(out))
        if flow_rows is not None and out != flow_rows:
            raise ValueError(f"Flow reference drift between tier=0 and tier=1")
        flow_rows = out
        print(f".NET {FX} Flow tier={tier} passed {(len(FLOW_CASES) + len(FLOW_REFUSALS)) * len(INPUTS)} rows",
              flush=True)

    flow_pos = work / "flow.tsv"
    flow_pos.write_text("\n".join(flow_rows[1:1 + len(FLOW_CASES)]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(flow_pos)
    refusal_rows = flow_rows[1 + len(FLOW_CASES):]
    finalizer_tsv = work / "finalizer_collect.tsv"
    finalizer_tsv.write_text(refusal_rows[0] + "\n", encoding="utf-8", newline="\n")
    wait_tsv = work / "wait_finalizers.tsv"
    wait_tsv.write_text(refusal_rows[1] + "\n", encoding="utf-8", newline="\n")

    # Verify OverloadProbe reference on .NET 10.0.14 tier=0 and tier=1
    # Copy Alpha/Beta/Links beside OverloadProbe only for dotnet reference execution, into a separate dir
    ref_dir = work / "probe_ref"
    ref_dir.mkdir(parents=True, exist_ok=True)
    for item in (probe, probe.with_suffix(".runtimeconfig.json"), alpha, beta, links):
        shutil.copy2(item, ref_dir / item.name)
    probe_rows = None
    for tier in (0, 1):
        out, _ = run(work, f"probe-ref-{tier}", dotnet, "--fx-version", FX, ref_dir / probe.name, tiered=tier)
        if not out or out[0] != FX or len(out) != 1 + len(OVERLOAD_ALL):
            raise ValueError(f"unexpected OverloadProbe reference tier={tier}\n" + "\n".join(out))
        if probe_rows is not None and out != probe_rows:
            raise ValueError("OverloadProbe reference drift between tier=0 and tier=1")
        probe_rows = out
        print(f".NET {FX} OverloadProbe tier={tier} passed {len(OVERLOAD_ALL) * len(INPUTS)} rows", flush=True)

    probe_plain_tsv = work / "probe_plain.tsv"
    probe_plain_tsv.write_text("\n".join(probe_rows[1:1 + len(OVERLOAD_PLAIN)]) + "\n",
                               encoding="utf-8", newline="\n")
    probe_all_tsv = work / "probe_all.tsv"
    probe_all_tsv.write_text("\n".join(probe_rows[1:]) + "\n", encoding="utf-8", newline="\n")
    fingerprint(probe_all_tsv)

    # Host Worker TSV (Simple and Run expected values match Nodes 1.0.0.0: x ^ 19)
    worker_tsv = work / "worker_exact.tsv"
    worker_lines = [
        "\t".join(["Worker", m, *(str(x ^ 19) for x in INPUTS)]) for m in ("Simple", "Run")
    ]
    worker_tsv.write_text("\n".join(worker_lines) + "\n", encoding="utf-8", newline="\n")

    # Constraint refusal TSVs
    bad_class_tsv = work / "bad_class.tsv"
    bad_class_tsv.write_text("\t".join(["BadConstraints", "BadClassConstraint", *(str(x) for x in INPUTS)]) + "\n",
                             encoding="utf-8", newline="\n")
    bad_new_tsv = work / "bad_new.tsv"
    bad_new_tsv.write_text("\t".join(["BadConstraints", "BadNewConstraint", *(str(x) for x in INPUTS)]) + "\n",
                           encoding="utf-8", newline="\n")
    cross_only_tsv = work / "cross_only.tsv"
    cross_only_tsv.write_text(probe_rows[2] + "\n", encoding="utf-8", newline="\n")

    return {
        "first": first, "later": later, "alpha": alpha, "beta": beta, "links": links,
        "links_stub": links_stub,
        "worker": worker, "flow": flow, "probe": probe, "bad_constraints": bad_constraints,
        "flow_pos": flow_pos, "finalizer_tsv": finalizer_tsv, "wait_tsv": wait_tsv,
        "probe_plain_tsv": probe_plain_tsv, "probe_all_tsv": probe_all_tsv,
        "worker_tsv": worker_tsv, "bad_class_tsv": bad_class_tsv, "bad_new_tsv": bad_new_tsv,
        "cross_only_tsv": cross_only_tsv,
        "shared": dotnet_root / "shared/Microsoft.NETCore.App" / FX,
    }


def check_pass(work, label, host, deps, target, tsv, type_name, methods):
    args = [arg for dep in deps for arg in ("--load", dep)]
    out, err = run(work, label, host, *args, target, tsv)
    expected = [f"PASS {type_name}::{m} {len(INPUTS)}" for m in methods]
    expected.append(f"NovaCLR priority methods={len(methods)} rows={len(methods) * len(INPUTS)} exceptions=0")
    if out != expected or err:
        raise ValueError(f"{label} mismatch\nOUT:\n" + "\n".join(out) + "\nERR:\n" + "\n".join(err))
    print(f"OK {label}: {out[-1]}", flush=True)


def check_refusal(work, label, host, deps, target, tsv, expected_count, status_codes, reason_substr=None):
    args = [arg for dep in deps for arg in ("--load", dep)]
    out, err = run(work, label, host, *args, target, tsv, expected_exit=1)
    summary = f"NovaCLR priority methods={expected_count} rows={expected_count * len(INPUTS)} exceptions=0"
    if out != [summary] or len(err) != 2 * expected_count * len(INPUTS):
        raise ValueError(f"{label} unexpected refusal shape\nOUT:\n" + "\n".join(out) + "\nERR:\n" + "\n".join(err))
    for header, detail in zip(err[::2], err[1::2]):
        if not any(f"status={code}" in header for code in status_codes):
            raise ValueError(f"{label} wrong status: {header}")
        if reason_substr and reason_substr not in detail:
            raise ValueError(f"{label} wrong detail (expected '{reason_substr}'): {detail}")
    print(f"OK refusal {label}: {err[0]} | {err[1].strip()}", flush=True)


def verify_host(work, tag, host, f):
    # 1. Flow.dll across plain, registered-old, registered-new, reversed
    for mode, deps in (
        ("plain", ()),
        ("reg-old", (f["first"], f["links"])),
        ("reg-new", (f["later"], f["links"])),
        ("reg-rev", (f["links"], f["later"], f["first"])),
    ):
        check_pass(work, f"{tag}-flow-{mode}", host, deps, f["flow"], f["flow_pos"], "Flow", FLOW_CASES)

    # 2. Private GC refusal guards (finalizer + GC.Collect, GC.WaitForPendingFinalizers)
    check_refusal(work, f"{tag}-refuse-fin-collect", host, (), f["flow"], f["finalizer_tsv"],
                  1, (5,), "private method requires shared domain state")
    check_refusal(work, f"{tag}-refuse-wait-fin", host, (), f["flow"], f["wait_tsv"],
                  1, (5,), "private method requires shared domain state")

    # 3. Explicit ABI host exact-version refusal + recovery
    check_refusal(work, f"{tag}-host-version-refuse", host, (f["later"], f["links"]),
                  f["worker"], f["worker_tsv"], 2, (5,))
    check_pass(work, f"{tag}-host-version-exact", host, (f["first"], f["links"]),
               f["worker"], f["worker_tsv"], "Worker", ("Simple", "Run"))

    # 4. Cross-assembly overload, arity, nested & constrained generic suite (normal, reversed, framework)
    check_pass(work, f"{tag}-probe-normal", host, (f["alpha"], f["beta"], f["links"]),
               f["probe"], f["probe_plain_tsv"], "OverloadProbe", OVERLOAD_PLAIN)
    check_pass(work, f"{tag}-probe-reversed", host, (f["links"], f["beta"], f["alpha"]),
               f["probe"], f["probe_plain_tsv"], "OverloadProbe", OVERLOAD_PLAIN)
    shared = f["shared"]
    check_pass(
        work, f"{tag}-probe-framework", host,
        (shared / "System.Runtime.dll", shared / "System.Private.CoreLib.dll",
         f["alpha"], f["beta"], f["links"]),
        f["probe"], f["probe_all_tsv"], "OverloadProbe", OVERLOAD_ALL,
    )

    # 5. Constraint violation & missing dependency refusals (with unconstrained control)
    check_pass(work, f"{tag}-control-unconstrained-class", host, (f["alpha"], f["beta"], f["links_stub"]),
               f["bad_constraints"], f["bad_class_tsv"], "BadConstraints", ("BadClassConstraint",))
    check_pass(work, f"{tag}-control-unconstrained-new", host, (f["alpha"], f["beta"], f["links_stub"]),
               f["bad_constraints"], f["bad_new_tsv"], "BadConstraints", ("BadNewConstraint",))
    check_refusal(work, f"{tag}-refuse-class-constraint", host, (f["alpha"], f["beta"], f["links"]),
                  f["bad_constraints"], f["bad_class_tsv"], 1, (3, 5))
    check_refusal(work, f"{tag}-refuse-new-constraint", host, (f["alpha"], f["beta"], f["links"]),
                  f["bad_constraints"], f["bad_new_tsv"], 1, (3, 5))
    check_refusal(work, f"{tag}-refuse-missing-beta", host, (f["alpha"], f["links"]),
                  f["probe"], f["cross_only_tsv"], 1, (5,))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--dotnet", type=Path)
    args = parser.parse_args()
    dotnet_root = args.dotnet.resolve() if args.dotnet else Path(shutil.which("dotnet")).resolve().parent
    work = args.output.resolve()
    fixtures = prepare(work, dotnet_root)
    verify_host(work, "plain", args.native.resolve(strict=True), fixtures)
    if args.audit:
        verify_host(work, "audit", args.audit.resolve(strict=True), fixtures)
    print("ALL GENERIC OVERLOAD AND ARITY ISOLATION CHECKS PASSED", flush=True)
