"""Compare suspended cleanup in C# 14 with the ordinary, trace and optional audit and ABI hosts."""
import argparse
from pathlib import Path
import tempfile

from reference import DLL, INPUTS, digest, prepare, require, run
from refusals import invalid_call, variants
from timeline import check

INVALID = {
    "non-exception": (3, "IL_001E", "invalid async exception spill"),
    "address": (5, "IL_0166", "unsupported machine field address"),
    "ordinary-throw": (3, "IL_017D", "throw requires exception or null"),
    "aliased-local": (3, "IL_00B8", "invalid async exception spill"),
}
BLOCKED = (5, "IL_000D", "pending task cannot block the current invocation")


def diagnostic(data, bad):
    if not bad:
        return []
    method, status, label, reason = bad
    if method == "Wait":
        token = data.tokens["Resume::Wait"]
    else:
        token, = [t for t, name in data.moves.items() if name == "AwaitFinally"]
    owner = data.names[token].replace("::", ".")
    messages = []
    for x in INPUTS:
        messages.append(f"Resume::{method} input={x} expected=0 actual=-2147483648 status={status}")
        messages.append(f"  invoke: 0x{token} {label}: {reason} [{DLL}!{owner}]")
    return messages


def replay(folder, data, hosts, cases, bad=None, variant=None):
    folder.mkdir()
    (folder / DLL).write_bytes(data.image if variant is None else variant)
    (folder / "cases.tsv").write_text("".join("\t".join(item) + "\n" for item in cases), encoding="ascii")
    wanted = [f"PASS Resume::{row[1]} 5" for row in cases if not bad or row[1] != bad[0]]
    wanted.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * 5} exceptions=0")
    expected = diagnostic(data, bad)
    canonical = None
    for mode, host in hosts:
        trace = folder / (mode + ".tsv")
        command = [host, DLL, "cases.tsv", trace.name]
        if mode == "audit":
            command.append("managed.tsv")
        out, err = run(folder, mode, command, status=1 if bad else 0)
        require(out == wanted and err == expected, f"Results, recovery or diagnostics on {mode} in {folder}: {err[:4]}")
        visible = check(data, trace, mode, cases, "Start" if variant is not None else None)
        if mode == "trace":
            canonical = visible
        if mode == "audit":
            require(not (folder / "managed.tsv").read_bytes(), "Unexpected external method events")
            require(visible == canonical, "Visible original IL traces disagree")
    return len(canonical)


def verify(folder, hosts, cached, embedded):
    data = prepare(folder, cached)
    print(f"{DLL} SHA256 {digest(folder / DLL)}", flush=True)
    main = replay(folder / "ordered", data, hosts, data.cases)
    changed = set()
    extra = following = 0
    for label, image in variants(data):
        changed.add(label)
        cases = [invalid_call("Start"), *data.cases[:8]]
        extra += replay(folder / label, data, hosts, cases, ("Start", *INVALID[label]), image)
        following += (len(cases) - 1) * len(INPUTS)
    require(changed == set(INVALID), "Missing malformed image test")
    # The initial callback has thrown. The cleanup is still waiting. Never
    # issue this blocking read to the reference process.
    cases = [*data.cases[:36], invalid_call("Wait"), *data.cases[36:40]]
    extra += replay(folder / "blocked", data, hosts, cases, ("Wait", *BLOCKED))
    following += 4 * len(INPUTS)
    if embedded:
        out, err = run(folder, "embedding", [embedded.resolve(), DLL, "cases.tsv"])
        expected = [f"checkpoint={i} batch={len(data.cases)*5} duplicate=1 foreign=2 blocked_or_fault=2 stale=2 empty=2"
                    for i in range(3)]
        require(not err and out == expected, f"Unexpected owner or isolation results {out} {err}")
        print("\n".join(out))
    print("async_resume hosts=" + ",".join(name for name, _ in hosts) +
          f" machines={len(data.moves)} per_host matched={len(data.cases)*5} refused={len(INPUTS)}" +
          f" malformed={len(INVALID)*len(INPUTS)} following={following} trace={main} additional_trace={extra}")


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
        folder = args.output.resolve()
        folder.mkdir(parents=True)
        verify(folder, hosts, args.cached, args.embedded)
    else:
        with tempfile.TemporaryDirectory() as directory:
            verify(Path(directory), hosts, args.cached, args.embedded)


if __name__ == "__main__":
    main()
