"""Verify original Thread.IsAlive, CurrentThread, ManagedThreadId and AppDomain.GetCurrentThreadId on Windows x64.

python -B thread_id.py --runtime FX --hosts HOSTS --context thread_id_context.exe
                       --source ThreadId.cs --out NEW [--baseline OLD_HOSTS]
Use the same NovaCLR library and headers for the context probe and both hosts.
"""
import argparse
from collections import Counter
from contextlib import closing
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from exit_code import service_opcode
from migration import ROOT, require
from scalar_cases import framework

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image

HERE = Path(__file__).resolve().parent
THREAD = "5e1c4834abd41d88f79872557c69d20502e2d220bde333870e31d1a1eb4eacd2"
DIRECT, WRAPPER, READER = "06000548", "06000C4C", "06003E64"
GETTER, INIT, CREATE, QCALL = "06003EA9", "06003E70", "060083B6", "06003E71"
THREAD_TYPE = "System.Threading.Thread::"
HANDLE_TYPE = "System.Runtime.CompilerServices.ObjectHandleOnStack::"
ALIVE, STATE, NATIVE, HANDLE, QUERY, KEEP = "06003E78", "06003E83", "06003E65", "06003E63", "06003E84", "060005E0"
NAMES = ("Direct", "Wrapped", "Match", "Nested", "ObjectId", "Twice", "Alive", "NullAlive", "NullAccess")


def prepare(runtime, out, source):
    sdk = runtime.parents[2]
    ref = sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dotnet = sdk / "dotnet.exe"
    caller = out / "ThreadId.dll"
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
    rows = [line.split("\t") for line in reference.decode().splitlines()]
    require(tuple(row[:2] for row in rows) == tuple(["Entry", name] for name in NAMES), "reference rows")
    selected = {row[1]: tuple(map(int, row[2:])) for row in rows}
    require(all(values == INPUTS for values in selected.values()), "reference thread semantics")
    return caller, selected


def check_definitions(core):
    with closing(Image(core, CORE)) as image:
        direct, wrapper, reader = (image.method(token) for token in (DIRECT, WRAPPER, READER))
        require((direct.full_name, direct.signature.hex(), direct.impl, direct.flags, direct.rva) ==
                ("System.Environment::get_CurrentManagedThreadId", "000008", 0x1000, 0x896, 0), "InternalCall")
        require((wrapper.full_name, wrapper.signature.hex(), wrapper.code.hex()) ==
                ("System.AppDomain::GetCurrentThreadId", "000008", "28480500062a"), "wrapper IL")
        require((reader.full_name, reader.signature.hex(), reader.code.hex()) ==
                ("System.Threading.Thread::get_ManagedThreadId", "200008", "027ba20c00042a"), "field reader IL")
        flags, name, blob = image.row(4, 0xCA2)
        require((flags, image.string(name), image.blob(blob).hex()) == (1, "_managedThreadId", "0608"),
                "Thread field")
        getter, init, create, native = (image.method(token) for token in (GETTER, INIT, CREATE, QCALL))
        require((getter.full_name, getter.signature.hex(), getter.code.hex()) ==
                (THREAD_TYPE + "get_CurrentThread", "0000128e5c", "7ea90c0004252d062628703e00062a"),
                "thread static read")
        require((init.full_name, init.signature.hex(), init.code.hex()) ==
                (THREAD_TYPE + "InitializeCurrentThread", "0000128e5c",
                 "140a120028750a002b28713e0006062580a90c00042a"), "thread initialization IL")
        flags, name, blob = image.row(4, 0xCA9)
        require((flags, image.string(name), image.blob(blob).hex()) == (0x11, "t_currentThread", "06128e5c"),
                "thread static field")
        require((create.full_name, create.signature.hex(), create.code.hex()) ==
                (HANDLE_TYPE + "Create", "100101119efc101e00", "02287d11002b73b58300062a"), "handle projection")
        require((native.full_name, native.signature.hex(), native.flags, native.impl, native.rva) ==
                (THREAD_TYPE + "GetCurrentThread", "000101119efc", 0x2091, 0x80, 0), "QCall")
        imports = [image.row(28, rid) for rid in range(1, image.counts[28] + 1)]
        require([(flags, image.string(name), image.string(image.row(26, lib)[0]))
                 for flags, member, name, lib in imports if member == (0x3E71 << 1 | 1)] ==
                [(0x101, "ThreadNative_GetCurrentThread", "QCall")], "Thread ImplMap")
        for token, method, signature, code in (
            (ALIVE, THREAD_TYPE + "get_IsAlive", "200002", "0228833e000620180100005f16fe012a"),
            (STATE, THREAD_TYPE + "get_ThreadState", "2000119048", "0228653e000628843e00060228e00500062a"),
            (NATIVE, THREAD_TYPE + "GetNativeHandle", "2000118e58",
             "027ba00c0004257e54050004330b28b720000673544200067a73633e00062a"),
            (HANDLE, "System.Threading.ThreadHandle::.ctor", "20010118", "02037d9b0c00042a"),
            (KEEP, "System.GC::KeepAlive", "0001011c", "2a"),
        ):
            definition = image.method(token)
            require((definition.full_name, definition.signature.hex(), definition.code.hex()) ==
                    (method, signature, code), method + " original IL")
        service = image.method(QUERY)
        require((service.full_name, service.signature.hex(), service.flags, service.impl, service.rva) ==
                (THREAD_TYPE + "GetThreadState", "000108118e58", 0x2091, 0x80, 0), "Thread state QCall")
        require([(flags, image.string(name), image.string(image.row(26, lib)[0]))
                 for flags, member, name, lib in imports if member == (0x3E84 << 1 | 1)] ==
                [(0x101, "ThreadNative_GetThreadState", "QCall")], "Thread state ImplMap")


def state_events(entry):
    def edge(parent, site, target, name):
        return [entry, CORE, parent, site, target, CORE, target, name]

    state = edge(ALIVE, "IL_0001", STATE, THREAD_TYPE + "get_ThreadState")
    native = edge(STATE, "IL_0001", NATIVE, THREAD_TYPE + "GetNativeHandle")
    handle = edge(NATIVE, "IL_0019", HANDLE, "System.Threading.ThreadHandle::.ctor")
    query = edge(STATE, "IL_0006", QUERY, THREAD_TYPE + "GetThreadState")
    keep = edge(STATE, "IL_000C", KEEP, "System.GC::KeepAlive")
    return [[*state, "enter"], [*native, "enter"], [*handle, "enter"], [*handle, "return"],
            [*native, "return"], [*query, "service"], [*keep, "enter"], [*keep, "return"], [*state, "return"]]


def check_trace(caller, raw, events):
    service = service_opcode("LinkedCurrentManagedThreadId")
    seen = Counter()
    expected = []
    with closing(Image(caller, digest(caller))) as image:
        for i, row in enumerate(raw):
            method, site, op, operand, entry, token = row
            if op not in ("28", "6F") or not operand.startswith("0A"):
                continue
            require(method == image.method(token).full_name, "wrong caller")
            _, (target, sig, closed) = image.site(token, site, operand)
            require(not closed, "unexpected specialization")
            if target == "Collect":
                require(entry == "Entry::Twice" and (op, sig) == ("28", "000001"), "Twice GC site")
                seen[target] += 1
                continue
            if entry == "Entry::NullAlive":
                require((target, op, sig) == ("get_IsAlive", "6F", "200002"), "null IsAlive receiver")
                seen["null_alive"] += 1
                continue
            if entry == "Entry::NullAccess":
                require(target == "get_ManagedThreadId" and op == "6F", "null receiver site")
                seen["null"] += 1
                continue
            following = raw[i + 1]
            if target == "get_CurrentManagedThreadId":
                require(op == "28" and sig == "000008" and
                        following == [method, site, service, DIRECT, entry, token], "direct InternalCall")
                seen[DIRECT] += 1
                continue
            if target == "get_CurrentThread":
                parent = image.row(10, int(operand[2:], 16))[0]
                require((parent & 7) == 1 and (op, sig) == ("28", "000012" + f"{(parent >> 3) * 4 + 1:02x}"),
                        "Thread self return")
                callee, name = GETTER, THREAD_TYPE + "get_CurrentThread"
            elif target == "get_IsAlive":
                require(entry in ("Entry::Twice", "Entry::Alive") and (op, sig) == ("6F", "200002"),
                        "IsAlive signature")
                callee, name = ALIVE, THREAD_TYPE + "get_IsAlive"
            elif target == "GetCurrentThreadId":
                require((op, sig) == ("28", "000008"), "wrapper signature")
                callee, name = WRAPPER, "System.AppDomain::GetCurrentThreadId"
            else:
                require((target, op, sig) == ("get_ManagedThreadId", "6F", "200008"), "reader signature")
                callee, name = READER, "System.Threading.Thread::get_ManagedThreadId"
            require(following == [name, site, "20000", callee, entry, token], "wrong managed dispatch")
            edge = [entry, image.sha, token, site, operand, CORE, callee, name]
            expected.append([*edge, "enter"])
            if callee == GETTER and not seen[GETTER]:
                # All rows use one context on one thread. Only its first read may enter the initializer.
                cold = [entry, CORE, GETTER, "IL_0009", INIT, CORE, INIT, THREAD_TYPE + "InitializeCurrentThread"]
                expected.append([*cold, "enter"])
                expected.append([entry, CORE, INIT, "IL_0004", "2B000A75", CORE, CREATE, HANDLE_TYPE + "Create", "service"])
                expected.append([entry, CORE, INIT, "IL_0009", QCALL, CORE, QCALL, THREAD_TYPE + "GetCurrentThread", "service"])
                expected.append([*cold, "return"])
            if callee == ALIVE:
                expected.extend(state_events(entry))
            if callee == WRAPPER:
                expected.append([entry, CORE, WRAPPER, "IL_0000", DIRECT, CORE, DIRECT,
                                 "System.Environment::get_CurrentManagedThreadId", "service"])
            expected.append([*edge, "return"])
            seen[callee] += 1
    require(seen == {DIRECT: 25, WRAPPER: 20, READER: 15, GETTER: 30, "null": 5,
                     "Collect": 5, ALIVE: 10, "null_alive": 5}, "dispatch totals")
    require(events == expected, "wrong image, call site, managed return, or VM service sequence")


def exercise(hosts, out, tag, images, caller, selected, *, reject=False, legacy=False):
    results, raw, managed = invoke(hosts, out, tag, images, caller, selected)
    for name, values in selected.items():
        expected = answers(name, values, "reject" if reject else "linked")
        require([results[name, x] for x in INPUTS] == expected, f"{tag} {name} result or sentinel")
    events = [line.split("\t") for line in managed.read_text().splitlines()]
    if reject:
        require(not raw and not events, tag + " dispatched before rejection")
    elif legacy:
        require(raw and not events, tag + " expected legacy dispatch")
    else:
        check_trace(caller, raw, events)
    print(tag, len(results), "refused" if reject else "matched", flush=True)
    return raw, events


def changed(path, out, signatures=False):
    data = bytearray(path.read_bytes())
    if signatures:
        targets = {"get_CurrentManagedThreadId", "GetCurrentThreadId", "get_ManagedThreadId"}
        with closing(Image(path, digest(path))) as image:
            for row in range(1, image.counts[10] + 1):
                _, name, sig = image.row(10, row)
                member = image.string(name)
                if member not in targets:
                    continue
                offset = image.streams["#Blob"][0] + sig
                require(data[offset] == 3 and image.blob(sig)[-1] == 8, "original Int32 return")
                data[offset + 3] = 2  # Boolean shares the I4 evaluation slot.
                targets.remove(member)
        require(not targets, "missing caller signatures")
    else:
        # Preserve all names, signatures and IL while changing the PE timestamp.
        data[int.from_bytes(data[60:64], "little") + 8] ^= 1
    copy = out / ("changed-" + path.name)
    copy.write_bytes(data)
    return copy


def wrong_alive_result(path, out):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as image:
        rows = [image.row(10, rid) for rid in range(1, image.counts[10] + 1)]
        _, _, sig = next(row for row in rows if image.string(row[1]) == "get_IsAlive")
        offset = image.streams["#Blob"][0] + sig
        require(data[offset] == 3 and image.blob(sig).hex() == "200002", "original Boolean return")
        data[offset + 3] = 5  # U1 also evaluates on the I4 stack.
    copy = out / ("wrong-alive-" + path.name)
    copy.write_bytes(data)
    return copy


def wrong_thread_result(path, out):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as image:
        # Swap only the return TypeRef. The MemberRef parent remains Thread.
        other = next(rid for rid in range(1, image.counts[1] + 1)
                     if image.string(image.row(1, rid)[1]) == "Object" and
                     image.string(image.row(1, rid)[2]) == "System")
        rows = [image.row(10, rid) for rid in range(1, image.counts[10] + 1)]
        parent, _, sig = next(row for row in rows if image.string(row[1]) == "get_CurrentThread")
        offset = image.streams["#Blob"][0] + sig
        require(data[offset] == 4 and other < 32 and parent >> 3 != other and
                image.blob(sig) == bytes([0, 0, 0x12, (parent >> 3) * 4 + 1]), "Thread return TypeRef")
        data[offset + 4] = other * 4 + 1
    copy = out / ("wrong-return-" + path.name)
    copy.write_bytes(data)
    return copy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "context", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--source", type=Path, default=HERE / "ThreadId.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    out, hosts, runtime = args.out.resolve(), args.hosts.resolve(), args.runtime.resolve()
    out.mkdir(parents=True)
    caller, selected = prepare(runtime, out, args.source.resolve())
    facade, core = framework(runtime)
    thread = runtime / "System.Threading.Thread.dll"
    require(digest(thread) == THREAD, "Thread facade")
    check_definitions(core)
    images = [facade, core, thread]
    if args.baseline:
        exercise(args.baseline.resolve(), out, "baseline", images, caller, selected, legacy=True)
    normal = exercise(hosts, out, "linked", images, caller, selected)
    exercise(hosts, out, "standalone", [], caller, selected, legacy=True)
    pair = {name: selected[name] for name in ("Direct", "Wrapped")}
    reader = {"ObjectId": selected["ObjectId"]}
    alive = {name: selected[name] for name in ("Twice", "Alive", "NullAlive")}
    current = reader | {"Twice": selected["Twice"], "Alive": selected["Alive"]}
    for tag, deps, app, rows in (
        ("missing-core", [facade, thread], caller, pair | current),
        ("missing-runtime", [core, thread], caller, pair),
        ("missing-thread", [facade, core], caller, current),
        ("duplicate-core", [*images, core], caller, pair | current),
        ("duplicate-thread", [*images, thread], caller, current),
        ("changed-core", [facade, changed(core, out), thread], caller, pair | current),
        ("changed-runtime", [changed(facade, out), core, thread], caller, pair),
        ("changed-thread", [facade, core, changed(thread, out)], caller, current),
        ("wrong-alive", images, wrong_alive_result(caller, out), alive),
        ("wrong-thread-result", images, wrong_thread_result(caller, out), current),
        ("wrong-signature", images, changed(caller, out, True), pair | reader),
    ):
        exercise(hosts, out, tag, deps, app, rows, reject=True)
    require(exercise(hosts, out, "reverse", images[::-1], caller, selected) == normal, "load order")
    subprocess.run([args.context.resolve(), caller, *images], cwd=out, check=True, timeout=120)
    print("PASS linked thread identity and IsAlive")


if __name__ == "__main__":
    main()
