"""Differential tests of imported generic virtual slots and retained listeners."""

import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

from cases import Listing, require

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
FX = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
LIBS = ("RouterLib", "RouterTwin")
ENTRIES = (
    "Ordinary", "Generic", "Override", "Interface", "Distinct", "Mixed", "Narrow", "Named", "Multiple",
    "Hidden", "Reenter", "Direct", "DirectAddress", "ClassDelegate", "InterfaceDelegate", "Equal", "Different",
    "ReturnArgument", "Alias", "TwinOnly", "WrongImage", "Save", "Restore", "SaveInterface", "RestoreInterface",
    "Recover", "SameArity", "DifferentSlot", "Abstract", "AddressFirst", "CallFirst", "InterfaceFirst",
    "SaveTwin", "RestoreTwin",
)
PAIRS = (("Save", "Restore"), ("SaveInterface", "RestoreInterface"), ("SaveTwin", "RestoreTwin"))


def run(work, label, *command, expected=0, tier=0):
    ignore = {"platform", "lib", "dotnet_tieredcompilation", "complus_tieredcompilation"}
    env = {k: v for k, v in os.environ.items() if k.casefold() not in ignore}
    env.update(DOTNET_CLI_UI_LANGUAGE="en", DOTNET_TieredCompilation=str(tier))
    proc = subprocess.run(command, cwd=work, capture_output=True, env=env, timeout=300,
                          encoding="utf-8", errors="replace")
    for suffix, text in (("out", proc.stdout), ("err", proc.stderr)):
        (work / f"{label}.{suffix}").write_text(text, encoding="utf-8")
    if proc.returncode != expected:
        raise RuntimeError(f"{label} exit {proc.returncode}\n{proc.stdout}\n{proc.stderr}")
    return proc.stdout.splitlines(), proc.stderr.splitlines()


def reference(work, folder):
    sdk, _ = run(work, "sdk", "dotnet", "--version")
    require(sdk == [SDK], f"Expected SDK {SDK}, got {sdk}")
    if folder is None:
        run(work, "build", "dotnet", "build", HERE / "RouterApp.csproj", "--nologo",
            "-m:1", "-c", "Release", "--artifacts-path", work, "-p:NuGetAudit=false")
        folder = work / "bin/RouterApp/release"
    client = folder / "RouterApp.dll"
    hashes = {hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest(): name
              for name in (*LIBS, "RouterApp")}
    require(len(hashes) == 3, "Duplicate images")
    for digest, name in hashes.items():
        print(name, digest, flush=True)
    command = ("dotnet", "--fx-version", FX, client)
    values = None
    for tier in (0, 1):
        lines, errors = run(work, f"reference-{tier}", *command, tier=tier)
        require(not errors and lines[0] == FX, f"Unexpected .NET result {lines} {errors}")
        require(values is None or values == lines[1:], "Tier-dependent results")
        values = lines[1:]
    rows = {}
    for entry, line in zip(ENTRIES, values, strict=True):
        owner, method, *fields = line.split("\t")
        require((owner, method) == ("RouterApp", entry) and len(fields) == len(INPUTS) and
                all(-(2**31) <= int(v) < 2**31 for v in fields), f"Invalid case {line}")
        rows[entry] = line
    listing, errors = run(work, "sites", *command, "shape")
    require(not errors and listing[0] == FX, f"Unexpected reflection error {errors}")
    sites = Listing(listing[1:], ENTRIES)
    print(f"SDK {SDK}, .NET {FX}, {len(sites.identities)} verified member identities", flush=True)
    return folder, hashes, rows, sites


def table(path):
    return [tuple(line.split("\t")) for line in path.read_text(encoding="utf-8-sig").splitlines()]


def check_trace(events, sites):
    for entry in ENTRIES:
        if entry in ("WrongImage", "Recover"):
            continue
        source = f"RouterApp::{entry}"
        expected = [(site.offset, site.token) for site in sites.sites.get("RouterApp." + entry, ())
                    if site.op == "callvirt"]
        seen = [(int(label[3:], 16), int(operand, 16))
                for name, label, opcode, operand, owner, _ in events
                if owner == name == source and opcode == "6F" and int(operand, 16) in sites.identities]
        require(seen == expected * len(INPUTS), f"wrong member call order {entry} {seen}")


def check_edges(events, hashes, sites):
    stack = []
    calls = Counter()
    selected = []
    for row in events:
        owner, source, _, _, _, target, token, name, action = row
        origin, image = hashes[source], hashes[target]
        method = int(token, 16)
        require(method >> 24 == 6, f"expected original MethodDef {row}")
        if action == "enter":
            stack.append(row[:-1])
            entry = owner.split("::")[1]
            calls[entry, origin, image, name] += 1
            if entry == "SameArity" and name == "Transit.Revised::Apply":
                selected.append(method)
            if image != "RouterApp" and method in sites.params:
                _, _, declaring, expected = sites.params[method]
                require(name == f"Transit.{declaring}::{expected}", f"mismatched method identity {row}")
        else:
            require(action == "return" and stack and stack.pop() == row[:-1], f"unbalanced call {row}")
    require(not stack, "missing return to caller")

    def check(entry, name, count=1, origin="RouterApp", target="RouterLib"):
        actual = calls[entry, origin, target, name]
        require(actual == count * len(INPUTS), f"wrong target {entry} {origin} {target} {name} {actual}")

    for entry in ("Alias", "SaveTwin", "RestoreTwin"):
        for image in LIBS:
            check(entry, "Transit.Revised::Route", target=image)
    check("Reenter", "Local::Step", 2, "RouterLib", "RouterApp")
    check("DirectAddress", "Transit.Worker::Route", 3)
    check("Hidden", "Transit.Worker::Route", 2)
    check("Hidden", "Transit.Alternate::Route")
    check("Abstract", "Transit.Concrete::Compute", 3)
    check("DifferentSlot", "Transit.Revised::Apply", 2)
    check("Narrow", "Transit.TextWorker::Join")
    check("RestoreInterface", "Transit.Worker::Route", 2)
    check("Restore", "Transit.Revised::Stamp", 2)
    require(not any(name.startswith(("Transit.IRoute", "Transit.Template::Compute"))
                    for _, _, _, name in calls), "executed abstract declaration")
    # The verified source order is Apply<U>(int), interface Apply<U>(U),
    # Apply<U>(U), Apply<U>(int). Check original MethodDefs, not display names.
    require(len(selected) == 4 * len(INPUTS) and selected[0] != selected[1] and
            selected == [selected[0], selected[1], selected[1], selected[0]] * len(INPUTS),
            f"conflated overloads {selected}")


def execute(work, folder, rows, mode, host, label, entries, loads, rejection=None, mutant=None):
    case = work / f"{mode}-{label}"
    case.mkdir()
    expected = case / "cases.tsv"
    expected.write_text("".join(rows[entry] + "\n" for entry in entries), encoding="utf-8", newline="\n")

    def image(name):
        if mutant is None or mutant[0] != name:
            return folder / f"{name}.dll"
        target = case / f"{name}.dll"
        target.write_bytes(mutant[1])
        return target

    client = image("RouterApp")
    command = [host]
    for dependency in loads:
        command.extend(["--load", image(dependency)])
    command.extend([client, expected, "trace.tsv"])
    if mode == "audit":
        command.append("managed.tsv")
    output, errors = run(case, "host", *command, expected=int(bool(rejection)))
    failed = rejection[0] if rejection else None
    summary = [f"PASS RouterApp::{name} 5" for name in entries if name != failed]
    summary.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * 5} exceptions=0")
    require(output == summary, f"Unexpected results {case} {output} {errors}")
    trace = table(case / "trace.tsv")
    require(bool(trace) == (mode != "plain"), f"Wrong trace mode {case}")
    edges = table(case / "managed.tsv") if mode == "audit" else []
    if rejection:
        entry, status, reason = rejection
        where = f"[RouterApp.dll!RouterApp.{entry}]"
        marks = []
        for value, result in zip(INPUTS, rows[entry].split("\t")[2:], strict=True):
            sentinel = 2147483647 if int(result) == -2147483648 else -2147483648
            marks.append(f"RouterApp::{entry} input={value} expected={result} actual={sentinel} status={status}")
        require(len(errors) == 10 and errors[::2] == marks and
                all(reason in line and where in line and "IL_" in line for line in errors[1::2]),
                f"Unexpected failure {case} {errors}")
        require(all(row[4] != f"RouterApp::{entry}" for row in trace) and
                all(row[0] != f"RouterApp::{entry}" for row in edges),
                f"Rejected graph reached execution {case}")
    else:
        require(not errors, f"Unexpected diagnostics {case} {errors}")
    ordinary = [row for row in trace if int(row[2], 16) < 0x10000]
    return ordinary, edges


def verify(work, hosts, cached, plan):
    folder, hashes, rows, sites = reference(work, cached)
    if plan:
        data = work / "entries.tsv"
        data.write_text("".join(row + "\n" for row in rows.values()), encoding="utf-8", newline="\n")
        lines, errors = run(work, "plans", plan, folder / "RouterApp.dll", folder / "RouterLib.dll",
                            folder / "RouterTwin.dll", data)
        require(not errors and len(lines) == 2 and lines[0].startswith(f"rows {len(rows)} "),
                f"invalid plan checks {lines} {errors}")
        print(*lines, sep="\n", flush=True)
    mutations = []
    for name, generate in (("RouterApp", sites.bad_sites), ("RouterLib", sites.bad_metadata)):
        image = (folder / f"{name}.dll").read_bytes()
        for label, entry, data, status, reason in generate(image):
            mutations.append((label, (entry, status, reason), (name, data)))
    require(len(mutations) == 19, "Missing mutation")
    trace = None
    managed = None
    external = {"Alias", "WrongImage", "TwinOnly", "SaveTwin", "RestoreTwin"}
    subset = tuple(key for key in ENTRIES if key not in external)
    for mode, host in hosts.items():
        for label, loads in (("direct", LIBS), ("reverse", LIBS[::-1])):
            events, edges = execute(work, folder, rows, mode, host, label, ENTRIES, loads)
            if mode != "plain":
                check_trace(events, sites)
                require(trace is None or trace == events, "Trace differs between hosts or loading orders")
                trace = events
            if mode == "audit":
                check_edges(edges, hashes, sites)
                require(managed is None or edges == managed, "Audit transfers depend on loading order")
                managed = edges
        execute(work, folder, rows, mode, host, "base-only", subset, ("RouterLib",))
        execute(work, folder, rows, mode, host, "twin-only", ("TwinOnly",), ("RouterTwin",))
        print(mode, "both load orders and independent libraries passed", flush=True)
        for pair in PAIRS:
            execute(work, folder, rows, mode, host, pair[1], pair, LIBS)
        count = 0
        for label, issue, mutation in mutations:
            execute(work, folder, rows, mode, host, "bad-" + label, (issue[0], "TwinOnly"), LIBS, issue, mutation)
            count += 1
        for missing, entry, recovery, reason in (
                ("RouterTwin", "Alias", "Generic", "unsupported method, sections or locals"),
                ("RouterLib", "Generic", "TwinOnly", "unsupported IL opcode")):
            loads = tuple(library for library in LIBS if library != missing)
            execute(work, folder, rows, mode, host, "no-" + missing, (entry, recovery), loads,
                    (entry, 5, reason))
            count += 1
        passed = (2 * len(ENTRIES) + len(subset) + 1 + 2 * len(PAIRS) + count) * len(INPUTS)
        print(f"{mode} {passed} comparisons including {count * len(INPUTS)} recoveries, "
              f"{count * len(INPUTS)} rejections", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--plan", type=Path, help="generic_virtual_plan")
    parser.add_argument("--plain", type=Path, help="priority_plain")
    parser.add_argument("--native", type=Path, help="compat_priority")
    parser.add_argument("--audit", type=Path, help="bcl_audit_host")
    parser.add_argument("--cached", type=Path, help="reuse an existing managed Release output directory")
    parser.add_argument("--output", type=Path, help="keep results in a fresh directory")
    inputs = parser.parse_args()
    hosts = {mode: host.resolve(strict=True) for mode, host in
             (("plain", inputs.plain), ("trace", inputs.native), ("audit", inputs.audit)) if host}
    plan = inputs.plan.resolve(strict=True) if inputs.plan else None
    if bool(hosts or plan) == inputs.reference_only:
        parser.error("supply a NovaCLR host, --plan or --reference-only")
    cached = inputs.cached.resolve(strict=True) if inputs.cached else None
    if inputs.output:
        directory = inputs.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, hosts, cached, plan)
    else:
        with tempfile.TemporaryDirectory(prefix="generic-virtual-images-") as scratch:
            verify(Path(scratch), hosts, cached, plan)


if __name__ == "__main__":
    main()
