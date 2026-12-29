"""Run ordered, same-context invocations on the plain, trace and optional audit hosts."""
import argparse
from pathlib import Path
import tempfile

from deferred_trace import check_trace
from fixture import DLL, INPUTS, digest, prepare, require, run
from rejections import reject, scenarios, variants


INVALID = {
    "task-source": (5, "IL_0018", "unsupported typed slot"),
    "task-result": (5, "IL_0052", "unsupported typed slot"),
    "value-kind": (5, "IL_006B", "unsupported typed slot"),
    "wrong-store": (3, "IL_0018", "operand type mismatch"),
    "invalid-address": (5, "IL_0000", "unsupported scalar locals"),
}


def check_diagnostic(data, error, bad):
    if bad is None:
        require(not error, f"Unexpected diagnostics {error}")
        return
    name, status, offset, reason = bad
    token = data.tokens["Deferred::" + name]
    expected = []
    for x in INPUTS:
        expected.append(f"Deferred::{name} input={x} expected=0 actual=-2147483648 status={status}")
        expected.append(f"  invoke: 0x{token} {offset}: {reason} [{DLL}!Deferred.{name}]")
    require(error == expected, f"Unexpected refusal, altered output sentinel or incorrect diagnostic for {name}: {error}")


def replay(folder, data, hosts, cases, bad=None, skip=None, image=None):
    folder.mkdir()
    (folder / DLL).write_bytes(image if image is not None else data.image)
    (folder / "cases.tsv").write_text("".join("\t".join(row) + "\n" for row in cases), encoding="ascii")
    expected = [f"PASS Deferred::{row[1]} 5" for row in cases if not bad or row[1] != bad[0]]
    expected.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * 5} exceptions=0")
    canonical = None
    for mode, exe in hosts:
        trace = folder / (mode + ".tsv")
        cmd = [exe, DLL, "cases.tsv", trace.name]
        if mode == "audit":
            cmd.append("managed.tsv")
        out, err = run(folder, mode, cmd, status=1 if bad else 0)
        check_diagnostic(data, err, bad)
        require(out == expected, f"Incorrect results or missing recovery for {folder.name} on {mode}: {out}")
        visible = check_trace(data, trace, mode, cases, skip)
        if mode == "audit":
            require(not (folder / "managed.tsv").read_bytes(), "Unexpected external method events")
            require(visible == canonical, f"Ordinary IL traces disagree for {folder.name}")
        if mode == "trace":
            canonical = visible
    return len(canonical)


def verify(work, hosts, cached=None, embedded=None):
    data = prepare(work, cached)
    print(f"AsyncDeferred.dll SHA256 {digest(work / DLL)}", flush=True)
    main = replay(work / "ordered", data, hosts, data.cases)
    refusals = recovery = extra = 0
    for name, cases, offset, reason in scenarios(data):
        skipped = name if name == "ForbiddenThread" else None
        extra += replay(work / name, data, hosts, cases, (name, 5, offset, reason), skipped)
        refusals += len(INPUTS)
        recovery += (len(cases) - 1 - [r[1] for r in cases].index(name)) * len(INPUTS)
    changed = set()
    for label, method, image in variants(data):
        changed.add(label)
        cases = [reject(method), data.cases[-1]]
        extra += replay(work / label, data, hosts, cases, (method, *INVALID[label]), method, image)
        recovery += len(INPUTS)
    require(changed == set(INVALID), "Missing malformed-image probe")
    if embedded:
        out, err = run(work, "embedding", [embedded.resolve(), DLL, "cases.tsv"])
        wanted = [f"round={i} batch={len(data.cases) * 5} foreign=4 pending=1 retired=1 isolated=1" for i in (1, 2, 3)]
        require(not err and out == wanted, f"Embedding result {out} {err}")
        print("\n".join(out))
    print("async_deferred hosts=" + ",".join(name for name, _ in hosts) +
          f" machines={len(data.moves)} per_host matched={len(data.cases) * len(INPUTS)}" +
          f" refused={refusals} malformed={len(changed) * len(INPUTS)} following={recovery}" +
          f" trace={main} additional_trace={extra}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--audit", type=Path)
    parser.add_argument("--embedded", type=Path)
    parser.add_argument("--cached", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    hosts = [("plain", args.plain.resolve()), ("trace", args.native.resolve())]
    if args.audit:
        hosts.append(("audit", args.audit.resolve()))
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
        verify(work, hosts, args.cached, args.embedded)
    else:
        with tempfile.TemporaryDirectory() as directory:
            verify(Path(directory), hosts, args.cached, args.embedded)


if __name__ == "__main__":
    main()
