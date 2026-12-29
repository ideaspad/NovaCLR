"""TASK-037/038/054. Audit CancellationToken, CancellationTokenSource,
CancellationTokenRegistration, and OperationCanceledException via original
.NET 10.0.14 CoreLib IL on Windows x64.

python -B cancellation.py --runtime FX --hosts HOSTS --context cancellation_context.exe
                          --source CancellationCases.cs --out NEW [--baseline OLD_HOSTS]
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tests/compat/bcl_audit"), str(ROOT / "tools/compat/bcl_audit")]

from decimal_cases import CORE, IMAGES, INPUTS, answers, digest, invoke
from joint_pe import Image
from linked_events import LinkedEvent, LinkedFrame, parse_events
from migration import require
from scalar_cases import framework
from thread_id import changed

THREADING = "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad"
NAMES = (
    "NoneAndDefault",
    "SourceLifecycle",
    "ThrowAndTokenIdentity",
    "ExceptionConstructors",
    "DisposeAndPostDispose",
    "TryResetBehavior",
    "RegisterCallbacks",
    "CallbackExceptions",
    "LinkedSources",
    "HashAndIdentity",
)
# Entries that execute zero local CoreLib virtual/delegate overrides (empty virtual_calls)
DIRECT_ONLY = (
    "NoneAndDefault",
    "SourceLifecycle",
    "ThrowAndTokenIdentity",
    "ExceptionConstructors",
    "DisposeAndPostDispose",
    "HashAndIdentity",
)
# PE-verified local callvirt bindings inside CoreLib 10.0.14
VIRTUAL_CALLS = frozenset({
    (CORE, "06003FF7", "IL_0042", "06003FE8", CORE, "06003FC6",
     "System.Threading.CancellationTokenSource+CallbackNode+<>c::<ExecuteCallback>b__9_0"),
    (CORE, "06003E58", "IL_0002", "06004156", CORE, "06003FCA",
     "System.Threading.CancellationTokenSource+<>c::<ExecuteCallbackHandlers>b__36_0"),
    (CORE, "06003FA0", "IL_0002", "06003FA1", CORE, "06003FAE",
     "System.Threading.CancellationTokenSource+Linked1CancellationTokenSource::Dispose"),
    (CORE, "06003FA0", "IL_0002", "06003FA1", CORE, "06003FB0",
     "System.Threading.CancellationTokenSource+Linked2CancellationTokenSource::Dispose"),
})


def prepare(runtime, out, source):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    caller = out / "CancellationCases.dll"
    subprocess.run(
        [dotnet, csc, "/nologo", "/deterministic", "/optimize+", "/nostdlib+",
         "/target:exe", "/langversion:14", "/out:" + str(caller),
         *["/r:" + str(p) for p in sorted(ref.glob("*.dll"))], source],
        cwd=out, timeout=120, check=True,
    )
    config = {"runtimeOptions": {"tfm": "net10.0",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    reference = subprocess.check_output([dotnet, "exec", "--fx-version", "10.0.14", caller],
                                        cwd=out, timeout=90)
    (out / "reference.tsv").write_bytes(reference)
    rows = [line.split("\t") for line in reference.decode().splitlines()]
    require(tuple(row[:2] for row in rows) == tuple(["Entry", n] for n in NAMES), "reference rows")
    selected = {row[1]: tuple(map(int, row[2:])) for row in rows}
    require(all(values == INPUTS for values in selected.values()), "reference cancellation semantics")
    return caller, selected


def verify_definitions(core_path):
    with closing(Image(core_path, CORE)) as img:
        checks = {
            "06003F6B": ("System.Threading.CancellationToken::get_None", "0000118eb0", 0x0896),
            "06003F6C": ("System.Threading.CancellationToken::get_IsCancellationRequested", "200002", 0x0886),
            "06003F6D": ("System.Threading.CancellationToken::get_CanBeCanceled", "200002", 0x0886),
            "06003F70": ("System.Threading.CancellationToken::.ctor", "20010102", 0x1886),
            "06003F7B": ("System.Threading.CancellationToken::GetHashCode", "200008", 0x00C6),
            "06003F7E": ("System.Threading.CancellationToken::ThrowIfCancellationRequested", "200001", 0x0086),
            "06003F90": ("System.Threading.CancellationTokenSource::get_IsCancellationRequested", "200002", 0x0886),
            "06003F92": ("System.Threading.CancellationTokenSource::get_Token", "2000118eb0", 0x0886),
            "06003F94": ("System.Threading.CancellationTokenSource::.ctor", "200001", 0x1886),
            "06003F99": ("System.Threading.CancellationTokenSource::Cancel", "200001", 0x0086),
            "06003F9A": ("System.Threading.CancellationTokenSource::Cancel", "20010102", 0x0086),
            "06003F9F": ("System.Threading.CancellationTokenSource::TryReset", "200002", 0x0086),
            "06003FA0": ("System.Threading.CancellationTokenSource::Dispose", "200001", 0x01E6),
            "06003FA2": ("System.Threading.CancellationTokenSource::ThrowIfDisposed", "200001", 0x0081),
            "06003FA3": ("System.Threading.CancellationTokenSource::Register", "2004118eb81282201c128e50128f04", 0x0083),
            "06003FA5": ("System.Threading.CancellationTokenSource::TransitionToCancellationRequested", "200002", 0x0081),
            "06003FA6": ("System.Threading.CancellationTokenSource::ExecuteCallbackHandlers", "20010102", 0x0081),
            "06003FAC": ("System.Threading.CancellationTokenSource::.cctor", "000001", 0x1891),
            "06001C21": ("System.OperationCanceledException::get_CancellationToken", "2000118eb0", 0x0886),
            "06001C23": ("System.OperationCanceledException::.ctor", "200001", 0x1886),
            "06001C27": ("System.OperationCanceledException::.ctor", "2002010e118eb0", 0x1886),
        }
        for tok, (name, sig, flags) in checks.items():
            m = img.method(tok)
            require((m.full_name, m.signature.hex(), m.flags) == (name, sig, flags) and len(m.code) > 0,
                    f"CoreLib definition drift at {tok}")


def wrong_signature(path, out):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as app:
        hits = []
        for n in range(1, app.counts[10] + 1):
            _, name, sig = app.row(10, n)
            if app.string(name) == "get_CanBeCanceled":
                hits.append(sig)
        require(len(hits) == 1, "expected unique get_CanBeCanceled MemberRef")
        blob = hits[0]
        require(app.blob(blob).hex() == "200002", "original get_CanBeCanceled signature")
        data[app.streams["#Blob"][0] + blob + 3] = 5  # Byte instead of Boolean
    copy = out / "wrong-signature.dll"
    copy.write_bytes(data)
    return copy


def mutate_core_il(core_path, out):
    raw = core_path.read_bytes()
    with closing(Image(core_path, CORE)) as img:
        body = img.method("06003FA2").code  # ThrowIfDisposed
        require(raw.count(body) == 1, "ambiguous ThrowIfDisposed IL")
        mutated = bytearray(body)
        mutated[6] = 0x2D  # flip brfalse.s -> brtrue.s
        copy = out / "mutated-core.dll"
        copy.write_bytes(raw.replace(body, bytes(mutated), 1))
        return copy


def check_linked_trace(raw, managed_path):
    rows = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines() if line]
    frames = list(parse_events(rows, virtual_calls=VIRTUAL_CALLS))
    require(len(frames) > 0, "empty managed frames")

    # Verify direct-only entries also pass parse_events with EMPTY virtual_calls=()
    direct_rows = [r for r in rows if r[0].split("::")[1] in DIRECT_ONLY]
    direct_frames = list(parse_events(direct_rows))
    require(len(direct_frames) > 0, "empty direct frames")

    # Zero legacy native cancellation dispatch ops!
    disp_ops = Counter(r[2] for r in raw)
    # Only ParamName and ObjectName remain native. CallbackExceptions now
    # reads InnerExceptions.Count through two linked CoreLib getters.
    extra_tokens = Counter(r[3] for r in raw if r[2] == "10089")
    require(extra_tokens == {"0000000A": 5, "0000000C": 5},
            f"unexpected ExceptionExtra remaining: {dict(extra_tokens)}")
    getters = {
        "06000BFD": "System.AggregateException::get_InnerExceptions",
        "0600A1A6": "System.Collections.ObjectModel.ReadOnlyCollection`1::get_Count",
    }
    getter_calls = [(f.row[5], f.row[6], f.row[7], f.outcome) for f in frames
                    if isinstance(f, LinkedFrame) and f.row[0] == "Entry::CallbackExceptions"
                    and f.row[6] in getters]
    require(getter_calls == [(CORE, tok, name, "return") for tok, name in getters.items()] * len(INPUTS),
            f"unexpected linked InnerExceptions.Count calls: {getter_calls}")
    require(disp_ops["100A0"] == 0, f"legacy ExceptionEventCtor remaining: {disp_ops['100A0']}")
    require(disp_ops["100FE"] == 0, f"legacy Ambient remaining: {disp_ops['100FE']}")
    # Only InvalidOperationException..ctor (3 sites x 5 inputs = 15) should remain on 1001B
    require(disp_ops["1001B"] == 15, f"unexpected ExceptionCtor count: {disp_ops['1001B']}")

    # Inspect all events across all roots
    all_events = [ev for f in frames if isinstance(f, LinkedFrame) for ev in f.events()]
    entered = Counter(ev.row[6] for ev in all_events if ev.event == "enter")
    throws = Counter(ev.row[6] for ev in all_events if ev.event == "throw")
    callbacks = Counter(ev.event for ev in all_events if ev.event.startswith("callback"))
    cctors = Counter(ev.row[6] for ev in all_events if ev.event == "enter" and ev.row[4].startswith("04"))

    # Verify all core cancellation paths ran via CoreLib IL
    for tok in (
        "06003F6B", "06003F6C", "06003F6D", "06003F70", "06003F79", "06003F7B",
        "06003F7C", "06003F7D", "06003F7E", "06003F7F",
        "06003F71", "06003F72", "06003F73", "06003F76", "06003F78",
        "06003F84", "06003F85", "06003F86", "06003F87", "06003F88", "06003F89", "06003F8B", "06003F8C",
        "06003F90", "06003F92", "06003F94", "06003F99", "06003F9A", "06003F9F",
        "06003FA0", "06003FA1", "06003FA2", "06003FA3", "06003FA4", "06003FA5", "06003FA6",
        "06003FA7", "06003FA8", "06003FAB", "06003FAD", "06003FAE", "06003FAF", "06003FB0",
        "06003FB7", "06003FB8", "06003FB9", "06003FBA", "06003FC2", "06003FC3",
        "06001C21", "06001C23", "06001C24", "06001C25", "06001C26", "06001C27", "06001C28",
        "06002488", "060024BE", "06001BF1", "060005E8", "06000C99", "06000C9D", "06000BF3",
    ):
        require(entered[tok] > 0, f"missing CoreLib IL execution for {tok}")

    require(cctors["06003FAC"] > 0, "missing CTS::.cctor via 04xxxxxx")
    require(cctors["06003F80"] > 0, "missing CancellationToken+<>c::.cctor via 04xxxxxx")
    require(cctors["06003FB3"] > 0, "missing LinkedNCancellationTokenSource::.cctor via 04xxxxxx")
    require(throws["06003F7F"] == 15, f"expected 15 ThrowOperationCanceledException throws, got {throws['06003F7F']}")
    require(throws["06002488"] == 20, f"expected 20 ThrowObjectDisposedException throws, got {throws['06002488']}")
    require(throws["06000C9D"] == 5, f"expected 5 ArgumentNullException throws, got {throws['06000C9D']}")
    require(throws["06003FA6"] == 5, f"expected 5 AggregateException throws, got {throws['06003FA6']}")
    require(callbacks["callback"] > 0 and callbacks["callback-return"] > 0 and callbacks["callback-unwind"] == 10,
            f"unexpected callback counts: {dict(callbacks)}")
    return len(frames), len(all_events), dict(throws), dict(callbacks)


def exercise(hosts, out, label, images, caller, selected, *, reject=False):
    results, raw, managed_path = invoke(hosts, out, label, images, caller, selected)
    for name, values in selected.items():
        expected = answers(name, values, "reject" if reject else "linked")
        require([results[name, x] for x in INPUTS] == expected, f"{label} {name} status or sentinel mismatch")
    events = [line.split("\t") for line in managed_path.read_text(encoding="utf-8").splitlines() if line]
    if reject:
        require(not raw and not events, f"{label} dispatched before rejection")
    return results, raw, managed_path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "context", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE / "CancellationCases.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    hosts, runtime, out = args.hosts.resolve(), args.runtime.resolve(), args.out.resolve()
    out.mkdir(parents=True)

    caller, selected = prepare(runtime, out, args.source.resolve())
    facade, core = framework(runtime)
    threading = runtime / "System.Threading.dll"
    require(digest(threading) == THREADING, "System.Threading.dll digest drift")
    verify_definitions(core)
    images = [facade, core, threading]

    if args.baseline:
        res_b, raw_b, mgd_b = invoke(args.baseline.resolve(), out, "baseline", images, caller, selected)
        require([res_b["HashAndIdentity", x] for x in INPUTS] == [(~x, 0) for x in INPUTS],
                "expected baseline HashAndIdentity failure")
        mgd_names = {line.split("\t")[7] for line in mgd_b.read_text(encoding="utf-8").splitlines() if line}
        require(not any("Cancellation" in n or "OperationCanceled" in n for n in mgd_names),
                "unexpected baseline cancellation IL")

    _, raw_norm, mgd_norm = exercise(hosts, out, "linked", images, caller, selected)
    root_n, ev_n, throws, cbs = check_linked_trace(raw_norm, mgd_norm)
    norm_mgd_bytes = mgd_norm.read_bytes()

    # Native C ABI + typed VM recovery, budget/depth, GC roots, and verifier refusals
    subprocess.run([args.context.resolve(), caller, *images], cwd=out, timeout=120, check=True)

    # Reverse load order -> byte-identical dispatch and managed.tsv
    _, raw_rev, mgd_rev = exercise(hosts, out, "reverse", images[::-1], caller, selected)
    require(raw_rev == raw_norm and mgd_rev.read_bytes() == norm_mgd_bytes, "load-order drift")

    # Refusal matrix
    sample = {k: selected[k] for k in ("NoneAndDefault", "DisposeAndPostDispose", "RegisterCallbacks")}
    for label, deps, image in (
        ("missing-core", [facade, threading], caller),
        ("missing-runtime", [core, threading], caller),
        ("duplicate-core", [*images, core], caller),
        ("changed-core", [facade, changed(core, out), threading], caller),
        ("changed-runtime", [changed(facade, out), core, threading], caller),
        ("il-mutated-core", [facade, mutate_core_il(core, out), threading], caller),
        ("wrong-signature", images, wrong_signature(caller, out)),
    ):
        exercise(hosts, out, label, deps, image, sample, reject=True)

    # Standalone bare-load compatibility (no System.Runtime / CoreLib registered)
    standalone_set = {k: selected[k] for k in NAMES if k != "HashAndIdentity"}
    _, _, mgd_solo = exercise(hosts, out, "standalone", [], caller, standalone_set)
    require(mgd_solo.read_text(encoding="utf-8").strip() == "", "unexpected managed events in standalone")

    # Post-refusal restored check
    _, raw_rest, mgd_rest = exercise(hosts, out, "restored", images, caller, selected)
    require(raw_rest == raw_norm and mgd_rest.read_bytes() == norm_mgd_bytes, "restored drift")

    print(f"PASS CancellationCases: {len(NAMES) * len(INPUTS)} rows, {root_n} roots, {ev_n} events, "
          f"throws={throws}, callbacks={cbs}, reverse/standalone/refusal/recovery OK")


if __name__ == "__main__":
    main()
