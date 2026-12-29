"""Minimal two-image test of List<int> argument/return identity and ordinary IL."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add import COLLECTIONS
from joint_pe import Image
from migration import require


def compile_pair(out):
    for name in ("ImportedLists", "ListImport"):
        folder = out / name
        folder.mkdir(parents=True)
        src = Path(__file__).with_name(name + ".cs")
        (folder / src.name).write_bytes(src.read_bytes())
        project = ('<Project Sdk="Microsoft.NET.Sdk"><PropertyGroup><TargetFramework>net10.0</TargetFramework>'
                   '<LangVersion>14</LangVersion><PathMap>$(MSBuildProjectDirectory)=/_</PathMap>')
        if name == "ListImport":
            project += ('<OutputType>Exe</OutputType></PropertyGroup><ItemGroup>'
                        '<ProjectReference Include="../ImportedLists/ImportedLists.csproj"/></ItemGroup>')
        else:
            project += '</PropertyGroup>'
        (folder / (name + ".csproj")).write_text(project + '</Project>', encoding="utf-8")
    subprocess.run(["dotnet", "build", "-c", "Release", "-m:1", "-p:NuGetAudit=false", "--nologo"],
                   cwd=out / "ListImport", timeout=300, check=True)
    return out / "ListImport/bin/Release/net10.0/ListImport.dll"


CLOSED = ("Closed", "Both", "ClosedCatch")


def imported_calls(events, trace, ids):
    calls = Counter()
    bodies = Counter()
    for _, source, _, _, operand, image, target, name, event in events:
        require(not operand.startswith("E4"), "internal projection leaked into IL events")
        if (source, image) == ids and event in ("enter", "unwind"):
            calls[operand[:2], target, name, event] += 1
        if source == ids[1] and image == CORE and event == "enter":
            require(operand.startswith("0A"), "expected original List<T> MemberRef")
            bodies[target, name] += 1
    require(sum(row[2] == "10079" for row in trace) == 30 and
            not any(row[2] == "100B8" and row[3] != "00000001" for row in trace), "generic GC or dispatch drift")
    return calls, bodies


def audit_closed(events, trace, ids):
    calls, bodies = imported_calls(events, trace, ids)
    owner = "Other.Operations::"
    require(calls == {
        ("0A", "06000002", owner + "Append", "enter"): 5,
        ("2B", "06000006", owner + "Append", "enter"): 10,
        ("2B", "06000007", owner + "Last", "enter"): 15,
        ("2B", "06000008", owner + "Fail", "enter"): 5,
        ("2B", "06000008", owner + "Fail", "unwind"): 5,
    }, "wrong overload, generic method or unwind")
    prefix = "System.Collections.Generic.List`1::"
    require(bodies == {("0600A450", prefix + "Add"): 20, ("0600A445", prefix + "get_Count"): 15,
                       ("0600A44B", prefix + "get_Item"): 15}, "wrong original generic list methods")


OWNERS = ("Owner", "Shared", "Distinct")


def audit_owners(events, trace, ids):
    calls, bodies = imported_calls(events, trace, ids)
    owner = "Other.Bucket`1::"
    require(calls == {
        ("0A", "06000009", owner + "Append", "enter"): 5,
        ("0A", "0600000A", owner + "Last", "enter"): 15,
        ("0A", "0600000C", "Other.Relay`1::Keep", "enter"): 5,
        ("2B", "0600000B", owner + "Pair", "enter"): 10,
        ("2B", "0600000B", owner + "Pair", "unwind"): 5,
    }, "wrong constructed owner, MethodSpec or unwind")
    prefix = "System.Collections.Generic.List`1::"
    require(bodies == {("0600A450", prefix + "Add"): 15, ("0600A445", prefix + "get_Count"): 25,
                       ("0600A44B", prefix + "get_Item"): 15}, "wrong owner list methods")
    # The same Count MemberRef is reached through both M and M<U>. The
    # two Add MemberRefs are on List<!0> and List<!!0>, respectively.
    edges = {(method, operand, target) for _, source, method, _, operand, image, target, _, event in events
             if source == ids[1] and image == CORE and event == "enter"}
    require({method for method, _, target in edges if target == "0600A445"} == {"0600000A", "0600000B"} and
            len({operand for _, operand, target in edges if target == "0600A445"}) == 1 and
            len({operand for _, operand, target in edges if target == "0600A450"}) == 2, "owner context drift")


RECEIVERS = ("Receiver", "Reenter", "HolderCatch", "ConcreteHolder")


def audit_receivers(events, trace, ids):
    calls = Counter()
    nested = Counter()
    bodies = Counter()
    for _, source, method, _, operand, image, target, name, event in events:
        require(not operand.startswith(("E4", "E7", "E8")), "internal projection leaked into IL events")
        if (source, image) == ids and event in ("enter", "unwind"):
            require(operand.startswith("0A"), "expected receiver MemberRef")
            calls[target, name, event] += 1
        if source == ids[1] and event == "enter":
            require(operand.startswith("0A"), "expected holder MemberRef")
            if image == CORE:
                bodies[method, target, name] += 1
            elif image == ids[1]:
                nested[method, target] += 1
    pocket = "Other.Pocket`1::"
    direct = "Other.Concrete::"
    require(calls == {
        ("0600000E", pocket + "Set", "enter"): 25, ("0600000F", pocket + "Read", "enter"): 30,
        ("06000010", pocket + "Push", "enter"): 5, ("06000011", pocket + "Replace", "enter"): 5,
        ("06000012", pocket + "Fail", "enter"): 5, ("06000012", pocket + "Fail", "unwind"): 5,
        ("06000013", pocket + ".ctor", "enter"): 20, ("06000014", direct + "Set", "enter"): 15,
        ("06000015", direct + "Read", "enter"): 20, ("06000016", direct + ".ctor", "enter"): 10,
    }, "wrong holder receiver, call count or exception")
    require(nested == {("06000010", "0600000F"): 10, ("06000011", "0600000E"): 5,
                       ("06000011", "06000010"): 5}, "holder reentry drift")
    add = "System.Collections.Generic.List`1::Add"
    require(bodies == {("06000010", "0600A450", add): 10, ("06000012", "0600A450", add): 5},
            "missing original List<T>.Add")
    slots = Counter((row[2], row[3][:2]) for row in trace if row[2] in ("7B", "7D"))
    require(slots == {("7B", "0A"): 85, ("7D", "0A"): 30, ("7B", "04"): 35, ("7D", "04"): 15},
            "wrong closed or direct list field sites")
    require(sum(row[2] == "10079" for row in trace) == 90 and
            not any(row[2] == "100B8" and row[3] != "00000001" for row in trace), "receiver GC or dispatch drift")


ITERATORS = ("Walk", "EmptyWalk", "CursorCopy", "Change", "GenericWalk")


def audit_iterators(events, trace, ids):
    calls = Counter()
    nested = Counter()
    bodies = Counter()
    for _, source, method, _, operand, image, target, name, event in events:
        require(not operand.startswith(("E4", "E7", "E8")), "internal projection in foreach")
        if (source, image) == ids and event in ("enter", "unwind"):
            require(operand.startswith("0A"), "expected walker MemberRef")
            calls[target, name, event] += 1
        if source == ids[1] and event == "enter":
            if image == CORE:
                require(operand.startswith("0A"), "expected List<T> MemberRef")
                bodies[method, target, name] += 1
            elif image == ids[1]:
                nested[method, operand[:2], target] += 1
    direct = "Other.Walker::"
    closed = "Other.GenericWalker`1::"
    require(calls == {
        ("06000017", direct + "Store", "enter"): 20, ("06000018", direct + "Read", "enter"): 5,
        ("06000019", direct + "Sum", "enter"): 10, ("0600001A", direct + "Copy", "enter"): 5,
        ("0600001B", direct + "Mutate", "enter"): 5, ("0600001B", direct + "Mutate", "unwind"): 5,
        ("0600001C", direct + ".ctor", "enter"): 20, ("0600001D", closed + "Store", "enter"): 10,
        ("0600001F", closed + "LastOr", "enter"): 10, ("06000020", closed + ".ctor", "enter"): 5,
    }, "unexpected walker receiver or unwind")
    require(nested == {("06000019", "06", "06000018"): 10, ("0600001F", "0A", "0600001E"): 10},
            "nested foreach receiver drift")
    prefix = "System.Collections.Generic.List`1"
    cursor = prefix + "+Enumerator::"
    methods = {"G": ("0600A46F", prefix + "::GetEnumerator"), "M": ("0600A48F", cursor + "MoveNext"),
               "C": ("0600A490", cursor + "get_Current"), "D": ("0600A48E", cursor + "Dispose")}
    expected_bodies = Counter({("0600001B", "0600A450", prefix + "::Add"): len(INPUTS)})
    sequences = {"Walk": "LGMCXMCXMCXMD", "EmptyWalk": "LGMD", "CursorCopy": "LGMXMCMCDDC",
                 "Change": "LGMCXMDX", "GenericWalk": "LGMCXMCXMDLGMD"}
    owners = {"Walk": "06000019", "EmptyWalk": "06000019", "CursorCopy": "0600001A",
              "Change": "0600001B", "GenericWalk": "0600001F"}
    tags = {key: name for name, (key, _) in methods.items()}
    for case, expected in sequences.items():
        for step in expected:
            if step in methods:
                expected_bodies[(owners[case], *methods[step])] += len(INPUTS)
        actual = []
        for _, _, op, value, root, _ in trace:
            if root != "Entry::" + case:
                continue
            if op == "100B8":
                require(value == "00000001", "native list iterator in " + case)
                actual.append("L")
            elif op == "10079":
                actual.append("X")
            elif op in ("20000", "20001") and value in tags:
                require((op == "20001") == (case == "Change" and tags[value] == "M" and
                                             actual[-1:] == ["X"]), "wrong cursor unwind")
                actual.append(tags[value])
        require("".join(actual) == expected * len(INPUTS), "enumerator order drift in " + case)
    require(bodies == expected_bodies, "incorrect List<T> or Enumerator MethodDef")
    # Require both the real constructor and the managed throw path. The two
    # VM services have their own rows and do not count as executed methods.
    factories = Counter((method, at, member, name, event)
                        for _, source, method, at, member, image, target, name, event in events
                        if source == image == CORE and target == "0600A48D")
    require(factories == {("0600A46F", "IL_0001", "0A00205C", cursor + ".ctor", event): 30
                          for event in ("enter", "return")}, "missing cursor construction")
    failures = [(target, event) for root, _, _, _, _, image, target, _, event in events
                if root == "Entry::Change" and image == CORE and
                (target in ("06002495", "06002240", "06001F56", "060018C5", "0600A48E") or
                 (target == "0600A48F" and event == "unwind"))]
    require(failures == [("06002495", "enter"), ("06002240", "enter"), ("06001F56", "service"),
                         ("06002240", "return"), ("060018C5", "service"), ("06002495", "throw"),
                         ("06002495", "unwind"), ("0600A48F", "unwind"), ("0600A48E", "enter"),
                         ("0600A48E", "return")] * len(INPUTS), "version fault or finally order drift")
    calls_at = Counter((method, at, member) for _, source, method, at, member, image, target, _, event in events
                       if source == ids[1] and image == CORE and target in tags and event == "enter")
    require(calls_at == Counter((method, at, operand) for _, at, op, operand, _, method in trace
                                if op in ("28", "6F") and (method, at, operand) in calls_at),
            "projected cursor event lost its source IL call site")
    cleanup = Counter((method, op, operand) for _, _, op, operand, _, method in trace
                      if op in ("28", "6F") and operand in ("0A000020", "0A000021"))
    require(cleanup == {("06000019", "6F", "0A000020"): 10, ("0600001B", "6F", "0A000020"): 5,
                        ("0600001F", "6F", "0A000020"): 10, ("0600001A", "28", "0A000021"): 10},
            "wrong direct or constrained Dispose site")


def audit(folder, caller, library):
    data = (folder / "managed.tsv").read_text(encoding="utf-8").splitlines()
    events = [line.split("\t") for line in data]
    ids = digest(caller), digest(library)
    trace = [s.split("\t") for s in (folder / "dispatch.tsv").read_text(encoding="utf-8").splitlines()]
    for names, check in ((CLOSED, audit_closed), (OWNERS, audit_owners), (RECEIVERS, audit_receivers),
                         (ITERATORS, audit_iterators)):
        selected = {"Entry::" + name for name in names}
        check([event for event in events if event[0] in selected], [row for row in trace if row[4] in selected], ids)
        events = [event for event in events if event[0] not in selected]
        trace = [row for row in trace if row[4] not in selected]
    calls = Counter()
    bodies = Counter()
    for _, source, _, _, operand, image, target, name, event in events:
        require(not operand.startswith("E4"), "internal projection leaked into IL events")
        if (source, image) == ids and event in ("enter", "unwind"):
            calls[name, event] += 1
        if source == ids[1] and image == CORE and event == "enter":
            require(operand.startswith("0A"), "expected a source MemberRef")
            bodies[target, name] += 1
    require(sum(v for (_, e), v in calls.items() if e == "enter") == 40 and
            calls["Other.Operations::Fail", "unwind"] == 5 and calls["Other.Operations::Observe", "unwind"] == 5,
            "missing imported calls or unwinds")
    prefix = "System.Collections.Generic.List`1::"
    require(bodies == {("0600A450", prefix + "Add"): 20, ("0600A445", prefix + "get_Count"): 10,
                       ("0600A44B", prefix + "get_Item"): 10}, "wrong original list methods")
    require(sum(row[2] == "10079" for row in trace) == 35 and
            not any(row[2] == "100B8" and row[3] != "00000001" for row in trace), "GC or dispatch drift")


def wrong_slot(caller, folder):
    # Change only the argument List<!0> of Set to List<!!0>. A nongeneric
    # MethodDef cannot supply that method variable even when the owner is Int32.
    image = Image(caller, digest(caller))
    try:
        indices = [offset for parent, name, offset in
                   (image.row(10, i) for i in range(1, image.counts[10] + 1))
                   if parent & 7 == 4 and image.string(name) == "Set"]
        require(len(indices) == 1, "ambiguous constructed Set")
        signature = image.blob(indices[0])
        require(len(signature) == 14 and signature[:2] == bytes((0x20, 1)) and
                signature[2:8] == signature[8:] and signature[-2:] == bytes((0x13, 0)), "Set signature drift")
        raw = bytearray(image.data)
        offset = image.streams["#Blob"][0] + indices[0]
        require(raw[offset] == len(signature), "Set blob drift")
        raw[offset + len(signature) - 1] = 0x1e
    finally:
        image.close()
    target = folder / caller.name
    target.write_bytes(raw)
    return target


def wrong_iterator(library, folder):
    # Corrupt only the nested enumerator's open TypeSpec. The declaring
    # type supplies !0, while LastOr has no method arguments for !!0.
    image = Image(library, digest(library))
    try:
        body = image.method("0600001F")
        require(body.name == "LastOr" and body.code.count(b"\xfe\x16") == 1, "LastOr cleanup drift")
        at = body.code.index(b"\xfe\x16") + 2
        token = int.from_bytes(body.code[at:at + 4], "little")
        require(token >> 24 == 27, "expected constrained TypeSpec")
        index, = image.row(27, token & 0xffffff)
        spec = image.blob(index)
        require(spec.startswith(b"\x15\x11") and spec.endswith(b"\x01\x13\0"), "iterator slot drift")
        raw = bytearray(image.data)
        offset = image.streams["#Blob"][0] + index
        require(raw[offset] == len(spec), "iterator blob drift")
        raw[offset + len(spec) - 1] = 0x1e
    finally:
        image.close()
    target = folder / library.name
    target.write_bytes(raw)
    return target


def verify(hosts, runtime, out):
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    require(all(digest(runtime / name) == value for name, value in images.items()), "framework drift")
    caller = compile_pair(out)
    library = caller.with_name("ImportedLists.dll")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, check=True, timeout=90)
    require(digest(Path(oracle.stderr.decode().strip())) == CORE, "reference runtime drift")
    lines = oracle.stdout.decode().splitlines()
    names = ("Echo", "Append", "Factory", "Observe", "Catch", "Null") + CLOSED + OWNERS + RECEIVERS + ITERATORS
    for name, line in zip(names, lines, strict=True):
        fields = line.split("\t")
        require(fields[:2] == ["Entry", name] and len(fields) == len(INPUTS) + 2, "unexpected oracle row")
    for mode in ("normal", "missing", "wrong_slot", "wrong_iterator"):
        folder = out / mode
        folder.mkdir()
        cases = folder / "cases.tsv"
        sample = {"wrong_slot": "Receiver", "wrong_iterator": "GenericWalk"}.get(mode, "Append")
        line = lines[names.index(sample)]
        cases.write_bytes(oracle.stdout if mode == "normal" else (line + "\n").encode())
        image = wrong_slot(caller, folder) if mode == "wrong_slot" else caller
        args = [s for name in images for s in ("--load", runtime / name)]
        if mode != "missing":
            args.extend(("--load", wrong_iterator(library, folder) if mode == "wrong_iterator" else library))
        results = []
        for name in ("priority_plain", "bcl_audit_host"):
            trace = [folder / "dispatch.tsv", folder / "managed.tsv"] if name == "bcl_audit_host" else []
            proc = subprocess.run([hosts / (name + ".exe"), *args, image, cases, *trace],
                                  capture_output=True, timeout=180)
            log = proc.stdout + proc.stderr
            (folder / (name + ".log")).write_bytes(log)
            results.append((proc.returncode, log))
        require(results[0] == results[1], "host discrepancy")
        code, log = results[0]
        if mode == "wrong_iterator":
            require(code == 1 and log.count(b"status=5") == 5 and
                    log.count(b"unsupported imported cursor handler") == 5 and
                    not (folder / "dispatch.tsv").stat().st_size and not (folder / "managed.tsv").stat().st_size,
                    "invalid enumerator reached the imported body")
        elif mode == "wrong_slot":
            require(code == 1 and log.count(b"status=4") == 5 and log.count(b"missing imported method") == 5 and
                    not (folder / "dispatch.tsv").stat().st_size and not (folder / "managed.tsv").stat().st_size,
                    "invalid method variable reached a holder")
        elif mode == "missing":
            require(code == 1 and log.count(b"status=5") == 5 and log.count(b"unbound external method") == 5,
                    "missing dependency was not rejected")
        else:
            require(code == 0 and b"methods=21 rows=105 exceptions=0" in log, "inspect imported list results")
            audit(folder, caller, library)
    print("PASS imported list values=105 calls=335 MethodSpec=40 nested=40 "
          "CoreLib=345 GC=225 caught=30 value_cursor=180 Dispose=35 missing=5 wrong_slot=5 wrong_iterator=5")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve())
