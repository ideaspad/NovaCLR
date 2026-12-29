"""TASK-038/044. Audit Stream.Synchronized ReadAsync/WriteAsync(Memory<byte>/ReadOnlyMemory<byte>) on .NET 10.0.14 x64.

python -B tests/compat/bcl_audit/sync_buffer.py --hosts HOSTS --runtime FX --out NEW
Use --source for another SyncBuffer.cs location, --caller to reuse a Release DLL,
or --baseline-hosts to reproduce the pre-migration adapter failure on ClosedThrow/ReadOnlyThrow.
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
from sync_slots import SYNC, SYNC_CALLS
from sync_stream import THREADING

STREAM = "System.IO.Stream::"
MEMORY = "System.IO.MemoryStream::"
NULL_STREAM = "System.IO.Stream+NullStream::"
CLOSURE = "System.IO.Stream+<>c::"
RWT = "System.IO.Stream+ReadWriteTask::"
PROMISE = "System.Threading.Tasks.TaskFactory`1+FromAsyncTrimPromise`1::"
TASK = "System.Threading.Tasks.Task"

READ_MEM, WRITE_MEM = "06009122", "06009130"
READ_ARR, WRITE_ARR = "06009121", "0600912F"
MEM_READ, MEM_WRITE = "06009441", "0600944C"

BODIES = {
    READ_MEM: STREAM + "ReadAsync",
    WRITE_MEM: STREAM + "WriteAsync",
    READ_ARR: STREAM + "ReadAsync",
    WRITE_ARR: STREAM + "WriteAsync",
    "06009127": STREAM + "BeginEndReadAsync",
    "06009132": STREAM + "BeginEndWriteAsync",
    "060044C1": "System.Threading.Tasks.TaskFactory`1::FromAsyncTrim",
    "060044D7": PROMISE + ".ctor",
    "060044D8": PROMISE + "CompleteFromAsyncResult",
    "060044D9": PROMISE + "Complete",
    "060044DA": PROMISE + ".cctor",
    "0600917F": SYNC + "BeginRead",
    "06009180": SYNC + "EndRead",
    "06009186": SYNC + "BeginWrite",
    "06009187": SYNC + "EndWrite",
    "0600915C": NULL_STREAM + "BeginRead",
    "0600915D": NULL_STREAM + "EndRead",
    "0600915E": NULL_STREAM + "BeginWrite",
    "0600915F": NULL_STREAM + "EndWrite",
    "0600911D": STREAM + "BeginRead",
    "0600911E": STREAM + "BeginReadInternal",
    "0600911F": STREAM + "EndRead",
    "06009128": STREAM + "BeginWrite",
    "06009129": STREAM + "BeginWriteInternal",
    "0600912D": STREAM + "EndWrite",
    "0600912A": STREAM + "RunReadWriteTaskWhenReady",
    "0600912B": STREAM + "RunReadWriteTask",
    "0600912C": STREAM + "FinishTrackingAsyncOperation",
    "0600914B": RWT + "ClearBeginState",
    "0600914C": RWT + ".ctor",
    "0600914D": RWT + "InvokeAsyncCallback",
    "0600914E": RWT + "System.Threading.Tasks.ITaskCompletionAction.Invoke",
    "0600918F": CLOSURE + "<BeginReadInternal>b__41_0",
    "06009190": CLOSURE + "<BeginEndReadAsync>b__50_0",
    "06009191": CLOSURE + "<BeginEndReadAsync>b__50_1",
    "06009192": CLOSURE + "<BeginWriteInternal>b__53_0",
    "06009193": CLOSURE + "<RunReadWriteTaskWhenReady>b__54_0",
    "06009194": CLOSURE + "<BeginEndWriteAsync>b__63_0",
    "06009195": CLOSURE + "<BeginEndWriteAsync>b__63_1",
    "06002482": "System.ThrowHelper::ThrowNotSupportedException_UnreadableStream",
    "06002483": "System.ThrowHelper::ThrowNotSupportedException_UnwritableStream",
}

CALLS = VIRTUAL | SYNC_CALLS | {
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "0600911E", "IL_0009", "06009103", CORE, "0600942A", MEMORY + "get_CanRead"),
    (CORE, "06009129", "IL_0009", "06009104", CORE, "0600942C", MEMORY + "get_CanWrite"),
    (CORE, "0600914C", "IL_0057", "06004595", CORE, "0600914E", RWT + "System.Threading.Tasks.ITaskCompletionAction.Invoke"),
    (CORE, "0600914D", "IL_0015", "06000D07", CORE, "060044D8", PROMISE + "CompleteFromAsyncResult"),
    (CORE, "0600914E", "IL_0018", "06000D07", CORE, "060044D8", PROMISE + "CompleteFromAsyncResult"),
    (CORE, "0600914E", "IL_0053", "06003FF7", CORE, "0600914D", RWT + "InvokeAsyncCallback"),
    (CORE, "0600917F", "IL_0045", "0600911D", CORE, "0600915C", NULL_STREAM + "BeginRead"),
    (CORE, "06009180", "IL_0022", "0600911F", CORE, "0600915D", NULL_STREAM + "EndRead"),
    (CORE, "06009186", "IL_0045", "06009128", CORE, "0600915E", NULL_STREAM + "BeginWrite"),
    (CORE, "06009187", "IL_0022", "0600912D", CORE, "0600915F", NULL_STREAM + "EndWrite"),
    (CORE, "0600918F", "IL_0023", "06009135", CORE, "0600943E", MEMORY + "Read"),
    (CORE, "06009190", "IL_0016", "0600911D", CORE, "0600917F", SYNC + "BeginRead"),
    (CORE, "06009191", "IL_0002", "0600911F", CORE, "06009180", SYNC + "EndRead"),
    (CORE, "06009192", "IL_0023", "0600913C", CORE, "06009449", MEMORY + "Write"),
    (CORE, "06009194", "IL_0016", "06009128", CORE, "06009186", SYNC + "BeginWrite"),
    (CORE, "06009195", "IL_0002", "0600912D", CORE, "06009187", SYNC + "EndWrite"),
    (CORE, MEM_READ, "IL_0045", "06009135", CORE, "0600943E", MEMORY + "Read"),
    (CORE, MEM_WRITE, "IL_0031", "0600913C", CORE, "06009449", MEMORY + "Write"),
}

WORK_CTOR = (CORE, "0600914C", "IL_000A", "0A001C7F", CORE, "06004464", TASK + "`1::.ctor")
CONTINUE = (CORE, "0600912A", "IL_0043", "06004585", CORE, "06004585", TASK + "::ContinueWith")
ADD_COMPLETION = (CORE, "0600914C", "IL_0057", "06004595", CORE, "06004595", TASK + "::AddCompletionAction")

DEFERRED = (
    ((CORE, "0600911E", "IL_0042", "0600918F", CORE, "0600918F", CLOSURE + "<BeginReadInternal>b__41_0"), WORK_CTOR),
    ((CORE, "06009129", "IL_0042", "06009192", CORE, "06009192", CLOSURE + "<BeginWriteInternal>b__53_0"), WORK_CTOR),
    ((CORE, "0600912A", "IL_001E", "06009193", CORE, "06009193", CLOSURE + "<RunReadWriteTaskWhenReady>b__54_0"), CONTINUE),
    ((CORE, "0600914C", "IL_0057", "06004595", CORE, "0600914E", RWT + "System.Threading.Tasks.ITaskCompletionAction.Invoke"), ADD_COMPLETION),
)

METHODS = (
    "CancelRead", "CancelWrite", "ClosedCancel", "NullCancel",
    "ReadSlice", "WriteSlice", "Sink", "Empty",
    "ClosedThrow", "ReadOnlyThrow", "FixedFault", "TwoPending",
    "Awaited", "Alternate", "FinalDrain",
)

# Expected ReadAsync/WriteAsync dispatch outcomes per method per input.
DISPATCH_EXPECT = {
    "CancelRead":    [(STREAM + "ReadAsync", "20000", READ_MEM)],
    "CancelWrite":   [(STREAM + "WriteAsync", "20000", WRITE_MEM)],
    "ClosedCancel":  [(STREAM + "ReadAsync", "20000", READ_MEM), (STREAM + "WriteAsync", "20000", WRITE_MEM)],
    "NullCancel":    [(STREAM + "ReadAsync", "20000", READ_MEM), (STREAM + "WriteAsync", "20000", WRITE_MEM)],
    "ReadSlice":     [(STREAM + "ReadAsync", "20000", READ_MEM)],
    "WriteSlice":    [(STREAM + "WriteAsync", "20000", WRITE_MEM)],
    "Sink":          [(STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "Empty":         [(STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "ClosedThrow":   [(STREAM + "ReadAsync", "20001", READ_MEM), (STREAM + "WriteAsync", "20001", WRITE_MEM),
                      (STREAM + "ReadAsync", "20000", READ_MEM)],
    "ReadOnlyThrow": [(STREAM + "WriteAsync", "20001", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "FixedFault":    [(STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "TwoPending":    [(STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "WriteAsync", "20000", WRITE_MEM),
                      (STREAM + "ReadAsync", "20000", READ_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "Awaited":       [(STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "Alternate":     [(MEMORY + "WriteAsync", "20000", MEM_WRITE), (MEMORY + "ReadAsync", "20000", MEM_READ),
                      (STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM),
                      (STREAM + "WriteAsync", "20000", WRITE_MEM), (STREAM + "ReadAsync", "20000", READ_MEM)],
    "FinalDrain":    [(STREAM + "WriteAsync", "20000", WRITE_MEM)],
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          check=True, capture_output=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *records = proc.stderr.decode("utf-8").splitlines()
    module, mvid = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    bodies, inherited, sites = {}, {}, defaultdict(list)
    for record in records:
        kind, *rest = record.split("\t")
        if kind == "body":
            name, token, data = rest
            require(token not in bodies and BODIES[token] == name, "unexpected IL body: " + token)
            bodies[token] = bytes.fromhex(data)
        elif kind == "inherited":
            name, arity, token = rest
            inherited[name, arity] = token
        elif kind == "site":
            name, owner, pc, member, token = rest
            require(token in (READ_MEM, WRITE_MEM), "unexpected stream site: " + token)
            sites[name].append((owner, pc, member, token))
        else:
            require(False, "unexpected stderr record: " + record)
    require(inherited == {
        ("ReadAsync", "2"): READ_MEM, ("ReadAsync", "3"): "06009120", ("ReadAsync", "4"): READ_ARR,
        ("WriteAsync", "2"): WRITE_MEM, ("WriteAsync", "3"): "0600912E", ("WriteAsync", "4"): WRITE_ARR,
    } and bodies.keys() == BODIES.keys(), "wrong inherited Stream slots or bodies")
    require(list(sites) == list(METHODS), "missing ReadAsync/WriteAsync sites")
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(METHODS) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "wrong stream oracle")
    expected = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(all(row == tuple(x & 255 for x in INPUTS) for row in expected.values()), "reference failure")
    return expected, sites, bodies


def check_run(result, expected, sites, caller_hash):
    values, dispatch, frames = result
    require(all(values[name, x] == (v, 0) for name, row in expected.items()
                for x, v in zip(INPUTS, row, strict=True)), "wrong SyncBuffer return or status")
    require(not any(op == "100E2" and token in ("001A04B1", "001A04B2")
                    for _, _, op, token, _, _ in dispatch),
            "legacy 100E2 001A04B1/001A04B2 fallback observed")

    # Verify exact dispatch table per entry for ReadAsync / WriteAsync.
    per_entry_disp = defaultdict(list)
    for method, _, op, token, entry, _ in dispatch:
        if method in (STREAM + "ReadAsync", STREAM + "WriteAsync", MEMORY + "ReadAsync", MEMORY + "WriteAsync"):
            per_entry_disp[entry].append((method, op, token))
    for name, spec in DISPATCH_EXPECT.items():
        require(per_entry_disp["Entry::" + name] == spec * len(INPUTS),
                "unexpected ReadAsync/WriteAsync dispatch for " + name)

    # Collect per-entry managed IL event statistics from parse_events-verified trees.
    per_entry_events = defaultdict(Counter)
    per_entry_services = defaultdict(Counter)
    total_events = 0
    for frame in frames:
        require(isinstance(frame, LinkedFrame), "unexpected legacy row in managed.tsv")
        entry = frame.row[0]
        for ev in frame.events():
            total_events += 1
            if ev.event in ("enter", "return", "unwind", "throw"):
                per_entry_events[entry][ev.row[6], ev.event] += 1
            elif ev.event == "service":
                per_entry_services[entry][ev.row[6]] += 1

    n = len(INPUTS)
    # 1. Canceled paths hit FromCanceled inside 06009121/0600912F, never BeginEnd*.
    for name, slot in (("CancelRead", READ_ARR), ("CancelWrite", WRITE_ARR)):
        ev = per_entry_events["Entry::" + name]
        require(ev[slot, "return"] == n and ev["06009127", "enter"] == 0 and ev["06009132", "enter"] == 0,
                "canceled path entered BeginEnd in " + name)
    for name in ("ClosedCancel", "NullCancel"):
        ev = per_entry_events["Entry::" + name]
        require(ev[READ_ARR, "return"] == n and ev[WRITE_ARR, "return"] == n and
                ev["06009127", "enter"] == 0 and ev["06009132", "enter"] == 0,
                "canceled dual path entered BeginEnd in " + name)

    # 2. SyncMemory positive paths execute full APM + Monitor + ReadWriteTask + completion IL.
    for name, is_read in (("ReadSlice", True), ("WriteSlice", False)):
        ev = per_entry_events["Entry::" + name]
        svc = per_entry_services["Entry::" + name]
        require(ev["06009127" if is_read else "06009132", "return"] == n and
                ev["060044C1", "return"] == n and
                ev["0600917F" if is_read else "06009186", "return"] == n and
                ev["06009180" if is_read else "06009187", "return"] == n and
                ev["06003E36", "return"] == 2 * n and ev["06003E3B", "return"] == 2 * n and
                ev["0600918F" if is_read else "06009192", "return"] == n and
                ev["0600943E" if is_read else "06009449", "return"] == n and
                ev["0600914E", "return"] == n and ev["060044D8", "return"] == n and
                ev["060044D9", "return"] == n and ev["0600912C", "return"] == n and
                svc["06004141"] == n and svc["0600414B"] == n,
                "incomplete SyncMemory APM trace in " + name)

    # 3. SyncNull completes synchronously via NullStream + TaskToAsyncResult without ReadWriteTask.
    ev = per_entry_events["Entry::Sink"]
    svc = per_entry_services["Entry::Sink"]
    require(ev["0600915C", "return"] == n and ev["0600915D", "return"] == n and
            ev["0600915E", "return"] == n and ev["0600915F", "return"] == n and
            ev["06003E36", "return"] == 4 * n and ev["06003E3B", "return"] == 4 * n and
            ev["0600914C", "enter"] == 0 and svc["060047AD"] == 2 * n and
            svc["060047AE"] == n and svc["060047AF"] == n,
            "wrong SyncNull synchronous APM trace in Sink")

    # 4. Synchronous throws unwind SyncStream Monitor.Exit before returning from ReadAsync/WriteAsync.
    ev = per_entry_events["Entry::ClosedThrow"]
    require(ev["06002482", "unwind"] == n and ev["06002483", "unwind"] == n and
            ev["0600917F", "unwind"] == n and ev["06009186", "unwind"] == n and
            ev["06003E36", "return"] == 4 * n and ev["06003E3B", "return"] == 4 * n and
            ev[READ_MEM, "unwind"] == n and ev[WRITE_MEM, "unwind"] == n and
            ev[READ_MEM, "return"] == n,
            "wrong synchronous ClosedThrow unwind or Monitor.Exit count")
    ev = per_entry_events["Entry::ReadOnlyThrow"]
    require(ev["06002483", "unwind"] == n and ev["06009186", "unwind"] == n and
            ev[WRITE_MEM, "unwind"] == n and ev["06003E36", "return"] == 3 * n and
            ev["06003E3B", "return"] == 3 * n,
            "wrong synchronous ReadOnlyThrow unwind or Monitor.Exit count")

    # 5. Asynchronous FixedFault faults inside MemoryStream.Write, unwinds EndWrite & SyncEndWrite,
    #    releases semaphore, exits Monitor, and completes FromAsyncTrimPromise via TrySetException.
    ev = per_entry_events["Entry::FixedFault"]
    svc = per_entry_services["Entry::FixedFault"]
    require(ev[WRITE_MEM, "return"] == n and ev["06009449", "unwind"] == n and
            ev["06009192", "unwind"] == n and ev["0600912D", "unwind"] == n and
            ev["06009187", "unwind"] == n and ev["0600912C", "return"] == 2 * n and
            ev["060044D9", "return"] == 2 * n and svc["06004574"] == n and
            ev["06003E36", "return"] == 4 * n and ev["06003E3B", "return"] == 4 * n,
            "wrong asynchronous FixedFault unwind/TrySetException trace")

    # 6. Contended TwoPending triggers ContinueWith (<RunReadWriteTaskWhenReady>b__54_0) for both write & read.
    ev = per_entry_events["Entry::TwoPending"]
    svc = per_entry_services["Entry::TwoPending"]
    require(ev["06009193", "return"] == 2 * n and svc["06004585"] == 2 * n and
            ev["0600912B", "return"] == 4 * n and ev["0600912C", "return"] == 4 * n,
            "missing contended SemaphoreSlim continuation in TwoPending")

    # 7. Awaited suspends and resumes both async MoveNext state machines cleanly.
    for helper in ("AfterWrite", "AfterRead"):
        continuation = [token for method, _, op, token, entry, _ in dispatch
                        if entry == "Entry::Awaited" and helper in method and
                        method.endswith("::MoveNext") and op == "100DC"]
        require(continuation == ["00000008", "00000009", "0000000A", "00000011", "0000000B", "0000000E"] * n,
                "missing async suspension/resumption in " + helper)

    # 8. Alternate routes direct MemoryStream, SyncMemory, and SyncNull at the same call sites.
    ev = per_entry_events["Entry::Alternate"]
    require(ev[MEM_WRITE, "return"] == n and ev[MEM_READ, "return"] == n and
            ev[WRITE_MEM, "return"] == 2 * n and ev[READ_MEM, "return"] == 2 * n and
            ev["0600915C", "return"] == n and ev["0600915E", "return"] == n and
            ev["0600914E", "return"] == 2 * n,
            "wrong Alternate route coexistence")

    # 9. FinalDrain runs the unawaited ReadWriteTask and completion at invocation exit.
    ev = per_entry_events["Entry::FinalDrain"]
    require(ev[WRITE_MEM, "return"] == n and ev["06009192", "return"] == n and
            ev["0600914E", "return"] == n and ev["0600912C", "return"] == n,
            "FinalDrain did not drain pending SyncStream WriteAsync")

    return Counter({
        "frames": len(frames),
        "events": total_events,
        "sync_read_ok": sum(ev[READ_MEM, "return"] for ev in per_entry_events.values()),
        "sync_write_ok": sum(ev[WRITE_MEM, "return"] for ev in per_entry_events.values()),
        "sync_unwinds": sum(ev[READ_MEM, "unwind"] + ev[WRITE_MEM, "unwind"] for ev in per_entry_events.values()),
        "rwt_completions": sum(ev["0600914E", "return"] for ev in per_entry_events.values()),
        "semaphore_conts": sum(ev["06009193", "return"] for ev in per_entry_events.values()),
    })


def verify(hosts, runtime, out, caller, baseline, source):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    manifest = {**IMAGES, "System.Threading.dll": THREADING}
    images = [runtime / name for name in manifest]
    require(all(digest(p) == manifest[p.name] for p in images), "framework drift")
    if caller is None:
        caller = compile_caller(out, "SyncBuffer", source)
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    if baseline:
        for name in ("priority_plain.exe", "bcl_audit_host.exe"):
            inputs[baseline / name] = digest(baseline / name)
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p.name}\n" for p, sha in inputs.items()), encoding="ascii")
    expected, sites, bodies = reference(out, caller)

    def run(label, fx, methods=METHODS, binaries=hosts):
        return capture(binaries, fx, out, caller, label, methods, expected,
                       virtual_calls=CALLS, deferred_calls=DEFERRED)

    if baseline:
        bvals, bdisp, _ = capture(baseline, images, out, caller, "baseline", METHODS, expected,
                                  virtual_calls=CALLS, deferred_calls=DEFERRED)
        require(all(bvals["ClosedThrow", x] == (-14, 0) for x in INPUTS) and
                all(bvals["ReadOnlyThrow", x] == (-17, 0) for x in INPUTS) and
                any(op == "100E2" and tok in ("001A04B1", "001A04B2") for _, _, op, tok, _, _ in bdisp),
                "baseline did not reproduce pre-migration legacy adapter failure")
        print("baseline reproduced ClosedThrow=-14, ReadOnlyThrow=-17 via legacy 100E2", flush=True)

    normal = run("normal", images)
    counts = check_run(normal, expected, sites, inputs[caller])
    rev = run("reverse", images[::-1])
    require(check_run(rev, expected, sites, inputs[caller]) == counts, "load-order drift")

    for label, fx in (("absent", []), ("facade", [images[0]]), ("duplicate", images + [images[1]])):
        values, calls, frames = run(label, fx, ("ReadSlice",))
        require(not calls and not frames and all(code == 5 for _, code in values.values()),
                "expected pre-execution refusal for " + label)

    core = images[1].read_bytes()
    # Alter temporary CoreLib copies only; never touch runtime images.
    mutations = (
        ("pool_branch", READ_MEM, "2C22", "2D22", "ReadSlice"),
        ("override_check", "06009127", "2800910006", "2801910006", "ReadSlice"),
        ("begin_cache", "06009127", "80441D0004", "80451D0004", "ReadSlice"),
        ("sync_begin_exit", "0600917F", "082C0607", "082D0607", "ReadSlice"),
        ("sync_end_exit", "06009187", "072C0606", "072D0606", "WriteSlice"),
        ("promise_cctor", "060044DA", "80B513000A", "80B013000A", "ReadSlice"),
        ("promise_complete", "060044D9", "0E042C0A", "0E042D0A", "ReadSlice"),
        ("rwt_completion", "0600914C", "0202162895450006", "0202172895450006", "ReadSlice"),
        ("ready_flags", "0600912A", "2000000800", "2000000000", "ReadSlice"),
        ("release_endcalled", "0600912C", "03177D281D0004", "03167D281D0004", "ReadSlice"),
    )
    for label, token, before, after, case in mutations:
        body, old, new = bodies[token], bytes.fromhex(before), bytes.fromhex(after)
        require(core.count(body) == 1 and body.count(old) == 1, "ambiguous IL mutation: " + label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            modified = Path(work) / images[1].name
            modified.write_bytes(core.replace(body, body.replace(old, new, 1), 1))
            values, calls, frames = run(label, [images[0], modified, images[2]], (case,))
            require(not calls and not frames and all(code == 5 for _, code in values.values()),
                    "expected pre-execution refusal for mutation " + label)

    require(run("restored", images) == normal, "restored execution drift")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print(f"PASS {len(expected) * len(INPUTS)} rows, {dict(counts)}, {len(mutations)} mutations + 3 load refusals + recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, "SyncBuffer")
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.caller.resolve() if args.caller else None,
           args.baseline_hosts.resolve() if args.baseline_hosts else None, args.source.resolve())
