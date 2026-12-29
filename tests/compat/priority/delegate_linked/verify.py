"""Verify imported delegate targets and cross-image callbacks on the priority hosts."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = ("Direct", "Static", "Save", "Load", "Reference", "Identity", "Instance",
           "Virtual", "Rebind", "WrongReceiver", "NullReceiver", "Recover", "Metadata",
           "Mixed", "Keep", "Recall", "Pair", "ClassStatic", "Twice", "Forward",
           "RelayRecovery", "Notify", "Receive", "Diagnostic")
IMAGES = ("Client", "East", "West")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(work, log, *args, exit_code=0):
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_CLI_TELEMETRY_OPTOUT"] = "1"
    result = subprocess.run(args, cwd=work, capture_output=True, env=env, timeout=300,
                            encoding="utf-8", errors="replace")
    text = result.stdout + result.stderr
    (work / log).write_text(text, encoding="utf-8")
    if result.returncode != exit_code:
        raise RuntimeError(f"{args} exited {result.returncode}, expected {exit_code}\n{text}")
    return text


def rows(path):
    return (line.split("\t") for line in path.read_text(encoding="utf-8-sig").splitlines())


def build(work):
    version = run(work, "sdk.log", "dotnet", "--version").strip()
    require(version.startswith("10."), f"Expected .NET 10 SDK, got {version}")
    run(work, "build.log", "dotnet", "build", HERE / "Oracle.csproj", "-m:1", "--nologo",
        "-c", "Release", "-p:NuGetAudit=false", "--artifacts-path", work / "build")
    output = work / "build" / "bin" / "Oracle" / "release"
    for name in IMAGES:
        shutil.copyfile(output / f"{name}.dll", work / f"{name}.dll")
    evidence = {}
    for repeat in range(2):
        runtime = run(work, f"reference-{repeat}.log", "dotnet", "--fx-version", "10.0.14",
                      output / "Oracle.dll").strip()
        require(runtime == "10.0.14", f"Unexpected reference runtime {runtime}")
        for file in ("cases.tsv", "definitions.tsv", "calls.tsv"):
            data = (work / file).read_bytes()
            require(data and evidence.setdefault(file, data) == data, f"Inconsistent reference {file}")
    return version


class Fixture:
    def __init__(self, work):
        self.work = work
        self.cases = {}
        for client, name, *values in rows(work / "cases.tsv"):
            require(client == "Client" and len(values) == 5 and name not in self.cases, f"Invalid case {name}")
            self.cases[name] = "\t".join([client, name, *values])
        require(tuple(self.cases) == METHODS, f"Unexpected entry order {tuple(self.cases)}")
        self.images = {}
        for name in IMAGES:
            digest = sha256((work / f"{name}.dll").read_bytes()).hexdigest()
            require(digest not in self.images, f"Duplicate input image {name}")
            self.images[digest] = name
        self.names = {}
        self.tokens = {}
        self.bodies = {}
        self.il = {}
        self.imported = defaultdict(set)
        self.locals = {}
        for image, token, name, code, locals_ in rows(work / "definitions.tsv"):
            self.names[image, token] = name
            self.tokens[image, name] = token
            self.il[image, token] = bytes.fromhex(code)
            if image == "Client":
                self.bodies[name] = self.il[image, token]
                self.locals[name] = locals_.split(",")
            else:
                self.imported[name, token].add(self.il[image, token])
        self.calls = {}
        for image, caller, il, operand, *target in rows(work / "calls.tsv"):
            self.calls[image, caller, il, operand] = target
        for name in ("Compute", "Step", "Push", "Project", "Compare"):
            method = "Shared.Emitter::" + name
            require(self.tokens["East", method] == self.tokens["West", method],
                    f"Test needs matching token rows in two images for {method}")

    def call(self, entry, op, image, name):
        caller = self.tokens["Client", "Client::" + entry]
        found = [(int(il[3:], 16), int(operand, 16))
                 for (source, token, il, operand), target in self.calls.items()
                 if source == "Client" and token == caller and target[:2] == [op, image]
                 and target[3] == name]
        require(len(found) == 1, f"Expected one {entry} -> {image}!{name}, got {found}")
        return found[0]

    def variant(self, label, entry, offset, old, new):
        code = self.bodies["Client::" + entry]
        image = (self.work / "Client.dll").read_bytes()
        require(image.count(code) == 1, f"Cannot uniquely identify {entry}")
        start = image.index(code) + offset
        require(len(old) == len(new) and old != new and image[start:start + len(old)] == old,
                f"Unexpected IL in {entry} at {offset}")
        target = self.work / f"{label}.dll"
        target.write_bytes(image[:start] + new + image[start + len(old):])
        return target

    def substituted(self, label, entry, before, source, after):
        offset, old = self.call(entry, *before)
        _, new = self.call(source, *after)
        prefix = 2 if before[0] in ("ldftn", "ldvirtftn") else 1
        return self.variant(label, entry, offset + prefix, old.to_bytes(4, "little"),
                            new.to_bytes(4, "little"))

    def variants(self):
        wrong = self.substituted("OtherLibrary", "Instance", ("ldftn", "East", "Emitter::Step"),
                                 "Instance", ("ldftn", "West", "Emitter::Step"))
        yield wrong, "Instance", "invalid delegate receiver", 3
        signature = self.substituted("WrongArity", "Static", ("ldftn", "East", "Emitter::Compute"),
                                     "Identity", ("ldftn", "West", "Emitter::Compare"))
        yield signature, "Static", "delegate target signature mismatch", 3
        callback = self.substituted("OtherCallback", "Twice", ("call", "East", "Relay::Twice"),
                                    "Notify", ("call", "East", "Relay::Notify"))
        yield callback, "Twice", "operand type mismatch", 3
        offset, _ = self.call("Pair", "ldvirtftn", "East", "Emitter::Push")
        require(self.locals["Client::Pair"][:2] == ["Emitter", "Emitter"], "Pair receiver locals changed")
        pair = self.variant("OtherObject", "Pair", offset - 1, b"\x25", b"\x07")
        yield pair, "Pair", "mismatched virtual delegate receiver", 3
        yield self.work / "Client.dll", "Static", "unbound external method", 5


def run_host(fixture, executable, mode, reverse, image, case_file, tag, invalid=False):
    work = fixture.work
    loads = ["West", "East"] if reverse else ["East", "West"]
    if tag == "missing-west":
        loads = ["East"]
    trace = work / f"{tag}-{mode}-trace.tsv"
    managed = work / f"{tag}-{mode}-managed.tsv"
    args = [executable]
    for dependency in loads:
        args.extend(["--load", dependency + ".dll"])
    args.extend([image.name, case_file.name, trace.name])
    if mode == "audit":
        args.append(managed.name)
    log = run(work, f"{tag}-{mode}.log", *args, exit_code=int(invalid))
    require("sentinel overwritten" not in log, f"Output corruption in {tag} {mode}")
    return log, trace, managed


def check_imported_trace(fixture, events):
    # The ordinary six-column trace has no image id. Check each imported
    # operation against the original IL, then use the audit edges for identity.
    invokes = Counter()
    for name, label, opcode, operand, entry, token in events:
        if not name.startswith("Shared."):
            continue
        offset = int(label[3:], 16)
        op = int(opcode, 16)
        require(op in (0x28, 0x6f, 0x7b, 0x7d), f"Unexpected imported opcode {opcode}")
        ins = bytes([op]) + int(operand, 16).to_bytes(4, "little")
        require(any(body[offset:offset + len(ins)] == ins for body in fixture.imported[name, token]),
                f"Imported trace disagrees with original IL in {entry} -> {name} {label}")
        if op == 0x6f:
            invokes[name] += 1
    require(invokes == {"Shared.Relay::Twice": 35, "Shared.Relay::Forward": 10,
                        "Shared.Relay::Notify": 10, "Shared.Emitter::Receive": 10},
            f"Missing or unexpected imported Invoke sites {invokes}")


def check_positive(fixture, executable, mode, reverse):
    work = fixture.work
    tag = "west-first" if reverse else "east-first"
    log, trace, managed = run_host(fixture, executable, mode, reverse, work / "Client.dll",
                                   work / "cases.tsv", tag)
    expected = [f"PASS Client::{name} 5" for name in METHODS]
    expected.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS) * 5} exceptions=0")
    require(log.splitlines() == expected, f"Incomplete {tag} {mode}\n{log}")
    events = list(rows(trace))
    require(bool(events) == (mode != "plain"), f"Unexpected trace state in {tag} {mode}")
    if mode == "audit":
        check_audit(fixture, managed)
        ordinary = []
        for row in events:
            op = int(row[2], 16)
            if op < 0x10000:
                ordinary.append(row)
            elif op < 0x20000:
                require(ordinary and ordinary[-1][:2] == row[:2] and ordinary[-1][4:] == row[4:],
                        f"Unmatched builtin audit marker {row}")
            else:
                require(op == 0x20000 and row[0] == "Shared.Emitter::Compute",
                        f"Unexpected linked scalar marker {row}")
        events = ordinary
    if mode != "plain":
        check_imported_trace(fixture, events)
    return events


def check_negative(fixture, executable, mode, image, entry, reason, expected_status):
    # A second entry runs in the same context after the five rejected calls.
    work = fixture.work
    tag = "missing-west" if expected_status == 5 else image.stem
    case_file = work / f"{tag}.tsv"
    recovery = "Reference"
    case_file.write_text(fixture.cases[entry] + "\n" + fixture.cases[recovery] + "\n", encoding="utf-8")
    log, trace, managed = run_host(fixture, executable, mode, False, image, case_file, tag, True)
    failures = re.findall(rf"^Client::{entry} input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)$",
                          log, re.MULTILINE)
    require(tuple(int(row[0]) for row in failures) == INPUTS and log.count(reason) == 5 and
            f"PASS Client::{recovery} 5" in log and "methods=2 rows=10 exceptions=0" in log,
            f"Unexpected rejection in {image.name} {mode}\n{log}")
    for _, expected, actual, status in failures:
        sentinel = 2147483647 if int(expected) == -2147483648 else -2147483648
        require(int(status) == expected_status and int(actual) == sentinel,
                f"Incorrect status or sentinel in {image.name}")
    events = [row for row in rows(trace) if row[4] == f"Client::{entry}"]
    if entry != "Pair":
        require(not events, f"Rejected IL executed in {image.name}")
    if mode == "audit":
        edges = [row for row in rows(managed) if row[0] == f"Client::{entry}"]
        if entry == "Pair":
            require([row[8] for row in edges] == ["enter", "return"] * 10 and
                    all(row[7] == "Shared.Emitter::.ctor" and fixture.images[row[5]] == "East" for row in edges),
                    f"Wrong receiver construction or rejected callback ran in {image.name}")
        else:
            require(not edges, f"Rejected callback ran in {image.name}")


def check_audit(fixture, path):
    sys.path.insert(0, str(HERE.parents[3] / "tools/compat/bcl_audit"))
    from linked_events import parse_events

    records = list(rows(path))
    list(parse_events(records))
    stack = []
    calls = defaultdict(list)
    thrown = Counter()
    unwind = Counter()
    scalar = Counter()
    for row in records:
        require(len(row) in (8, 9), f"Invalid audit record {row}")
        entry, source, caller, il, operand, target, callee, name = row[:8]
        src, dst = fixture.images[source], fixture.images[target]
        require(fixture.names.get((dst, callee)) == name, f"Wrong definition image {row}")
        if len(row) == 9 and row[8] == "throw":
            code = fixture.il[src, caller]
            offset = int(il[3:], 16)
            if name == "Shared.Relay::Twice":
                # A null delegate faults at the first Invoke. A throwing
                # delegate instead owns its fault in the other assembly.
                invokes = [int(site[3:], 16) for (image, token, site, _), target_info in fixture.calls.items()
                           if (image, token) == (src, caller) and target_info[0] == "callvirt"]
                require(len(invokes) == 2 and offset == min(invokes) and code[offset] == 0x6F,
                        f"Wrong null callback site {row}")
            else:
                require(name == "Shared.Emitter::Divide" and code[offset:] == b"\x5b\x2a",
                        f"Wrong division site {row}")
            thrown[entry, src, name] += 1
            continue
        site = (src, caller, il, operand)
        require(site in fixture.calls, f"Wrong caller image or original IL site {row}")
        op, library, definition, _ = fixture.calls[site]
        if op in ("newobj", "call", "callvirt") and library in IMAGES:
            require((dst, callee) == (library, definition), f"Wrong direct transfer {row}")
        if len(row) == 8:
            # The pre-existing managed scalar path reports successful returns only.
            require(entry in ("Client::Direct", "Client::Mixed") and name == "Shared.Emitter::Compute",
                    f"Unexpected scalar transfer {row}")
            scalar[entry, dst] += 1
            continue
        event = row[-1]
        key = row[:-1]
        if event == "enter":
            stack.append(key)
            calls[entry].append((src, dst, name))
        else:
            require(event in ("return", "unwind") and stack and stack.pop() == key,
                    f"Unbalanced imported callback {row}")
            if event == "unwind":
                unwind[entry, dst, name] += 1
    require(not stack, f"Missing callback exit {stack}")
    require(thrown == {("Client::Recover", "East", "Shared.Emitter::Divide"): 5,
                       ("Client::RelayRecovery", "East", "Shared.Relay::Twice"): 5,
                       ("Client::RelayRecovery", "West", "Shared.Emitter::Divide"): 5},
            f"Unexpected imported exception sites {thrown}")
    require(scalar == {("Client::Direct", "East"): 5, ("Client::Direct", "West"): 5,
                       ("Client::Mixed", "East"): 5}, f"Missing direct scalar calls {scalar}")
    require(unwind == {("Client::Recover", "East", "Shared.Emitter::Divide"): 5,
                       ("Client::RelayRecovery", "East", "Shared.Relay::Twice"): 10,
                       ("Client::RelayRecovery", "West", "Shared.Emitter::Divide"): 5},
            f"Unexpected exception propagation {unwind}")
    for entry, expected in (
            ("Static", ["East", "West", "East"]),
            ("Save", ["East", "West", "East"]),
            ("Load", ["East", "West"]),
            ("Diagnostic", ["East", "West"])):
        order = [dst for _, dst, name in calls["Client::" + entry] if name == "Shared.Emitter::Compute"]
        require(order == expected * 5, f"Incorrect invocation order for {entry} {order}")
    actual = [name for _, _, name in calls["Client::Virtual"] if name.endswith("::Push")]
    expected = [f"Shared.{'Branch' if x & 1 else 'Emitter'}::Push" for x in INPUTS for _ in range(2)]
    require(actual == expected, f"Wrong virtual receiver {actual}")
    for entry, source, target, name, count in (
            ("Twice", "East", "Client", "Client::Middle", 10),
            ("Twice", "East", "West", "Shared.Emitter::Step", 10),
            ("Forward", "West", "East", "Shared.Emitter::Compare", 10),
            ("Notify", "East", "West", "Shared.Emitter::Append", 10),
            ("Receive", "East", "West", "Shared.Emitter::Step", 10),
            ("Recall", "Client", "East", "Shared.Branch::Push", 10)):
        require(Counter(calls["Client::" + entry])[source, target, name] == count,
                f"Wrong cross-library call count for {entry} {source} -> {target}!{name}")


def verify(work, hosts):
    version = build(work)
    fixture = Fixture(work)
    variants = tuple(fixture.variants())
    trace = None
    for reverse in (False, True):
        seen = {}
        for mode, executable in hosts.items():
            seen[mode] = check_positive(fixture, executable, mode, reverse)
        if "audit" in seen:
            require(seen["trace"] == seen["audit"], "Trace differs between the trace and audit hosts")
        if trace is not None:
            require(trace == seen["trace"], "Trace differs between dependency load orders")
        trace = seen["trace"]
    for mode, executable in hosts.items():
        for variant in variants:
            check_negative(fixture, executable, mode, *variant)
    print(f"SDK {version}, .NET 10.0.14, {len(hosts)} hosts each passed "
          f"{len(METHODS) * 5 * 2} comparisons, {len(variants) * 5} rejections and "
          f"{len(variants) * 5} recovery comparisons")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", required=True, type=Path)
    parser.add_argument("--native", required=True, type=Path, help="priority trace host")
    parser.add_argument("--audit", type=Path, help="also check BCL audit events and their image identities")
    parser.add_argument("--output", type=Path, help="new directory in which to keep evidence")
    args = parser.parse_args()
    hosts = {"plain": args.plain.resolve(), "trace": args.native.resolve()}
    if args.audit:
        hosts["audit"] = args.audit.resolve()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
        verify(work, hosts)
    else:
        with tempfile.TemporaryDirectory(prefix="delegate-linked-") as folder:
            verify(Path(folder), hosts)


if __name__ == "__main__":
    main()
