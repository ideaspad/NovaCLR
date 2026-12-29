"""TASK-044. Audit Stream.Synchronized on .NET 10.0.14 with both Windows x64 hosts.

python -B tests/compat/bcl_audit/sync_factory.py --hosts HOSTS --runtime FX --out NEW
Pass --source for a custom SyncFactory.cs location or --caller to reuse a Release DLL.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from migration import require
from stream_fixture import caller_arguments, compile_caller
from sync_slots import SYNC, SYNC_CALLS

COMPRESSION = "5f7c0695725d3485c86d0bf445c99be1fd320f17b11048a905041ff187dd4cbc"
FACTORY = "System.IO.Stream::Synchronized"
TOKEN = "0600913F"
GUARD = "System.ArgumentNullException::ThrowIfNull"
CTORS = (
    (SYNC + ".ctor", "0600916C", "1883", "20010112A328"),
    ("System.IO.Stream::.ctor", "06009144", "1884", "200001"),
    ("System.MarshalByRefObject::.ctor", "06001920", "1884", "200001"),
    ("System.Object::.ctor", "060006ED", "1886", "200001"),
)
# A fresh wrapper (N), a repeated wrapper (R) or an ArgumentNullException (T).
ROUTES = {
    "Nested": "NRR", "Distinct": "NNR", "Sink": "NRN", "Closed": "NR",
    "Null": "T", "Buffered": "NR", "Compressed": "NR", "Loop": "NRRR",
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *records = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    declarations = ((FACTORY, TOKEN, "0096", "000112A32812A328"), *CTORS)
    bodies, sites = {}, defaultdict(list)
    for record in records:
        kind, name, *parts = record.split("\t")
        if kind == "body":
            require(len(bodies) < len(declarations) and name not in bodies and
                    (name, *parts[:-1]) == declarations[len(bodies)], "wrong constructor or stream declaration")
            bodies[name] = bytes.fromhex(parts[-1])
        else:
            require(kind == "site" and len(parts) == 3, "bad call site")
            sites[name].append(tuple(parts))
    require(len(bodies) == len(declarations) and list(sites) == list(ROUTES), "missing stream method")
    for name, path in ROUTES.items():
        require(len(sites[name]) == (1 if name == "Loop" else len(path)), "wrong number of stream call sites")
    rows = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require([r[1] for r in rows] == list(ROUTES) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "wrong stream oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(all(row == tuple(x & 255 for x in INPUTS) for row in expected.values()), "reference identity mismatch")
    return expected, sites, bodies


def check_guard(entry, guard, failed):
    require(isinstance(guard, LinkedFrame) and
            guard.row == (entry, CORE, TOKEN, "IL_0006", "06000C99", CORE, "06000C99", GUARD),
            "missing original null check")
    if not failed:
        require(guard.outcome == "return" and not guard.children, "unexpected guard failure")
        return
    require(guard.outcome == "unwind" and len(guard.children) == 1, "missing null unwind")
    throw = guard.children[0]
    name = "System.ArgumentNullException::Throw"
    require(isinstance(throw, LinkedFrame) and throw.outcome == "unwind" and
            throw.row == (entry, CORE, "06000C99", "IL_0004", "06000C9D", CORE, "06000C9D", name) and
            len(throw.children) == 2, "missing managed throw")
    ctor, raised = throw.children
    require(ctor.row == (entry, CORE, "06000C9D", "IL_0001", "06000C95", CORE, "06000C95",
                         "System.ArgumentNullException::.ctor") and ctor.event == "service" and
            raised.row == (entry, CORE, "06000C9D", "IL_0006", "00000000", CORE, "06000C9D", name) and
            raised.event == "throw", "wrong ArgumentNullException boundary")


def check_construction(entry, frame):
    owner, site = TOKEN, "IL_0016"
    for depth, (name, token, _, _) in enumerate(CTORS):
        require(isinstance(frame, LinkedFrame) and frame.outcome == "return" and
                frame.row == (entry, CORE, owner, site, token, CORE, token, name), "wrong stream initializer")
        more = depth + 1 < len(CTORS)
        require(len(frame.children) == int(more), "unexpected constructor call")
        if more:
            frame = frame.children[0]
            owner, site = token, "IL_0001"


def check(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "wrong return or wrapper identity")
    require(not any(op == "100E2" and token == "000004B0" for _, _, op, token, _, _ in dispatch),
            "legacy Stream.Synchronized path")
    roots = iter(f for f in frames if f.row[7] == FACTORY)
    seen = Counter()
    wanted = []
    for name, route in ROUTES.items():
        entry = "Entry::" + name
        calls = sites[name] * (4 if name == "Loop" else 1)
        for _ in INPUTS:
            for path, (owner, pc, member) in zip(route, calls, strict=True):
                failed = path == "T"
                frame = next(roots, None)
                require(isinstance(frame, LinkedFrame) and
                        frame.row == (entry, caller_hash, owner, pc, member, CORE, TOKEN, FACTORY) and
                        frame.outcome == ("unwind" if failed else "return") and
                        len(frame.children) == (2 if path == "N" else 1), "wrong factory route")
                wanted.append([FACTORY, pc, "20001" if failed else "20000", TOKEN, entry, owner])
                check_guard(entry, frame.children[0], failed)
                if path == "N":
                    check_construction(entry, frame.children[1])
                seen[path] += 1
    require(next(roots, None) is None and [r for r in dispatch if r[0] == FACTORY] == wanted,
            "wrong Stream.Synchronized dispatch")
    return seen


def verify(hosts, runtime, out, caller, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    manifest = {**IMAGES, "System.IO.Compression.dll": COMPRESSION}
    images = [runtime / name for name in manifest]
    require(all(digest(p) == manifest[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "SyncFactory", source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected, sites, bodies = reference(out, caller)

    def run(label, fx, methods=ROUTES):
        return capture(hosts, fx, out, caller, label, methods, expected, virtual_calls=SYNC_CALLS)

    normal = run("normal", images)
    seen = check(normal, expected, sites, inputs[caller])
    for label, fx in (("absent", []), ("facade", [images[0]])):
        values, calls, frames = run(label, fx, ("Nested",))
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                "missing implementation must fail before execution for " + label)
    core = images[1].read_bytes()
    # Alter temporary copies only. No altered image reaches the reference runtime.
    for label, name, before, after in (
        ("guard", FACTORY, "28990C0006", "289D0C0006"),
        ("type", FACTORY, "75CF080002", "75CA080002"),
        ("branch", FACTORY, "252D0726", "252C0726"),
        ("ctor", FACTORY, "736C910006", "7344910006"),
        ("base", SYNC + ".ctor", "2844910006", "28ED060006"),
        ("field", SYNC + ".ctor", "7D311D0004", "7D301D0004"),
    ):
        body, old, new = bodies[name], bytes.fromhex(before), bytes.fromhex(after)
        require(core.count(body) == body.count(old) == 1, "ambiguous IL")
        with tempfile.TemporaryDirectory(dir=out) as work:
            modified = Path(work) / images[1].name
            modified.write_bytes(core.replace(body, body.replace(old, new, 1)))
            values, calls, frames = run(label, [images[0], modified, images[2]], ("Nested",))
            require(not calls and not frames and all(code == 5 for _, code in values.values()),
                    "expected rejection before execution for " + label)
    require(run("restored", images) == normal, "restored execution drift")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(seen)}, rejected mutations and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "SyncFactory")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None, args.source.resolve())
