"""Differential tests of closed imported interfaces, variance and retained dispatch."""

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
LIBS = ("VarianceLib", "VarianceBridge", "VarianceTwin")
ENTRIES = (
    "Exact", "Widen", "Narrow", "Both", "PreferExact", "LocalBody", "AcrossFrame", "Reenter",
    "Override", "NewSlot", "Third", "ThirdCallback", "TwoClosures", "ExplicitClosures", "ExplicitDelegate",
    "WrongOutput", "WrongInput", "WrongClassArgument", "WrongClassDirection", "ClassInput", "ClassOutput",
    "ClassArgument", "Number", "Invariant", "WrongWay", "Alias", "WrongImage", "Prime", "ReadPrime", "TwinOnly",
    "Save", "Restore", "SaveThird", "RestoreThird", "SaveExplicit", "RestoreExplicit", "SaveOverride",
    "RestoreOverride", "UnnamedResult", "VariantOrder", "ExactLater", "NullRecovery",
)
PAIRS = (("Prime", "ReadPrime"), ("Save", "Restore"), ("SaveExplicit", "RestoreExplicit"),
         ("SaveThird", "RestoreThird"), ("SaveOverride", "RestoreOverride"))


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
        run(work, "build", "dotnet", "build", HERE / "VarianceApp.csproj", "--nologo",
            "-m:1", "-c", "Release", "--artifacts-path", work, "-p:NuGetAudit=false")
        folder = work / "bin/VarianceApp/release"
    client = folder / "VarianceApp.dll"
    hashes = {hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest(): name
              for name in (*LIBS, "VarianceApp")}
    require(len(hashes) == 4, "Duplicate images")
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
        require((owner, method) == ("VarianceApp", entry) and len(fields) == len(INPUTS) and
                all(-(2**31) <= int(v) < 2**31 for v in fields), f"Invalid case {line}")
        rows[entry] = line
    listing, errors = run(work, "sites", *command, "shape")
    require(not errors and listing[0] == FX, f"Unexpected reflection error {errors}")
    sites = Listing(listing[1:], ENTRIES)
    print(f"SDK {SDK}, .NET {FX}, {len(sites.identities)} closed interface MemberRefs", flush=True)
    return folder, hashes, rows, sites


def table(path):
    return [tuple(line.split("\t")) for line in path.read_text(encoding="utf-8-sig").splitlines()]


def check_trace(events, sites):
    skip = {"WrongOutput", "WrongInput", "WrongImage", "NullRecovery"}
    for entry, sites_for_entry in sites.sites.items():
        # Exceptions can skip instructions. The trace does not log ldvirtftn.
        if entry in skip:
            continue
        expected = [(site.offset, site.member) for site in sites_for_entry if site.op == "callvirt"]
        seen = [(int(label[3:], 16), int(operand, 16))
                for name, label, opcode, operand, owner, _ in events
                if owner == name == f"VarianceApp::{entry}" and opcode == "6F"
                and int(operand, 16) in sites.identities]
        require(seen == expected * len(INPUTS), f"Wrong interface call order {entry} {seen}")


def check_edges(events, hashes):
    stack = []
    calls = Counter()
    for row in events:
        owner, source, _, _, _, target, token, name, action = row
        origin = hashes[source]
        image = hashes[target]
        require(int(token, 16) >> 24 == 6, f"Unprojected MethodDef expected {row}")
        if action == "enter":
            stack.append(row[:-1])
            calls[owner.split("::")[1], origin, image, name] += 1
        else:
            require(action == "return" and stack and stack.pop() == row[:-1], f"Unbalanced transfer {row}")
    require(not stack, "Missing return to calling image")
    app, base, bridge = "VarianceApp", "VarianceLib", "VarianceBridge"

    def check(entry, origin, target, name, count=1):
        actual = calls[entry, origin, target, name]
        require(actual == count * len(INPUTS), f"Wrong target {entry} {origin} {target} {name}: {actual}")

    for image in (base, "VarianceTwin"):
        check("Alias", app, image, "Wire.TextSource::Sample")
    check("ClassOutput", app, base, "Wire.AnimalEcho::Convert")
    check("UnnamedResult", app, base, "Wire.ProjectedSource::Read")
    check("VariantOrder", app, base, "Wire.FirstGeneral::Submit")
    check("VariantOrder", app, base, "Wire.FirstParent::Submit")
    check("ExactLater", app, base, "Wire.FirstGeneral::Submit")
    check("ClassInput", app, base, "Wire.AnimalSink::Submit")
    check("Reenter", base, app, "LocalStep::Step")
    for entry, count in (("ThirdCallback", 2), ("RestoreThird", 1)):
        check(entry, app, bridge, "Bridge.Peer::Sample", count)
        check(entry, bridge, app, "LocalPeer::Step", count)
    for kind in ("String", "Object"):
        prefix = f"Wire.ExplicitSource::Wire.ISource<System.{kind}>."
        check("ExplicitClosures", app, base, prefix + "Read")
        check("ExplicitClosures", app, base, prefix + "Sample")
        check("ExplicitDelegate", app, base, prefix + "Sample")
    check("RestoreExplicit", app, base, "Wire.ExplicitSource::Wire.ISource<System.Object>.Sample")
    require(not any(name.startswith("Wire.I") for _, _, _, name in calls), "Executed a declaration")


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

    client = image("VarianceApp")
    command = [host]
    for dependency in loads:
        command.extend(["--load", image(dependency)])
    command.extend([client, expected, "trace.tsv"])
    if mode == "audit":
        command.append("managed.tsv")
    output, errors = run(case, "host", *command, expected=int(bool(rejection)))
    failed = rejection[0] if rejection else None
    summary = [f"PASS VarianceApp::{name} 5" for name in entries if name != failed]
    summary.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * 5} exceptions=0")
    require(output == summary, f"Unexpected results {case} {output} {errors}")
    trace = table(case / "trace.tsv")
    require(bool(trace) == (mode != "plain"), f"Wrong trace mode {case}")
    edges = table(case / "managed.tsv") if mode == "audit" else []
    if rejection:
        entry, status, reason = rejection
        where = f"[VarianceApp.dll!VarianceApp.{entry}]"
        marks = []
        for value, result in zip(INPUTS, rows[entry].split("\t")[2:], strict=True):
            sentinel = 2147483647 if int(result) == -2147483648 else -2147483648
            marks.append(f"VarianceApp::{entry} input={value} expected={result} actual={sentinel} status={status}")
        require(len(errors) == 10 and errors[::2] == marks and
                all(reason in line and where in line and "IL_" in line for line in errors[1::2]),
                f"Unexpected failure {case} {errors}")
        require(all(row[4] != f"VarianceApp::{entry}" for row in trace) and
                all(row[0] != f"VarianceApp::{entry}" for row in edges),
                f"Rejected graph reached execution {case}")
    else:
        require(not errors, f"Unexpected diagnostics {case} {errors}")
    ordinary = [row for row in trace if int(row[2], 16) < 0x10000]
    return ordinary, edges


def verify(work, hosts, cached):
    folder, hashes, rows, sites = reference(work, cached)
    mutations = []
    for name, generate in (("VarianceApp", sites.bad_sites), ("VarianceLib", sites.bad_metadata)):
        image = (folder / f"{name}.dll").read_bytes()
        for label, entry, data, status, reason in generate(image):
            mutations.append((label, (entry, status, reason), (name, data)))
    require(len(mutations) == 9, "Missing mutation")
    trace = None
    managed = None
    external = {"Third", "ThirdCallback", "SaveThird", "RestoreThird", "WrongClassArgument",
                "Alias", "WrongImage", "TwinOnly"}
    subset = tuple(key for key in ENTRIES if key not in external)
    for mode, host in hosts.items():
        for label, loads in (("direct", LIBS), ("reverse", LIBS[::-1])):
            events, edges = execute(work, folder, rows, mode, host, label, ENTRIES, loads)
            if mode != "plain":
                check_trace(events, sites)
                require(trace is None or trace == events, "Trace differs between hosts or loading orders")
                trace = events
            if mode == "audit":
                check_edges(edges, hashes)
                require(managed is None or edges == managed, "Audit transfers depend on loading order")
                managed = edges
        execute(work, folder, rows, mode, host, "base-only", subset, ("VarianceLib",))
        execute(work, folder, rows, mode, host, "twin-only", ("TwinOnly",), ("VarianceTwin",))
        print(mode, "both load orders and independent libraries passed", flush=True)
        for pair in PAIRS:
            execute(work, folder, rows, mode, host, pair[1], pair, LIBS)
        count = 0
        for label, issue, mutation in mutations:
            execute(work, folder, rows, mode, host, "bad-" + label, (issue[0], "Number"), LIBS, issue, mutation)
            count += 1
        for missing, entry, recovery in (("VarianceTwin", "Alias", "Number"),
                                         ("VarianceBridge", "ThirdCallback", "Number"),
                                         ("VarianceLib", "Widen", "TwinOnly")):
            loads = tuple(library for library in LIBS if library != missing)
            reason = "unbound external method" if missing == "VarianceLib" else "unsupported method"
            execute(work, folder, rows, mode, host, "no-" + missing, (entry, recovery), loads,
                    (entry, 5, reason))
            count += 1
        passed = (2 * len(ENTRIES) + len(subset) + 1 + 2 * len(PAIRS) + count) * len(INPUTS)
        print(f"{mode} {passed} comparisons including {count * len(INPUTS)} recoveries, "
              f"{count * len(INPUTS)} rejections", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference-only", action="store_true")
    parser.add_argument("--plain", type=Path, help="priority_plain")
    parser.add_argument("--native", type=Path, help="compat_priority")
    parser.add_argument("--audit", type=Path, help="bcl_audit_host")
    parser.add_argument("--cached", type=Path, help="reuse an existing managed Release output directory")
    parser.add_argument("--output", type=Path, help="keep results in a fresh directory")
    inputs = parser.parse_args()
    hosts = {mode: host.resolve(strict=True) for mode, host in
             (("plain", inputs.plain), ("trace", inputs.native), ("audit", inputs.audit)) if host}
    if bool(hosts) == inputs.reference_only:
        parser.error("supply a NovaCLR host or --reference-only")
    cached = inputs.cached.resolve(strict=True) if inputs.cached else None
    if inputs.output:
        directory = inputs.output.resolve()
        directory.mkdir(parents=True)
        verify(directory, hosts, cached)
    else:
        with tempfile.TemporaryDirectory(prefix="variance-images-") as scratch:
            verify(Path(scratch), hosts, cached)


if __name__ == "__main__":
    main()
