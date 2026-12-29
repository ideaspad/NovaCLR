"""TASK-025/036. Validate the loader fault and the two managed catch paths.

From the checkout root run
python -B tests/compat/bcl_audit/type_constraint_failure_cases.py --hosts HOSTS --runtime FX --out NEW

Use Windows x64 .NET 10.0.14. Only the original, compiler-produced assembly runs
on .NET. Mutants and all dispatch observations are exclusive to NovaCLR.
"""
import argparse
from collections import Counter
from contextlib import closing
from functools import lru_cache
from hashlib import sha256
from itertools import zip_longest
from pathlib import Path
import runpy
import shutil
from struct import unpack_from
import subprocess
import sys

ROOT = Path.cwd()
sys.path[:0] = [str(ROOT / group / "compat/bcl_audit") for group in ("tools", "tests")]
from joint_pe import Image, check
from joint_stream import Replay, actual_visit, fields, OUTCOME
from linked_events import LinkedEvent, LinkedFrame, _validate
from observed_targets_metadata import CORE_SHA
from priority_virtual_calls import verifies_slot


CASES = {"Struct": 901, "Reference": 907, "Constructor": 911, "Dependent": 919, "Combined": 929,
         "Text": 937, "NullableConstraint": 941, "OpenVariable": 947, "LateFailure": 953,
         "FrameworkConstructor": 967}
OWNER = "TypeConstraintFailureCases"
MAKE = "System.RuntimeType::MakeGenericType"
INSTANTIATE = "System.RuntimeTypeHandle::Instantiate"
VALIDATE = "System.RuntimeType::ValidateGenericArguments"
SATISFIES = "System.RuntimeTypeHandle::SatisfiesConstraints"
CONSTRUCT = "System.RuntimeTypeHandle::ConstructName"
ARGUMENT = "System.ArgumentException::.ctor"


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def prepare(out, source):
    project = ROOT / "tests/compat/priority"
    trial = out / "trial"
    (trial / "oracle").mkdir(parents=True)
    for name in ("Priority.csproj", "verify.py", "oracle/Oracle.csproj", "oracle/Program.cs"):
        shutil.copyfile(project / name, trial / name)
    shutil.copyfile(source, trial / (OWNER + ".cs"))
    inputs = out / "input"
    inputs.mkdir()
    check(runpy.run_path(str(trial / "verify.py"))["prepare"](inputs) == len(CASES), "incomplete oracle")
    return inputs


def expected(inputs):
    cases = (inputs / "cases.tsv").read_text(encoding="utf8").splitlines()
    rows = {}
    for line in cases:
        name, method, *answers = line.split("\t")
        check(name == OWNER and method not in rows and method in CASES, "wrong or duplicate test")
        check(list(map(int, answers)) == [x ^ CASES[method] for x in (0, 1, -1, -2147483648, 2147483647)],
              "reference exception/identity guard failed")
        rows[method] = line
    check(rows.keys() == CASES.keys(), "missing test")
    return rows


def invoke(hosts, out, label, dependencies, app, cases, rejected=None):
    folder = out / label
    folder.mkdir(parents=True)
    selected = folder / "cases.tsv"
    selected.write_text("\n".join(cases.values()) + "\n", encoding="ascii")
    success = [f"PASS {OWNER}::{name} 5" for name in cases]
    success.append(f"NovaCLR priority methods={len(cases)} rows={5 * len(cases)} exceptions=0")
    for exe in ("priority_plain", "bcl_audit_host"):
        args = [hosts / (exe + ".exe"), *(value for path in dependencies for value in ("--load", path)),
                app, selected]
        if exe == "bcl_audit_host":
            args += [folder / "raw.tsv", folder / "managed.tsv"]
        process = subprocess.run(args, cwd=folder, timeout=300, capture_output=True)
        (folder / (exe + ".log")).write_bytes(process.stdout)
        (folder / (exe + ".err")).write_bytes(process.stderr)
        err = process.stderr
        if rejected is None:
            check(process.returncode == 0 and not err and process.stdout.decode().splitlines() == success,
                  f"{label} failed on {exe}")
        else:
            status, diagnostic = rejected
            check(process.returncode == 1 and b"PASS " not in process.stdout and b"sentinel overwritten" not in err,
                  f"{label} accepted on {exe}")
            check(diagnostic in err and b"System.ArgumentException" not in err, f"wrong rejection for {label}")
            if b"load failed" in err:
                check(status == 3 and b"load failed status=3" in err, "unexpected load failure")
            else:
                count = len(cases) * 5
                check(err.count(f"status={status}".encode()) == count and
                      err.count(b"actual=-2147483648") == count, "wrong failure count or sentinel")
    return folder


def routes(folder, app):
    prior = None
    with (folder / "raw.tsv").open("rb") as source:
        for line in source:
            row = fields(line, 6)
            if row[2] in OUTCOME:
                check(prior, "dispatch without call")
                actual_visit(app, prior, row)
                yield prior, row
            prior = row


def clauses(core, token):
    method = core.method(token)
    header = core.offset(method.rva)
    flags = core.u16(header)
    check(method.full_name == MAKE and flags & 11 == 11, "missing generic exception table")
    offset = (header + 4 * (flags >> 12) + len(method.code) + 3) & ~3
    data = core.u32(offset)
    check(data & 255 in (1, 65), "unexpected EH format")
    fmt, stride = ("<IIIIII", 24) if data & 64 else ("<HHBHBI", 12)
    size = data >> 8 if data & 64 else (data >> 8) & 255
    check(size == 4 + 2 * stride, "expected exactly two TypeLoadException clauses")
    for position in (offset + 4, offset + 4 + stride):
        kind, start, length, handler, block, target = unpack_from(fmt, core.data, position)
        check(kind == 0 and target >> 24 == 2 and core.type_name(target & 0xffffff) == "System.TypeLoadException" and
              start + length == handler and handler + block <= len(method.code) and
              method.code[handler + block - 2:handler + block] == b"\xfe\x1a", "wrong generic catch")
        yield start, handler, handler + block


def replay(folder, caller, corefile):
    with closing(Image(caller, digest(caller))) as app, closing(Image(corefile, CORE_SHA)) as core:
        interfaces = {core.row(9, n + 1) for n in range(core.counts[9])}
        impls = {core.row(25, n + 1) for n in range(core.counts[25])}
        imports = {}
        for i in range(1, core.counts[28] + 1):
            flags, member, name, scope = core.row(28, i)
            if member & 1:
                imports[f"06{member >> 1:06X}"] = flags, core.string(name), core.string(core.row(26, scope)[0])
        checks = Replay(app, {app.sha: app, core.sha: core})
        names, virtuals = {}, set()
        entries, visits, failures, services, positions = (Counter() for _ in range(5))

        def call(frame, name):
            return isinstance(frame, LinkedFrame) and frame.row[7] == name

        def loaded(event):
            return (isinstance(event, LinkedEvent) and event.event == "service" and
                    event.row[7] == INSTANTIATE)

        @lru_cache(maxsize=4)
        def handlers(token):
            return tuple(clauses(core, token))

        def exceptional_root(frame):
            check(frame.row[7] == MAKE and len(frame.children) >= 2, "unexpected exceptional root")
            request, handler = frame.children[-2:]
            check(call(request, INSTANTIATE) and request.outcome == "unwind" and loaded(request.children[-1]) and
                  call(handler, VALIDATE) and handler.outcome == "unwind", "missing real loader/validator edge")
            site, body = int(request.row[3][3:], 16), int(handler.row[3][3:], 16)
            same = [(a, b, c) for a, b, c in handlers(frame.row[6]) if a <= site < b <= body < c]
            check(len(same) == 1 and core.method(frame.row[6]).code[body + 5:body + 7] == b"\xfe\x1a",
                  "validation call outside the matching catch")
            positions[same[0]] += 1
            tail = handler.children
            check(len(tail) >= 5 and call(tail[-2], ARGUMENT) and tail[-2].outcome == "return" and
                  isinstance(tail[-1], LinkedEvent) and tail[-1].event == "throw" and
                  int(tail[-1].row[3][3:], 16) == int(tail[-2].row[3][3:], 16) + 5, "missing managed throw")
            check(call(tail[-3], "System.SR::Format") and call(tail[-4], "System.Int32::ToString") and
                  call(tail[-5], "System.SR::get_Argument_GenConstraintViolation"), "missing diagnostic IL")
            calls = Counter(e.row[7] for e in handler.events() if e.event == "enter")
            for target in ("System.String::Format", "System.String::FormatHelper",
                           "System.Text.ValueStringBuilder::AppendFormatHelper", "System.RuntimeType::ToString",
                           "System.SystemException::.ctor", "System.Exception::.ctor"):
                check(calls[target], "missing managed step " + target)
            count = calls[SATISFIES]
            check(count and count == sum(e.event == "service" and e.row[7] == SATISFIES for e in handler.events()),
                  "missing managed or VM constraint check")
            method = frame.row[0].split("::")[-1]
            failures[method, count] += 1

        def frames():
            # A service can fail without an IL throw. Limit that exception to
            # the pinned VM import, then prove the physical EH and throw chain
            # in exceptional_root. No events are synthesized or discarded.
            stack = []
            with (folder / "managed.tsv").open("rb") as stream:
                for line in stream:
                    values = fields(line, 9)
                    row, event = values[:8], values[8]
                    entry, source, method, label, operand, image, token, name = row
                    check(event in {"enter", "return", "unwind", "throw", "service"} and image == CORE_SHA,
                          "unknown event or destination")
                    if operand.startswith("06") and operand != token and row[1:] not in virtuals:
                        code = core.site(method, label, operand)[0]
                        check(event == "enter" and source == CORE_SHA and code[-10:-8] == "6f",
                              "unexpected virtual dispatch")
                        verifies_slot(core, operand, token, interfaces, impls)
                        virtuals.add(row[1:])
                    _validate(row, event, names, virtuals, activations=(), constrained_calls=())
                    checks.classify(row, event, True)
                    visits[event] += 1
                    if event in ("return", "unwind"):
                        check(stack and stack[-1][0] == row, "mismatched invocation exit")
                        _, children = stack.pop()
                        frame = LinkedFrame(row, event, tuple(children))
                        if event == "unwind":
                            check(children, "empty unwind")
                            child = children[-1]
                            if loaded(child):
                                check(name == INSTANTIATE and stack and stack[-1][0][7] == MAKE,
                                      "unexpected loader unwind")
                            elif isinstance(child, LinkedEvent):
                                check(name == VALIDATE and child.event == "throw", "unwind without managed throw")
                            else:
                                check(name == MAKE and child.outcome == "unwind", "invalid propagation")
                        if stack:
                            stack[-1][1].append(frame)
                        else:
                            if event == "unwind":
                                exceptional_root(frame)
                            yield frame
                        continue
                    if stack:
                        parent = stack[-1][0]
                        check(row[:3] == (parent[0], parent[5], parent[6]), "wrong managed caller")
                    else:
                        check(event == "enter" and source == app.sha, "orphan event")
                    if event == "enter":
                        stack.append((row, []))
                        entries[name] += 1
                    else:
                        if event == "throw":
                            check(name == VALIDATE and core.method(token).code[int(label[3:], 16)] == 0x7a,
                                  "wrong physical throw")
                        else:
                            services[name] += 1
                            if name in (SATISFIES, CONSTRUCT, INSTANTIATE):
                                check(imports[token] == (0x101, "RuntimeTypeHandle_" + name.split("::")[1], "QCall") and
                                      core.method(token).flags == 0x2091 and core.method(token).impl == 0x80 and
                                      not core.method(token).code, "incorrect loader QCall")
                        stack[-1][1].append(LinkedEvent(row, event))
            check(not stack, "truncated managed evidence")

        roots = 0
        for dispatch, tree in zip_longest(routes(folder, app), frames()):
            check(dispatch and tree, "different managed and dispatch root counts")
            prior, actual = dispatch
            name, site, status, token, entry, caller_id = actual
            check(tree.row == (entry, app.sha, caller_id, site, prior[3], CORE_SHA, token, name) and
                  tree.outcome == OUTCOME[status], "wrong dispatch or outcome")
            roots += 1
        expected_counts = Counter({(n, 11 if n == "LateFailure" else 2 if n == "Dependent" else 1): 5
                                   for n in CASES if n != "Combined"})
        expected_counts.update({("Combined", 1): 2, ("Combined", 2): 1, ("Combined", 3): 2})
        count = len(CASES) * 5
        check(failures == expected_counts and len(positions) == 2, "missing failed formal or catch")
        check(visits["throw"] == entries[VALIDATE] == count and visits["unwind"] == count * 3 and
              entries[MAKE] == services[INSTANTIATE] == entries[INSTANTIATE],
              "unexpected loader/throw totals")
        print("PE replay", roots, "roots", sum(visits.values()), "events", dict(visits),
              "managed checks", entries[SATISFIES], "caught failures", count)


def controls(hosts, out, dependencies, source, cases):
    def reject(name, method, data, status, reason, images=dependencies):
        folder = out / "mutated" / name
        folder.mkdir(parents=True)
        binary = folder / source.name
        binary.write_bytes(data)
        logs = invoke(hosts, out, name, images, binary, {method: cases[method]}, (status, reason))
        audit = logs / "managed.tsv"
        if audit.exists():
            check(VALIDATE.encode() not in audit.read_bytes() and b"\tthrow" not in audit.read_bytes(),
                  "metadata or binding error escaped to managed validation")

    original = source.read_bytes()
    with closing(Image(source, digest(source))) as app:
        def parameter(owner, index):
            types = [i for i in range(1, app.counts[2] + 1) if app.type_name(i).split(chr(96))[0] == owner]
            check(len(types) == 1, "ambiguous generic owner")
            rows = [i for i in range(1, app.counts[42] + 1)
                    if app.row(42, i)[2] == 2 * types[0] and app.row(42, i)[0] == index]
            check(len(rows) == 1, "ambiguous generic parameter")
            return rows[0]

        def mutate(table, row, column, value):
            start, stride, widths = app.tables[table]
            offset = start + (row - 1) * stride + sum(widths[:column])
            data = bytearray(original)
            data[offset:offset + widths[column]] = value.to_bytes(widths[column], "little")
            return data

        child = parameter("OrderedHolder", 1)
        constraint, = [i for i in range(1, app.counts[44] + 1) if app.row(44, i)[0] == child]
        reject("badflags", "Struct", mutate(42, parameter("StructHolder", 0), 1, 12),
               3, b"invalid GenericParam flags")
        reject("invalidbound", "Dependent", mutate(44, constraint, 1, 0), 3, b"invalid coded index")
        reject("badordinal", "Dependent", mutate(42, child, 0, 2), 3, b"invalid GenericParam number")
        reject("laterinvalid", "Combined", mutate(42, parameter("CombinedHolder", 2), 1, 12),
               3, b"invalid generic parameter attributes")
        coded = app.row(44, constraint)[1]
        check(coded & 3 == 2, "expected TypeSpec")
        index = app.row(27, coded >> 2)[0]
        check(app.blob(index) == b"\x13\0", "expected VAR 0")
        changed = bytearray(original)
        changed[app.streams["#Blob"][0] + index + 2] = 1
        reject("selfbound", "Dependent", changed, 3, b"cyclic generic constraint")

    reject("nocore", "Struct", original, 5, b"unbound external method", dependencies[:-1])
    core = dependencies[-1]
    changed = bytearray(core.read_bytes())
    name = b"RuntimeTypeHandle_SatisfiesConstraints\0"
    check(changed.count(name) == 1, "expected a unique constraint import")
    changed[changed.index(name)] ^= 1
    mutant = out / "mutated" / core.name
    mutant.write_bytes(changed)
    reject("badimport", "Struct", original, 5, b"invalid cast QCall mapping", [*dependencies[:-1], mutant])


def verify(hosts, runtime, out, inputs):
    dependencies = [runtime / name for name in ("Microsoft.VisualBasic.Core.dll", "System.Runtime.dll",
                                                "System.Private.CoreLib.dll")]
    check(digest(dependencies[-1]) == CORE_SHA, "wrong CoreLib")
    app = inputs / "Priority.dll"
    cases = expected(inputs)
    folder = invoke(hosts, out, "ordered", dependencies, app, cases)
    replay(folder, app, dependencies[-1])
    invoke(hosts, out, "reversed", dependencies, app, dict(reversed(list(cases.items()))))
    controls(hosts, out, dependencies, app, cases)
    print("Both hosts passed", 5 * len(cases), "normal and reversed inputs plus seven rejection controls")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    options = parser.parse_args()
    out = options.out.resolve()
    out.mkdir(parents=True)
    inputs = prepare(out, Path(__file__).resolve().with_suffix(".cs.in"))
    verify(options.hosts.resolve(), options.runtime.resolve(), out, inputs)


if __name__ == "__main__":
    main()
