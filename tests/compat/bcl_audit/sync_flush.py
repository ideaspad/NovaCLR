"""TASK-044. Audit the two inherited Stream.FlushAsync overloads on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/sync_flush.py --hosts HOSTS --runtime FX --out NEW
Use --source for another SyncFlush.cs location or --caller to reuse a Release DLL.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedEvent, LinkedFrame
from migration import require
from stream_fixture import caller_arguments, compile_caller
from stream_overrides import VIRTUAL
from sync_slots import SYNC, SYNC_CALLS, check_sync
from sync_stream import THREADING

FLUSH = "System.IO.Stream::FlushAsync"
WORK = "System.IO.Stream+<>c::<FlushAsync>b__38_0"
TASK = "System.Threading.Tasks.Task"
NO_TOKEN, TOKEN, ACTION = "0600911A", "0600911B", "0600918E"
BODIES = {
    NO_TOKEN: FLUSH, TOKEN: FLUSH, ACTION: WORK, "060046C7": TASK + "Factory::StartNew",
    "0600918C": "System.IO.Stream+<>c::.cctor",
    "0600451C": TASK + "::InternalStartNew", "0600917B": SYNC + "Flush",
}
CALLS = VIRTUAL | SYNC_CALLS | {(CORE, ACTION, "IL_0006", "06009119", CORE, "0600917B", SYNC + "Flush")}
DELEGATE = (CORE, TOKEN, "IL_0013", ACTION, CORE, ACTION, WORK)
SCHEDULE = (CORE, "0600451C", "IL_0022", "0600453C", CORE, "0600453C", TASK + "::ScheduleAndStart")

# Each item is a top-level event after removing the wrapper constructors.
# TwoPending joins both tasks. Neither callback may run within StartNew.
ROUTES = {
    "Nested": ("queue", "memory"),
    "Sink": ("queue", "null"),
    "Closed": ("queue", "queue", "memory", "memory"),
    "Canceled": ("queue", "queue"),
    "Recover": ("queue", "queue", "null"),
    "Alternate": ("direct-memory", "queue", "memory", "direct-null", "queue", "null"),
    "TwoPending": ("queue", "queue", "memory", "null"),
    "Awaited": ("queue", "memory"),
    "FinalDrain": ("queue", "null"),
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *records = proc.stderr.decode().splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    bodies, inherited, sites = {}, {}, defaultdict(list)
    for record in records:
        kind, name, *parts = record.split("\t")
        if kind == "body":
            token, data = parts
            require(token not in bodies and BODIES[token] == name, "unexpected IL")
            bodies[token] = bytes.fromhex(data)
        elif kind == "inherited":
            require(name not in inherited and len(parts) == 1, "bad inheritance record")
            inherited[name] = parts[0]
        else:
            require(kind == "site" and len(parts) == 4 and parts[-1] in (NO_TOKEN, TOKEN), "bad call site")
            sites[name].append(tuple(parts))
    require(inherited == {"0": NO_TOKEN, "1": TOKEN} and bodies.keys() == BODIES.keys(), "wrong inherited slots")
    require(list(sites) == list(ROUTES) and len(sites["Alternate"]) == 1, "wrong FlushAsync sites")
    sites["Alternate"] *= 4
    require(bodies[TOKEN][19:25] == bytes.fromhex("FE068E910006") and
            bodies[ACTION][6:11] == bytes.fromhex("6F19910006") and
            bodies["0600451C"][34:39] == bytes.fromhex("6F3C450006"), "wrong delegate or scheduling instruction")
    rows = [line.split("\t") for line in proc.stdout.decode().splitlines()]
    require([r[1] for r in rows] == list(ROUTES) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "wrong stream oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(all(row == tuple(x & 255 for x in INPUTS) for row in expected.values()), "reference failure")
    return expected, sites, bodies


def returned(frame, row):
    require(isinstance(frame, LinkedFrame) and frame.row == row and frame.outcome == "return", row)
    return frame.children


def service(event, row):
    require(isinstance(event, LinkedEvent) and event.row == row and event.event == "service", row)


def check_work(frame, entry, first):
    def edge(owner, pc, token, name):
        return entry, CORE, owner, pc, token, CORE, token, name

    factory, *cache, scheduler, start = frame.children
    require(not returned(factory, edge(TOKEN, "IL_0000", "06004533", TASK + "::get_Factory")), "factory field")
    require(len(cache) == int(first), "wrong action cache behavior")
    if first:
        service(cache[0], (entry, CORE, TOKEN, "IL_0019", "0A001281", CORE, "06000B94", "System.Action`1::.ctor"))
    require(not returned(scheduler, edge(TOKEN, "IL_0027", "06004723", TASK + "Scheduler::get_Default")),
            "scheduler field")
    attached, internal = returned(start, edge(TOKEN, "IL_002C", "060046C7", BODIES["060046C7"]))
    require(not returned(attached, edge("060046C7", "IL_0002", "06004521", TASK + "::InternalCurrentIfAttached")),
            "unexpected attached task")
    ctor, schedule = returned(internal, edge("060046C7", "IL_000F", "0600451C", BODIES["0600451C"]))
    service(ctor, edge("0600451C", "IL_001B", "06004503", TASK + "::.ctor"))
    service(schedule, (entry, *SCHEDULE))


def check(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "wrong task return or completion")
    require(not any(op == "100E2" and token in ("001A000C", "000004B0")
                    for _, _, op, token, _, _ in dispatch), "legacy synchronized flush")
    wanted, seen = [], Counter()
    for frame in frames:
        if frame.row[7] == "System.Threading.Tasks.Task::get_CompletedTask":
            require(not returned(frame, frame.row), "unexpected CompletedTask child")
    roots = iter(f for f in frames if f.row[7] in (FLUSH, WORK))
    for name, route in ROUTES.items():
        entry = "Entry::" + name
        for _ in INPUTS:
            calls = iter(sites[name])
            first = True
            for step in route:
                frame = next(roots, None)
                seen[step] += 1
                if step in ("memory", "null"):
                    wrapper, = returned(frame, (entry, *DELEGATE))
                    inner = check_sync(wrapper, "Flush", (entry, CORE, ACTION, "IL_0006", "06009119", CORE),
                                       empty=step == "null")
                    require(not inner.children, "unexpected direct flush service")
                    continue
                owner, site, member, token = next(calls)
                row = entry, caller_hash, owner, site, member, CORE, token, FLUSH
                children = returned(frame, row)
                wanted.append([FLUSH, site, "20000", token, entry, owner])
                if token == NO_TOKEN:
                    none, frame = children
                    require(not returned(none, (entry, CORE, NO_TOKEN, "IL_0001", "06003F6B", CORE, "06003F6B",
                                                "System.Threading.CancellationToken::get_None")), "wrong default token")
                    target, method = {
                        "direct-memory": ("06009432", "System.IO.MemoryStream::FlushAsync"),
                        "direct-null": ("0600915B", "System.IO.Stream+NullStream::FlushAsync"),
                    }.get(step, (TOKEN, FLUSH))
                    returned(frame, (entry, CORE, NO_TOKEN, "IL_0006", TOKEN, CORE, target, method))
                if step == "queue":
                    check_work(frame, entry, first)
                    first = False
            require(next(calls, None) is None, "missing call site")
    require(next(roots, None) is None and [r for r in dispatch if r[0] == FLUSH] == wanted,
            "wrong FlushAsync dispatch")
    # A real asynchronous await must suspend, resume, consume its result
    # and finish the builder once, even though the public wrapper is synchronous.
    continuation = [token for method, _, op, token, entry, _ in dispatch
                    if entry == "Entry::Awaited" and method.startswith("Entry+<AfterFlush>") and
                    method.endswith("::MoveNext") and op == "100DC"]
    require(continuation == ["00000008", "00000009", "0000000A", "00000011", "0000000B", "0000000E"]
            * len(INPUTS), "missing async suspension or resumption")
    return seen


def verify(hosts, runtime, out, caller, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    manifest = {**IMAGES, "System.Threading.dll": THREADING}
    images = [runtime / name for name in manifest]
    require(all(digest(p) == manifest[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "SyncFlush", source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected, sites, bodies = reference(out, caller)

    def run(label, fx, methods=ROUTES):
        return capture(hosts, fx, out, caller, label, methods, expected, virtual_calls=CALLS,
                       deferred_calls=((DELEGATE, SCHEDULE),))

    normal = run("normal", images)
    seen = check(normal, expected, sites, inputs[caller])
    for label, fx in (("absent", []), ("facade", [images[0]])):
        values, calls, frames = run(label, fx, ("Nested",))
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                "missing implementation must fail before execution for " + label)
    core = images[1].read_bytes()
    # Alter temporary copies only. No altered image reaches the reference runtime.
    for label, name, before, after in (
        ("cache", TOKEN, "80421D0004", "80411D0004"),
        ("singleton", "0600918C", "80411D0004", "80421D0004"),
        ("action", TOKEN, "FE068E910006", "FE068F910006"),
        ("flags", TOKEN, "02031E28", "02031A28"),
        ("factory", TOKEN, "6FC7460006", "6FC6460006"),
        ("branch", "0600451C", "2D071F2F", "2C071F2F"),
        ("schedule", "0600451C", "6F3C450006", "6F3D450006"),
        ("cast", ACTION, "74CA080002", "74CF080002"),
        ("slot", ACTION, "6F19910006", "6F15910006"),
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
    caller_arguments(parser, "SyncFlush")
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None, args.source.resolve())
