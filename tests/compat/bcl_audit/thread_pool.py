"""Verify original ThreadPool callback queueing, context flow, ordering, and isolation on Windows x64.

python -B thread_pool.py --runtime FX --hosts HOSTS --context thread_pool_context.exe
                         --source ThreadPoolQueue.cs --out NEW [--baseline OLD_HOSTS]
Use the same NovaCLR build for the typed context probe and both hosts.
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import ROOT, require
from scalar_cases import framework
from thread_id import changed

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events

HERE = Path(__file__).resolve().parent
POOL = "2135197f9cbc09004ca02055bf54b5e3d0e2d7a9d61c477e4ef129321eb0b4c2"
THREADING = "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad"
NAMES = ("Single", "Order", "Null", "NullName", "Drain", "Flow", "Orphan", "Isolate", "Nested", "Wrap")

QUEUE_1, QUEUE_2, UNSAFE_2 = "06004218", "06004219", "0600421C"
CAP_CTOR, CAP_EXEC, CAP_CCTOR = "060041FD", "060041FE", "060041FF"
CLOS_CCTOR, CLOS_SHIM = "06004200", "06004202"
DEF_CTOR, DEF_EXEC = "06004205", "06004206"
ENQUEUE, ENSURE, CONC_ENQ, TRY_ENQ = "060041D0", "060041CF", "0600A23F", "0600A252"
RUN_UNSAFE, WIN_REQ = "06003FFB", "0600436B"
CREATE_WORK, SUBMIT_WORK, CLOSE_WORK, GET_THREAD = "06000073", "06000074", "06000075", "06003E71"
CAS_I4, XCHG_I4, WAIT_INVOKE, THROW_NULL = "06003DFD", "06003DF9", "060041F4", "06002473"

PUBLISH_SERVICE = (CORE, TRY_ENQ, "IL_0047", CAS_I4, CORE, CAS_I4,
                   "System.Threading.Interlocked::CompareExchange")
DEFERRED_DEFAULT = (CORE, ENQUEUE, "IL_006A", DEF_EXEC, CORE, DEF_EXEC,
                    "System.Threading.QueueUserWorkItemCallbackDefaultContext::Execute")
DEFERRED_CAPTURED = (CORE, ENQUEUE, "IL_006A", CAP_EXEC, CORE, CAP_EXEC,
                     "System.Threading.QueueUserWorkItemCallback::Execute")
DEFERRED_CALLS = ((DEFERRED_DEFAULT, PUBLISH_SERVICE), (DEFERRED_CAPTURED, PUBLISH_SERVICE))


def prepare(runtime, out, source):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    caller = out / "ThreadPoolQueue.dll"
    subprocess.run([dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
                    "/target:exe", "/langversion:14", "/out:" + str(caller),
                    *["/r:" + str(p) for p in sorted(ref.glob("*.dll"))], source],
                   cwd=out, timeout=120, check=True)
    config = {"runtimeOptions": {"tfm": "net10.0",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    reference = subprocess.check_output([dotnet, "exec", "--fx-version", "10.0.14", caller],
                                        cwd=out, timeout=90)
    (out / "reference.tsv").write_bytes(reference)
    require(reference.startswith(b"PASS callback"), "reference handshake")
    return caller, {name: INPUTS for name in NAMES}


def check_definitions(core):
    with closing(Image(core, CORE)) as image:
        bodies = {
            QUEUE_1: ("System.Threading.ThreadPool::QueueUserWorkItem", "00010212900c", "021428194200062a"),
            QUEUE_2: ("System.Threading.ThreadPool::QueueUserWorkItem", "00020212900c1c",
                      "022d071f2c287324000628ee3f00060a062c12066ff53f00062d0a02030673fd4100062b07020373054200060b7ef40d000407176fd0410006172a"),
            UNSAFE_2: ("System.Threading.ThreadPool::UnsafeQueueUserWorkItem", "00020212900c1c",
                       "022d071f2c2873240006020373054200060a7ef40d000406176fd0410006172a"),
            CAP_CTOR: ("System.Threading.QueueUserWorkItemCallback::.ctor", "20030112900c1c128f04",
                       "0228fc41000602037de30d000402047de40d000402057de50d00042a"),
            CAP_EXEC: ("System.Threading.QueueUserWorkItemCallback::Execute", "200001",
                       "0228fb410006027be50d00047ee60d00040f0028a10a002b2a"),
            CAP_CCTOR: ("System.Threading.QueueUserWorkItemCallback::.cctor", "000001",
                        "7ee70d0004fe060242000673d812000a80e60d00042a"),
            CLOS_CCTOR: ("System.Threading.QueueUserWorkItemCallback+<>c::.cctor", "000001",
                         "730142000680e70d00042a"),
            CLOS_SHIM: ("System.Threading.QueueUserWorkItemCallback+<>c::<.cctor>b__6_0", "200101129018",
                        "037be30d000403147de30d0004037be40d00046ff44100062a"),
            DEF_CTOR: ("System.Threading.QueueUserWorkItemCallbackDefaultContext::.ctor", "20020112900c1c",
                       "0228fc41000602037deb0d000402047dec0d00042a"),
            DEF_EXEC: ("System.Threading.QueueUserWorkItemCallbackDefaultContext::Execute", "200001",
                       "0228fb410006027beb0d000402147deb0d0004027bec0d00046ff44100062a"),
            RUN_UNSAFE: ("System.Threading.ExecutionContext::RunForThreadPoolUnsafe",
                         "10010301128f0415128364011e00101e00",
                         "28a93e0006027d9c0c0004026ff43f00062c07140228fe3f00060304712b00001b6f7500000a2a"),
        }
        for token, (name, sig, code) in bodies.items():
            method = image.method(token)
            require((method.full_name, method.signature.hex(), method.code.hex()) == (name, sig, code),
                    name + " original IL")
        imports = {}
        for rid in range(1, image.counts[28] + 1):
            flags, member, name, lib = image.row(28, rid)
            token = f"06{member >> 1:06X}"
            if member & 1 and token in (CREATE_WORK, SUBMIT_WORK, CLOSE_WORK, GET_THREAD):
                require(flags == 0x101 and token not in imports, "unexpected ThreadPool ImplMap")
                imports[token] = (image.string(name), image.string(image.row(26, lib)[0]))
        require(imports == {
            CREATE_WORK: ("CreateThreadpoolWork", "kernel32.dll"),
            SUBMIT_WORK: ("SubmitThreadpoolWork", "kernel32.dll"),
            CLOSE_WORK: ("CloseThreadpoolWork", "kernel32.dll"),
            GET_THREAD: ("ThreadNative_GetCurrentThread", "QCall"),
        }, "ThreadPool P/Invoke / QCall bindings")


def wrong_signatures(path, out):
    data = bytearray(path.read_bytes())
    mutated = set()
    with closing(Image(path, digest(path))) as app:
        for rid in range(1, app.counts[10] + 1):
            _, name, blob = app.row(10, rid)
            member = app.string(name)
            if member not in ("QueueUserWorkItem", "UnsafeQueueUserWorkItem"):
                continue
            sig = app.blob(blob)
            require(sig[0] == 0 and sig[2] == 2, "original Boolean return")
            offset = app.streams["#Blob"][0] + blob + 1
            data[offset + 2] = 8  # Int32 shares the I4 stack slot with Boolean.
            mutated.add((member, sig[1]))
    require(mutated == {("QueueUserWorkItem", 1), ("QueueUserWorkItem", 2), ("UnsafeQueueUserWorkItem", 2)},
            "incomplete ThreadPool signature mutation")
    copy = out / "wrong-signatures.dll"
    copy.write_bytes(data)
    return copy


def wrong_callback_type(path, out):
    data = bytearray(path.read_bytes())
    mutated = 0
    with closing(Image(path, digest(path))) as app:
        obj_rid = next(rid for rid in range(1, app.counts[1] + 1)
                       if app.string(app.row(1, rid)[1]) == "Object" and
                       app.string(app.row(1, rid)[2]) == "System")
        require(obj_rid < 32, "unexpected Object TypeRef RID")
        for rid in range(1, app.counts[10] + 1):
            _, name, blob = app.row(10, rid)
            if app.string(name) not in ("QueueUserWorkItem", "UnsafeQueueUserWorkItem"):
                continue
            sig = app.blob(blob)
            require(sig[3] == 0x12 and sig[4] < 0x80, "expected single-byte WaitCallback TypeRef")
            offset = app.streams["#Blob"][0] + blob + 1
            data[offset + 4] = obj_rid * 4 + 1
            mutated += 1
    require(mutated == 3, "expected 3 ThreadPool MemberRefs")
    copy = out / "wrong-callback-type.dll"
    copy.write_bytes(data)
    return copy


def check_trace(caller, raw, events):
    # First validate complete structural nesting and deferred-work pairing via linked_events.
    frames = list(parse_events(events, deferred_calls=DEFERRED_CALLS))
    app_sha = digest(caller)
    public_tokens = {QUEUE_1, QUEUE_2, UNSAFE_2}
    dispatch_counts = Counter()
    isolate_unsafe = 0
    with closing(Image(caller, app_sha)) as app:
        for i, row in enumerate(raw):
            owner, site, op, operand, entry, token = row
            if op != "28" or not operand.startswith("0A"):
                continue
            _, (name, sig, closed) = app.site(token, site, operand)
            if name not in ("QueueUserWorkItem", "UnsafeQueueUserWorkItem"):
                continue
            require(not closed and owner == app.method(token).full_name, "wrong ThreadPool caller")
            expected_target = UNSAFE_2 if name == "UnsafeQueueUserWorkItem" else (
                QUEUE_2 if sig.startswith("0002") else QUEUE_1)
            expected_name = "System.Threading.ThreadPool::" + name
            following = raw[i + 1]
            if entry == "Entry::Isolate" and name == "UnsafeQueueUserWorkItem":
                unwinds = (isolate_unsafe % 2) == 0
                isolate_unsafe += 1
            else:
                unwinds = entry in ("Entry::Null", "Entry::NullName")
            code = "20001" if unwinds else "20000"
            require(following == [expected_name, site, code, expected_target, entry, token],
                    f"wrong ThreadPool dispatch for {entry} {site}: {following}")
            dispatch_counts[entry, expected_target, code] += 1

    # Verify exact root-frame and nested-IL counts per entry across all 5 inputs.
    root_counts = Counter()
    nested_enters = Counter()
    service_counts = Counter()
    throw_counts = Counter()
    for frame in frames:
        require(isinstance(frame, LinkedFrame), "unexpected legacy row in ThreadPool managed.tsv")
        entry = frame.row[0]
        if frame.row[5] == CORE and frame.row[6] in (QUEUE_1, QUEUE_2, UNSAFE_2, DEF_EXEC, CAP_EXEC):
            root_counts[entry, frame.row[6], frame.outcome] += 1
        for ev in frame.events():
            if ev.event == "enter" and ev.row[5] == CORE:
                nested_enters[entry, ev.row[6]] += 1
            elif ev.event == "service" and ev.row[5] == CORE:
                service_counts[entry, ev.row[6]] += 1
            elif ev.event == "throw" and ev.row[5] == CORE:
                throw_counts[entry, ev.row[6]] += 1

    # Every public ThreadPool dispatch must match its managed root frame count.
    for (entry, token, code), count in dispatch_counts.items():
        outcome = "unwind" if code == "20001" else "return"
        require(root_counts[entry, token, outcome] == count,
                f"mismatch between dispatch and managed roots for {entry} {token} {outcome}")

    # Verify exact public call counts, deferred callback executions, cctor runs, and throws.
    expected_roots = {
        ("Entry::Single", QUEUE_1, "return"): 5,
        ("Entry::Single", DEF_EXEC, "return"): 5,
        ("Entry::Order", QUEUE_2, "return"): 5,
        ("Entry::Order", UNSAFE_2, "return"): 5,
        ("Entry::Order", QUEUE_1, "return"): 5,
        ("Entry::Order", DEF_EXEC, "return"): 15,
        ("Entry::Null", QUEUE_2, "unwind"): 5,
        ("Entry::NullName", QUEUE_1, "unwind"): 5,
        ("Entry::Drain", QUEUE_2, "return"): 5,
        ("Entry::Drain", DEF_EXEC, "return"): 5,
        ("Entry::Flow", QUEUE_1, "return"): 15,
        ("Entry::Flow", UNSAFE_2, "return"): 5,
        ("Entry::Flow", CAP_EXEC, "return"): 10,
        ("Entry::Flow", DEF_EXEC, "return"): 10,
        ("Entry::Orphan", QUEUE_2, "return"): 5,
        ("Entry::Orphan", DEF_EXEC, "return"): 5,
        ("Entry::Isolate", QUEUE_2, "return"): 10,
        ("Entry::Isolate", UNSAFE_2, "unwind"): 5,
        ("Entry::Isolate", UNSAFE_2, "return"): 5,
        ("Entry::Isolate", CAP_EXEC, "return"): 10,
        ("Entry::Isolate", DEF_EXEC, "return"): 5,
        ("Entry::Nested", QUEUE_2, "return"): 15,
        ("Entry::Nested", DEF_EXEC, "return"): 15,
        ("Entry::Wrap", QUEUE_2, "return"): 200,
        ("Entry::Wrap", DEF_EXEC, "return"): 200,
    }
    require(root_counts == expected_roots, f"wrong ThreadPool root counts: {dict(root_counts)}")

    # Captured-context .cctor runs lazily once per invocation (5 inputs -> 5 runs each in Flow & Isolate).
    for entry in ("Entry::Flow", "Entry::Isolate"):
        require(nested_enters[entry, CAP_CCTOR] == 5 and nested_enters[entry, CLOS_CCTOR] == 5,
                f"wrong lazy cctor count in {entry}")
        require(nested_enters[entry, RUN_UNSAFE] == 10 and nested_enters[entry, CLOS_SHIM] == 10,
                f"wrong captured context dispatch count in {entry}")

    # Every null callback throws through ThrowHelper.ThrowArgumentNullException with a real throw event.
    for entry in ("Entry::Null", "Entry::NullName", "Entry::Isolate"):
        require(throw_counts[entry, THROW_NULL] == 5, f"missing ThrowArgumentNullException throw in {entry}")

    # Every published work item ran ConcurrentQueueSegment.TryEnqueue + Interlocked.CompareExchange + WaitCallback.Invoke.
    total_callbacks = 5 + 15 + 5 + 20 + 5 + 15 + 15 + 200
    require(sum(v for (_, tok), v in service_counts.items() if tok == CAS_I4) == total_callbacks,
            "wrong ConcurrentQueue publication CAS total")
    require(sum(v for (_, tok), v in service_counts.items() if tok == WAIT_INVOKE) == total_callbacks,
            "wrong WaitCallback.Invoke service total")
    require(sum(v for (_, tok), v in service_counts.items() if tok == CREATE_WORK) == 40,
            "expected one CreateThreadpoolWork per invocation with queued work")
    require(sum(v for (_, tok), v in service_counts.items() if tok == SUBMIT_WORK) == 50,
            "wrong SubmitThreadpoolWork request total")
    return frames


def exercise(hosts, out, label, images, caller, selected, *, reject=False):
    results, raw, path = invoke(hosts, out, label, images, caller, selected)
    for name, values in selected.items():
        expected = answers(name, values, "reject" if reject else "linked")
        require([results[name, x] for x in INPUTS] == expected, f"{label} {name} status or sentinel")
    events = [line.split("\t") for line in path.read_text().splitlines()]
    if reject:
        require(not raw and not events, label + " dispatched before rejection")
    else:
        check_trace(caller, raw, events)
    print(label, len(results), "refused" if reject else "matched", flush=True)
    return raw, events


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "context", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE / "ThreadPoolQueue.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    hosts, runtime, out = args.hosts.resolve(), args.runtime.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    caller, selected = prepare(runtime, out, args.source.resolve())
    facade, core = framework(runtime)
    pool = runtime / "System.Threading.ThreadPool.dll"
    threading = runtime / "System.Threading.dll"
    require(digest(pool) == POOL, "ThreadPool facade")
    require(digest(threading) == THREADING, "Threading facade")
    check_definitions(core)
    images = [facade, core, pool, threading]
    if args.baseline:
        exercise(args.baseline.resolve(), out, "baseline", images, caller, selected, reject=True)
    normal = exercise(hosts, out, "linked", images, caller, selected)
    subprocess.run([args.context.resolve(), caller, *images], cwd=out, timeout=120, check=True)
    sample = {key: selected[key] for key in ("Single", "Order", "Null", "Isolate")}
    for label, deps, image in (
        ("standalone", [], caller),
        ("missing-core", [facade, pool, threading], caller),
        ("missing-pool", [facade, core, threading], caller),
        ("duplicate-core", [*images, core], caller),
        ("duplicate-pool", [*images, pool], caller),
        ("changed-core", [facade, changed(core, out), pool, threading], caller),
        ("changed-pool", [facade, core, changed(pool, out), threading], caller),
        ("wrong-signatures", images, wrong_signatures(caller, out)),
        ("wrong-callback-type", images, wrong_callback_type(caller, out)),
    ):
        exercise(hosts, out, label, deps, image, sample, reject=True)
    require(exercise(hosts, out, "reverse", images[::-1], caller, selected) == normal, "load order")
    require(exercise(hosts, out, "recovery", images, caller, selected) == normal, "post-refusal recovery")
    print(f"PASS ThreadPool callbacks, {len(normal[0])} dispatch and {len(normal[1])} managed events per order")


if __name__ == "__main__":
    main()
