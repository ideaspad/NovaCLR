"""Compare retained chunks and typed empty arrays against a pinned Priority run.

Pass --dll Priority.dll --cases cases.tsv --hosts HOSTS --runtime FX --out NEW.
The three case rows are selected verbatim from the .NET 10.0.14 reference.
"""
import argparse
from collections import Counter
from hashlib import sha256
import os
from pathlib import Path
import subprocess


CASES = ("MoreFormatCases::Boundaries", "VectorMore32Cases::SingleEmpty",
         "WebEncoders32Cases::WebEmptyRanges")
DEPS = ("Microsoft.VisualBasic.Core.dll", "System.Runtime.dll", "System.Private.CoreLib.dll",
        "System.Memory.dll", "System.Text.Encodings.Web.dll", "System.Text.Json.dll")


def check(ok, msg):
    if not ok:
        raise ValueError(msg)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "dll", "cases", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    check(args.runtime.name == "10.0.14", "Use .NET 10.0.14 implementation assemblies")
    rows = [line for line in args.cases.read_bytes().splitlines()
            if b"::".join(line.split(b"\t")[:2]).decode("ascii") in CASES]
    check(len(rows) == 3 and all(len(row.split(b"\t")) == 7 for row in rows), "invalid selection")
    selected = out / "selected.tsv"
    selected.write_bytes(b"\n".join(rows) + b"\n")
    expected = [f"PASS {name} 5" for name in CASES] + ["NovaCLR priority methods=3 rows=15 exceptions=0"]
    deps = [args.runtime.resolve() / name for name in DEPS]
    hosts = [args.hosts.resolve() / (name + ".exe") for name in ("priority_plain", "bcl_audit_host")]
    inputs = [args.dll.resolve(), selected, *deps, *hosts]
    hashes = {path: sha256(path.read_bytes()).hexdigest() for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf-8")
    env = dict(os.environ, DOTNET_PROCESSOR_COUNT="1", TMP=str(out), TEMP=str(out))

    def invoke(label, files, rejected=None):
        captures = []
        for host in hosts:
            cmd = [host, *(arg for file in files for arg in ("--load", file)), args.dll.resolve(),
                   rejected or selected]
            if host == hosts[1]:
                raw, managed = [out / f"{label}.{suffix}.tsv" for suffix in ("raw", "managed")]
                cmd += [raw, managed]
            proc = subprocess.run(cmd, capture_output=True, cwd=out, timeout=600, env=env)
            (out / f"{label}.{host.stem}.log").write_bytes(proc.stdout + proc.stderr)
            captures.append((proc.returncode, proc.stdout, proc.stderr))
        check(captures[0] == captures[1], f"host disagreement for {label}")
        rc, stdout, stderr = captures[0]
        if rejected:
            check(rc == 1 and b"PASS " not in stdout and
                  stderr.count(b"actual=-2147483648 status=5") == 5 and
                  not raw.stat().st_size and not managed.stat().st_size,
                  f"{label} expected five pre-execution refusals, see {out}")
            return
        check(rc == 0 and not stderr and stdout.decode("ascii").splitlines() == expected,
              f"{label} priority mismatch, see {out}")
        events = [line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()]
        roots = Counter((r[0], r[7]) for r in events if r[1] == hashes[args.dll.resolve()]
                        and r[5] == hashes[deps[2]] and r[8] == "return")
        for owner, method, count in ((CASES[0], "System.Text.StringBuilder::Clear", 5),
                                     (CASES[1], "System.Span`1::ToArray", 5),
                                     (CASES[1], "System.ReadOnlySpan`1::ToArray", 5),
                                     (CASES[1], "System.Array::Empty", 10),
                                     (CASES[2], "System.Array::Empty", 25)):
            check(roots[owner, method] == count, f"{label} missing {method} for {owner}")
        check(sum(r[0] == CASES[1] and r[1] == r[5] == hashes[deps[2]] and
                  r[7:] == ["System.Array::Empty", "return"] for r in events) == 10,
              "expected both span snapshots to execute nested Array.Empty<T> IL")
        return raw.read_bytes(), managed.read_bytes()

    forward = invoke("linked", deps)
    check(invoke("reversed", deps[::-1]) == forward, "load-order drift")
    web = out / "web.tsv"
    web.write_bytes(next(row for row in rows if row.startswith(b"WebEncoders32Cases\t")) + b"\n")
    invoke("without-web", [d for d in deps if d != deps[4]], web)
    invoke("duplicate-web", [*deps, deps[4]], web)
    # Alter the PE time stamp without changing the Web assembly identity or IL.
    # An unverified implementation must not borrow the registered framework edge.
    changed = bytearray(deps[4].read_bytes())
    pe = int.from_bytes(changed[0x3c:0x40], "little")
    check(changed[pe:pe + 4] == b"PE\0\0", "invalid web image")
    changed[pe + 8] ^= 1
    other = out / deps[4].name
    other.write_bytes(changed)
    invoke("unverified-web", [other if d == deps[4] else d for d in deps], web)
    invoke("without-runtime", [d for d in deps if d != deps[1]], web)
    single = out / "single.tsv"
    single.write_bytes(next(row for row in rows if row.startswith(b"VectorMore32Cases\t")) + b"\n")
    invoke("without-core", [d for d in deps if d != deps[2]], single)
    check(invoke("restored", deps) == forward, "post-refusal drift")
    check(all(sha256(path.read_bytes()).hexdigest() == digest for path, digest in hashes.items()),
          "input changed")
    print("PASS retained chunks and typed empty arrays, 15 rows on both hosts in both load orders")


if __name__ == "__main__":
    main()
