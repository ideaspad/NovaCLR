"""TASK-030/038. Observe a ValueTask<int> failure at its real CoreLib throw opcode."""
import argparse
from collections import Counter
from pathlib import Path
import subprocess
import sys
import tempfile

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from linked_events import LinkedFrame
from memory_async_memory import VIRTUAL
from migration import require
from stream_fixture import caller_arguments, compile_caller

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "priority"))
from async_wait_events import verify_waits

NAME = "ValueTaskAwaitFault"
CASES = ("Closed", "Repeat", "Canceled", "Success", "Probe")
GET = "060083A0"
GET_NAME = "System.Runtime.CompilerServices.ValueTaskAwaiter`1::GetResult"
SLOW = {"Entry::Closed": ["fault"] * 5, "Entry::Repeat": ["fault", "observed"] * 5,
        "Entry::Canceled": ["canceled"] * 5}


def reference(caller, out):
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_bytes(proc.stderr)
    header, *info = proc.stderr.decode("utf-8").splitlines()
    path, mvid = header.split("\t")
    require(digest(Path(path)) == CORE and mvid == "47f87616-cc44-40db-91db-a39140060003", "CoreLib drift")
    bodies = {}
    for line in info[:4]:
        name, token, il = line.split("\t")
        bodies[token] = bytes.fromhex(il)
    require(tuple(bodies) == ("0600833D", "0600833E", "0600833F", "06008081"), "wrong CoreLib methods")
    require(bodies["0600833D"][10:15] == bytes.fromhex("283E830006") and
            bodies["0600833E"][46:51] == bytes.fromhex("283F830006") and
            bodies["0600833F"][0x3e:0x43] == bytes.fromhex("6F81800006") and
            bodies["0600833F"][0x26] == bodies["06008081"][0x17] == 0x7a, "wrong wait or throw sites")
    sites = [row.split("\t") for row in info[4:]]
    require([row[0] for row in sites] == list(CASES), "unexpected awaiter or getter site")
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows] == list(CASES) and all(r[0] == "Entry" and len(r) == 7 for r in rows),
            "oracle inventory")
    expectations = {name: tuple(map(int, values)) for _, name, *values in rows}
    require(expectations["Probe"] == tuple(INPUTS), "inline canary mismatch")
    for key, value in zip(CASES[:-1], (3, 4, 18, 1), strict=True):
        require(expectations[key] == tuple(value * 256 + (x & 255) for x in INPUTS), "oracle mismatch")
    return expectations, sites, bodies


def verify(hosts, runtime, out, source, caller):
    require(not out.is_relative_to(runtime), "choose a separate output directory")
    out.mkdir(parents=True)
    if caller is None:
        caller = compile_caller(out, NAME, source)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "framework drift")
    inputs = {p: digest(p) for p in (caller, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe")}
    (out / "inputs.sha256").write_text("".join(f"{sha}  {p}\n" for p, sha in inputs.items()), encoding="utf-8")
    expected, sites, bodies = reference(caller, out)

    def run(label, deps):
        data = capture(hosts, deps, out, caller, label, CASES, expected, virtual_calls=VIRTUAL)
        values, dispatch, frames = data
        require(all(values[key, x] == (wanted, 0) for key, row in expected.items()
                    for x, wanted in zip(INPUTS, row, strict=True)), f"{label} behavior mismatch")
        raw = (out / (label + ".managed.tsv")).read_text(encoding="utf-8").splitlines()
        verify_waits([line.split("\t") for line in raw], SLOW, virtual_calls=VIRTUAL)
        roots = Counter((f.row, f.outcome) for f in frames if isinstance(f, LinkedFrame) and f.row[6] == GET)
        for name, token, pc, operand in sites[:-1]:
            entry = "Entry::" + name
            calls = [(op, member) for _, loc, op, member, owner, target in dispatch
                     if (loc, owner, target) == (pc, entry, token)]
            require(calls == [("28", operand)] * len(INPUTS), f"{name} was substituted")
            row = (entry, inputs[caller], token, pc, operand, CORE, GET, GET_NAME)
            require(roots.pop((row, "return" if name == "Success" else "unwind"), 0) == len(INPUTS),
                    f"{name} GetResult root mismatch")
        require(not roots, "unexpected other GetResult frames")
        return data

    normal = run("normal", images)
    require(run("reverse", images[::-1]) == normal, "order-dependent failure handling")
    # The Handle... arm must bind the real ThrowForNonSuccess callee before
    # any caller IL runs. A same-width operand naming ValidateEnd is invalid.
    body = bodies["0600833E"]
    data = images[1].read_bytes()
    require(images[1].name == "System.Private.CoreLib.dll" and data.count(body) == 1, "ambiguous wait body")
    # Also replace the initial load with pop, leaving the task call without
    # an operand. Both cases must fail during binding at the same getter.
    require(body[0] == 2, "unknown wait prologue")
    for label, patch in (
        ("wrong_wait", body[:47] + bytes.fromhex("3D830006") + body[51:]),
        ("empty_stack", b"\x26" + body[1:]),
    ):
        with tempfile.TemporaryDirectory(dir=out) as work:
            bad = Path(work) / images[1].name
            bad.write_bytes(data.replace(body, patch))
            values, dispatch, frames = capture(hosts, [images[0], bad], out, caller, label, ("Probe",),
                                               expected, virtual_calls=VIRTUAL)
            require(not dispatch and not frames and all(code == 5 for _, code in values.values()),
                    "invalid Handle call entered execution")
            _, method, offset, _ = sites[-1]
            reason = f"0x{method} {offset}: unsupported linked value task read"
            for host in ("priority_plain", "bcl_audit_host"):
                require((out / f"{label}.{host}.log").read_text(encoding="utf-8").count(reason) == len(INPUTS),
                        "binder did not reject the altered Handle body at the getter site")
    require(run("restored", images) == normal, "restoration mismatch")
    require(all(digest(p) == sha for p, sha in inputs.items()), "input drift")
    print("PASS 20 direct reads + 5 inline canaries, 15 EDI throws, "
          "5 cancellation throws per run, 10 invalid bindings rejected")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    caller_arguments(parser, NAME)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.source.resolve(),
           args.caller.resolve() if args.caller else None)
