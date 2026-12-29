"""TASK-044. .NET 10.0.14 x64 MemoryStream.GetBuffer and exception initialization.

python -B tests/compat/bcl_audit/memory_buffer.py --hosts HOSTS --runtime FX --out NEW --caller DLL
Pass --baseline-hosts FROZEN to replay the former VM path with the identical caller.
Compile MemoryStreamExposed.cs as an optimized net10.0 C# 14 executable.
"""
import argparse
from collections import defaultdict
from pathlib import Path
import subprocess
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from memory_slots import STREAM, VIRTUAL_CALLS
from migration import require

TARGET = STREAM + "GetBuffer"
TOKEN = "06009433"
PATHS = {
    "Sparse": "rr", "Expand": "rrrr", "Exposed": "rr",
    "Denied": "uur", "NoAccess": "u", "Null": "n",
}
NAMES = {
    TOKEN: TARGET,
    "0600236C": "System.SR::get_UnauthorizedAccess_MemStreamBuffer",
    "06001F56": "System.SR::GetResourceString",
    "06002A4B": "System.UnauthorizedAccessException::.ctor",
    "0600243E": "System.SystemException::.ctor",
    "060005AB": "System.Exception::.ctor", "060005AA": "System.Exception::.ctor",
    "060006ED": "System.Object::.ctor", "060005BC": "System.Exception::set_HResult",
}


def reference(out, caller):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    head, *metadata = proc.stderr.decode("utf-8").splitlines()
    module, mvid, token, sig, body = head.split("\t")
    require(digest(Path(module)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003"
            and token == TOKEN and sig == "20001D05", "wrong CoreLib or method")
    sites = defaultdict(list)
    for row in metadata:
        name, owner, pc, operand = row.split("\t")
        sites[name].append((owner, pc, operand))
    rows = [row.split("\t") for row in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(PATHS) and all(r[0] == "Entry" and len(r) == 7 for r in rows)
            and list(sites) == list(PATHS) and all(len(sites[n]) == len(p) for n, p in PATHS.items()),
            "incomplete oracle or call sites")
    expected = {n: tuple(map(int, values)) for _, n, *values in rows}
    require(expected["NoAccess"] == (50, 150, -50, 50, -50) and
            expected["Denied"] == tuple(((-2147024891 ^ 50) + 50000) ^ (x & 255) for x in INPUTS),
            "unexpected exception data")
    return expected, sites, bytes.fromhex(body)


def check_events(frame, path):
    rows = iter(frame.events())
    start = next(rows)
    require(start.row == frame.row and start.event == "enter", "missing GetBuffer entry")

    def emit(owner, pc, token, event, operand=None):
        row = next(rows)
        require(row.event == event and row.row == (frame.row[0], CORE, owner, "IL_" + pc, operand or token,
                                                    CORE, token, NAMES[token]), row)

    if path == "u":
        emit(TOKEN, "0008", "0600236C", "enter")
        emit("0600236C", "0005", "06001F56", "service")
        emit(TOKEN, "0008", "0600236C", "return")
        access, system, message, base, obj, setter = (
            "06002A4B", "0600243E", "060005AB", "060005AA", "060006ED", "060005BC")
        emit(TOKEN, "000D", access, "enter")
        emit(access, "000B", system, "enter")
        chain = ((system, "0002", message), (message, "0001", base), (base, "000C", obj))
        for edge in chain:
            emit(*edge, "enter")
        for edge in reversed(chain):
            emit(*edge, "return")
        emit(system, "000D", setter, "enter")
        emit(system, "000D", setter, "return")
        emit(access, "000B", system, "return")
        emit(access, "0016", setter, "enter")
        emit(access, "0016", setter, "return")
        emit(TOKEN, "000D", access, "return")
        emit(TOKEN, "0012", TOKEN, "throw", "00000000")
    end = next(rows)
    require(end.row == frame.row and end.event == ("unwind" if path == "u" else "return")
            and next(rows, None) is None, "incorrect GetBuffer exit")


def check_run(result, expected, sites, caller_hash, legacy=False):
    values, trace, frames = result
    if legacy:
        expected = {**expected, "NoAccess": tuple(v - 3 for v in expected["NoAccess"]),
                    "Denied": tuple(((-2147024891 ^ 47) + 47000) ^ (x & 255) for x in INPUTS)}
    require(all(values[n, x] == (v, 0) for n, vs in expected.items()
                for x, v in zip(INPUTS, vs, strict=True)), "result or side effect changed")
    calls = defaultdict(list)
    for name, pc, opcode, token, entry, owner in trace:
        if opcode == "6F" or int(opcode, 16) >= 0x10000:
            calls[entry, owner, pc].append((name, opcode, token))
    actual = iter(f for f in frames if f.row[7] == TARGET)
    for name, paths in PATHS.items():
        entry = "Entry::" + name
        for (owner, pc, operand), path in zip(sites[name], paths, strict=True):
            seq = [(entry, "6F", operand)]
            if path != "n":
                if legacy:
                    seq.append((entry, "100E2", "00000013"))
                else:
                    seq.append((TARGET, "20001" if path == "u" else "20000", TOKEN))
            require(calls[entry, owner, pc] == seq * len(INPUTS), f"unexpected dispatch {entry} {pc}")
        if legacy:
            continue
        for _ in INPUTS:
            for (owner, pc, operand), path in zip(sites[name], paths, strict=True):
                if path == "n":
                    continue
                frame = next(actual)
                require(frame.row == (entry, caller_hash, owner, pc, operand, CORE, TOKEN, TARGET), frame.row)
                check_events(frame, path)
    require(next(actual, None) is None, "unexpected GetBuffer entry")


def verify(hosts, runtime, out, caller, baseline):
    require(not out.is_relative_to(runtime), "use a separate output directory")
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    binaries = [h / name for h in (hosts, baseline) if h is not None
                for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    inputs = {p: digest(p) for p in [caller, *images, *binaries]}
    (out / "inputs.sha256").write_text(
        "".join(f"{sha}  {p.parent.name}/{p.name}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, body = reference(out, caller)

    def run(label, fx, methods=PATHS, executables=hosts):
        return capture(executables, fx, out, caller, label, methods, expected, virtual_calls=VIRTUAL_CALLS)

    if baseline:
        check_run(run("baseline", images, executables=baseline), expected, sites, inputs[caller], True)
    normal = run("normal", images)
    check_run(normal, expected, sites, inputs[caller])
    check_run(run("reverse", images[::-1]), expected, sites, inputs[caller])

    for label, fx in (("missing", images[:1]), ("duplicate", images + images[1:])):
        values, trace, frames = run(label, fx, ("Exposed", "NoAccess"))
        require(not trace and not frames and all(c == 5 for _, c in values.values()),
                label + " implementation did not fail closed")

    # Use private IL copies only in NovaCLR. The reference process has already exited.
    core = images[1].read_bytes()
    init = bytes.fromhex("0220524343E07DAE0200040228ED0600060220001513807DAF0200042A")
    for label, code, prior, replacement, status in (
            ("wrong-permission", body, "7B541E0004", "7B531E0004", 5),
            ("wrong-ctor", body, "734B2A0006", "73CE1A0006", 5),
            ("early-hresult", init, "7DAE020004", "7DAF020004", 3)):
        before, after = bytes.fromhex(prior), bytes.fromhex(replacement)
        require(core.count(code) == 1 and code.count(before) == 1 and len(before) == len(after), label)
        with tempfile.TemporaryDirectory(dir=out) as work:
            path = Path(work) / "System.Private.CoreLib.dll"
            path.write_bytes(core.replace(code, code.replace(before, after)))
            (out / (label + ".sha256")).write_text(digest(path) + "\n", encoding="ascii")
            values, trace, frames = run(label, [images[0], path], ("Exposed", "NoAccess"))
            require(not trace and not frames and all(c == status for _, c in values.values()),
                    label + " was not rejected before execution")
    require(normal == run("restored", images), "restored execution changed")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 30 rows, 65 virtual calls, 60 GetBuffer frames, 15 managed exceptions per order, "
          "growth, buffer identity, disposal, invalid images and recovery")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "caller"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline-hosts", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.caller.resolve(),
           args.baseline_hosts.resolve() if args.baseline_hosts else None)
