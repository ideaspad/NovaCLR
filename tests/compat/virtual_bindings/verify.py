"""Check shared imported MemberRefs, selected implementation keys and retained delegates."""

import argparse
from collections import Counter
import hashlib
import os
import shutil
from pathlib import Path
import subprocess
import tempfile

from sites import OPS, ORDERS, ROOT, Sites

HERE = Path(__file__).resolve().parent
SDK = "10.0.403"
FX = "10.0.14"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
LIBS = ("SlotBase", "SlotTwin")
ORDINARY = ("DirectFirst", "AddressFirst", "VirtualFirst", "DirectAddressVirtual",
            "AddressVirtualDirect", "VirtualDirectAddress")
ENTRIES = (*ORDINARY, "BaseAddress", "RebindAfterCall", "RebindAfterAddress",
           "Hidden", "RebindHidden", "TwinOnly", "Alias", "AbstractFirst", "AbstractLast",
           "KeepImported", "RebindImported", "RestoreAfterDirect", "RestoreAfterCall",
           "KeepLocal", "RebindLocal", "KeepAbstract", "RebindAbstract", "RestoreLocalAfterDirect",
           "KeepForeignTask", "RebindForeignTask", "KeepBoth", "RebindBoth",
           "NullRecovery", "WrongReceiver")
PAIRS = (("KeepImported", "RebindImported"), ("KeepImported", "RestoreAfterDirect"),
         ("KeepImported", "RestoreAfterCall"), ("KeepLocal", "RebindLocal"),
         ("KeepAbstract", "RebindAbstract"), ("KeepAbstract", "RestoreLocalAfterDirect"),
         ("KeepForeignTask", "RebindForeignTask"), ("KeepBoth", "RebindBoth"))


def require(condition, message):
    if not condition:
        raise ValueError(message)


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
        run(work, "build", "dotnet", "build", HERE / "DispatchOrder.csproj", "--nologo",
            "-m:1", "-c", "Release", "--artifacts-path", work, "-p:NuGetAudit=false")
        folder = work / "bin/DispatchOrder/release"
    client = folder / "DispatchOrder.dll"
    hashes = {hashlib.sha256((folder / f"{name}.dll").read_bytes()).hexdigest(): name
              for name in (*LIBS, "DispatchOrder")}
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
        require((owner, method) == ("DispatchOrder", entry) and len(fields) == len(INPUTS) and
                all(-(2**31) <= int(v) < 2**31 for v in fields), f"Invalid case {line}")
        rows[entry] = line
    for group in (ORDINARY, ("RebindAfterCall", "RebindAfterAddress"), ("AbstractFirst", "AbstractLast")):
        require(len({rows[key].split("\t", 2)[-1] for key in group}) == 1, f"Order changed results {group}")
    listing, errors = run(work, "sites", *command, "shape")
    require(not errors, f"Unexpected reflection error {errors}")
    sites = Sites(client.read_bytes(), listing)
    print(f"SDK {SDK}, .NET {FX}, six orders for MemberRef {sites.tokens[ROOT]:08X}", flush=True)
    return folder, hashes, rows, sites


def local_targets(work, folder, rows, sites):
    # Only positive, type-correct IL is evaluated by the reference runtime.
    for label, data in sites.local_targets():
        case = work / label
        case.mkdir()
        for name in ("SlotBase.dll", "SlotTwin.dll", "DispatchOrder.deps.json",
                     "DispatchOrder.runtimeconfig.json"):
            shutil.copyfile(folder / name, case / name)
        image = case / "DispatchOrder.dll"
        image.write_bytes(data)
        result, errors = run(case, "reference", "dotnet", "--fx-version", FX, image)
        require(not errors and result == [FX, *rows.values()], f"Unexpected local slot in {label}")
        yield label, case


def table(path):
    return [tuple(line.split("\t")) for line in path.read_text(encoding="utf-8-sig").splitlines()]


def check_trace(events, sites):
    for method, entry in zip(ORDERS, ORDINARY, strict=True):
        expected = [(site.offset, OPS[site.operation][0]) for site in sites.sites[method]
                    if site.operation != "ldvirtftn"]
        seen = []
        child = 0
        for name, label, opcode, operand, owner, _ in events:
            if owner != f"DispatchOrder::{entry}":
                continue
            if name == "Child::Score" and opcode == "28":
                child += 1
            if name == f"Local::{method}" and int(operand, 16) == sites.tokens[ROOT]:
                seen.append((int(label[3:], 16), int(opcode, 16)))
        # The priority trace logs calls, leaving ldvirtftn to the IL listing.
        require(seen == expected * len(INPUTS) and child == 2 * len(INPUTS),
                f"Wrong dispatch order or selected override {entry} {seen} {child}")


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
    for entry in ORDINARY:
        require(calls[entry, "DispatchOrder", "SlotBase", "Remote.Kernel::Score"] == 15, entry)
    for entry in ("AbstractFirst", "AbstractLast"):
        require(calls[entry, "SlotBase", "DispatchOrder", "LocalTask::Change"] == 4 and
                sum(n for (key, _, image, name), n in calls.items() if key == entry and
                    image == "SlotBase" and name == "Remote.RemoteTask::Change") == 12, entry)
    for image in LIBS:
        require(calls["Alias", "DispatchOrder", image, "Remote.Kernel::Score"] == 10,
                f"Confused equal RIDs in {image}")
    require(not any(name == "Remote.TaskBase::Change" for _, _, _, name in calls),
            "Executed an abstract method declaration")


def execute(work, folder, rows, mode, host, label, entries, loads, rejection=None, mutant=None):
    case = work / f"{mode}-{label}"
    case.mkdir()
    expected = case / "cases.tsv"
    expected.write_text("".join(rows[entry] + "\n" for entry in entries), encoding="utf-8", newline="\n")
    client = folder / "DispatchOrder.dll"
    if mutant is not None:
        client = case / "DispatchOrder.dll"
        client.write_bytes(mutant)
    command = [host]
    for dependency in loads:
        command.extend(["--load", folder / f"{dependency}.dll"])
    command.extend([client, expected, "trace.tsv"])
    if mode == "audit":
        command.append("managed.tsv")
    output, errors = run(case, "host", *command, expected=int(bool(rejection)))
    failed = rejection[0] if rejection else None
    summary = [f"PASS DispatchOrder::{name} 5" for name in entries if name != failed]
    summary.append(f"NovaCLR priority methods={len(entries)} rows={len(entries) * 5} exceptions=0")
    require(output == summary, f"Unexpected results {case} {output} {errors}")
    trace = table(case / "trace.tsv")
    require(bool(trace) == (mode != "plain"), f"Wrong trace mode {case}")
    edges = table(case / "managed.tsv") if mode == "audit" else []
    if rejection:
        entry, status, reason, where = rejection
        marks = []
        for value, result in zip(INPUTS, rows[entry].split("\t")[2:], strict=True):
            sentinel = 2147483647 if int(result) == -2147483648 else -2147483648
            marks.append(f"DispatchOrder::{entry} input={value} expected={result} actual={sentinel} status={status}")
        require(len(errors) == 10 and errors[::2] == marks and
                all(reason in line and where in line and "IL_" in line for line in errors[1::2]),
                f"Unexpected failure {case} {errors}")
        require(all(row[4] != f"DispatchOrder::{entry}" for row in trace) and
                all(row[0] != f"DispatchOrder::{entry}" for row in edges),
                f"Rejected graph reached execution {case}")
    else:
        require(not errors, f"Unexpected diagnostics {case} {errors}")
    ordinary = [row for row in trace if int(row[2], 16) < 0x10000]
    return ordinary, edges


def verify(work, hosts, cached):
    folder, hashes, rows, sites = reference(work, cached)
    locals_ = list(local_targets(work, folder, rows, sites))
    require(len(locals_) == 3, "Missing local MethodDef variation")
    if not hosts:
        return
    trace = None
    managed = None
    subset = tuple(key for key in ENTRIES if key not in
                   ("TwinOnly", "Alias", "KeepBoth", "RebindBoth", "WrongReceiver"))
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
        execute(work, folder, rows, mode, host, "base-only", subset, ("SlotBase",))
        print(mode, "both load orders and base-only passed", flush=True)
        # Use a fresh context for each pair. A prior unrelated publisher can
        # force an expanded plan and mask a missing table on an existing target.
        for pair in PAIRS:
            execute(work, folder, rows, mode, host, pair[1], pair, LIBS)
        for label, case in locals_:
            execute(work, case, rows, mode, host, label, ("VirtualFirst",), LIBS)
        count = 0
        for method, entry, operation, change, data in sites.variants():
            reason = "direct call to imported abstract method" if isinstance(change, str) else "operand type mismatch"
            declaring = "Local" if method in ORDERS else "DispatchOrder"
            issue = (entry, 3, reason, f"[DispatchOrder.dll!{declaring}.{method}]")
            label = f"bad-{count}-{method}-{operation}"
            execute(work, folder, rows, mode, host, label, ("KeepImported", entry, "RestoreAfterDirect"),
                    LIBS, issue, data)
            count += 1
        require(count == 7, "Missing rejection case")
        for entry, other, only in (("AddressFirst", "TwinOnly", "SlotTwin"),
                                   ("Alias", "DirectFirst", "SlotBase")):
            issue = (entry, 5, "unsupported", f"[DispatchOrder.dll!DispatchOrder.{entry}]")
            execute(work, folder, rows, mode, host, "only-" + only, (entry, other), (only,), issue)
        passed = (2 * len(ENTRIES) + len(subset) + 2 * len(PAIRS) +
                  len(locals_) + 2 * count + 2) * len(INPUTS)
        print(f"{mode} {passed} comparisons, {(count + 2) * len(INPUTS)} rejections including recovery",
              flush=True)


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
        with tempfile.TemporaryDirectory(prefix="virtual-bindings-") as scratch:
            verify(Path(scratch), hosts, cached)


if __name__ == "__main__":
    main()
