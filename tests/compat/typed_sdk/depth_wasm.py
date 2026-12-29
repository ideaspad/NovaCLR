"""Replay suspended tasks and direct Decimal fields on both installed interpreter hosts."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess

from check_pair import check, require
from priority_wasm import INPUTS, build_clients
from supplemental_wasm import fixture_pin
from wasm import Toolchain, digest


def fixtures(depth, decimal, blocked):
    return {"AsyncDepth.dll": depth / "bin/AsyncDepth/release/AsyncDepth.dll",
            "cases.tsv": depth / "cases.tsv", "pending.tsv": depth / "pending.tsv",
            "Blocked.dll": blocked / "build/bin/Priority/release/Priority.dll",
            "blocked.tsv": blocked / "blocked.tsv",
            "DecimalRefs.dll": decimal / "DecimalRefs.dll", "fields.tsv": decimal / "cases.tsv"}


def i32(x):
    return (x + 2**31) % 2**32 - 2**31


def deep(x):
    for _ in range(1024):
        x = i32(x * 3 + 17)
    return x


def decimal_bits(x, words):
    for word in words:
        x = i32(x * 31 + word)
    return x


def oracle(out):
    # Executing blocking reads on a framework CLR would hang. Reuse only the
    # library compiled upstream and verify refusal on the two NovaCLR clients.
    blocked, blocking_errors = [], []
    sites = (("Result", 10), ("Await", 18), ("Configured", 27), ("Wait", 10))
    for token, (method, site) in enumerate(sites, 1):
        blocked.append(f"BlockedCases\t{method}" + "\t0" * len(INPUTS))
        for x in INPUTS:
            blocking_errors.append(f"BlockedCases::{method} input={x} expected=0 actual=-2147483648 status=5")
            blocking_errors.append(f"  invoke: 0x06{token:06X} IL_{site:04X}: pending task cannot block "
                                   f"the current invocation [Priority.dll!BlockedCases.{method}]")
    require((out / "blocked.tsv").read_text(encoding="ascii").splitlines() == blocked, "blocking inputs")
    # Mixed adds x + i for each callback (i=1..256), then resumes Pass.
    tasks = [
        ("SuspensionCases", "Mixed", lambda x: i32((257 * x + 256 * 257 // 2) * 3 + 17)),
        ("SuspensionCases", "Delayed", lambda x: -71 if x == 0 else i32(77 + x)),
        ("SuspensionCases", "Fault", lambda x: x ^ 7),
        ("SuspensionCases", "Deep", deep),
        ("SuspensionCases", "Immediate", lambda x: i32(3 * x + 17)),
        ("BuilderCases", "BeforeResult", lambda x: x ^ 17),
        ("BuilderCases", "AfterResult", lambda x: x),
        ("BuilderCases", "Faulted", lambda x: x),
        ("BuilderCases", "Configured", lambda x: x),
    ]
    words = {"Zero": (0, 0, 0, 0), "One": (1, 0, 0, 0), "MinusOne": (1, 0, 0, -(2**31)),
             "MaxValue": (-1, -1, -1, 0), "MinValue": (-1, -1, -1, -(2**31))}
    fields = [("DecimalRefs", key, lambda x, w=w: decimal_bits(x, w)) for key, w in words.items()]
    pending = [("SuspensionCases", "Abandoned", lambda x: ~x)]
    for file, entries in (("cases.tsv", tasks), ("fields.tsv", fields), ("pending.tsv", pending)):
        rows = ["\t".join((owner, method, *(str(fn(x)) for x in INPUTS))) for owner, method, fn in entries]
        require((out / file).read_text(encoding="ascii").splitlines() == rows, file + " reference")
    errors = []
    for x in INPUTS:
        sentinel = 2147483647 if ~x == -2147483648 else -2147483648
        errors.append(f"SuspensionCases::Abandoned input={x} expected={~x} actual={sentinel} status=5")
        errors.append("  invoke: 0x06000008 IL_0000: pending async operation cannot leave invocation "
                      "[AsyncDepth.dll!SuspensionCases.Abandoned]")

    def passed(entries):
        lines = [f"PASS {owner}::{method} 5" for owner, method, _ in entries]
        return lines + [f"NovaCLR priority methods={len(entries)} rows={5 * len(entries)} exceptions=0"]

    return (("AsyncDepth.dll", "cases.tsv", passed(tasks), []),
            ("AsyncDepth.dll", "pending.tsv", ["NovaCLR priority methods=1 rows=5 exceptions=0"], errors),
            ("Blocked.dll", "blocked.tsv", ["NovaCLR priority methods=4 rows=20 exceptions=0"], blocking_errors),
            ("DecimalRefs.dll", "fields.tsv", passed(fields), []))


def replay_jobs(tools, install, wasm, pin, out, sources, input_pin, make_jobs):
    """Pin the DLLs and tables, then capture both clients' complete output for every job."""
    check(wasm, install, pin)
    require(fixture_pin(sources) == input_pin, "trusted inputs")
    out.mkdir(parents=True)
    for name, path in sources.items():
        shutil.copyfile(path, out / name)
    require(fixture_pin({name: out / name for name in sources}) == input_pin, "copied inputs")
    jobs = make_jobs(out)
    require(len({Path(table).stem for _, table, _, _ in jobs}) == len(jobs) > 0, "unique output names")
    hashes = build_clients(tools, install, wasm, out, sources)
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)
    for dll, table, lines, errors in jobs:
        for backend, command in (("windows", [out / "client.exe"]), ("node", [tools.node, "client.js"])):
            proc = subprocess.run([*command, dll, table], cwd=out, env=tools.env,
                                  stdin=subprocess.DEVNULL, timeout=240, capture_output=True)
            for suffix, content in (("txt", proc.stdout), ("err", proc.stderr)):
                log = out / f"{backend}-{Path(table).stem}.{suffix}"
                log.write_bytes(content)
                hashes[log.name] = digest(log)
            require(proc.returncode == int(bool(errors)) and proc.stdout.decode().splitlines() == lines
                    and proc.stderr.decode().splitlines() == errors, backend + " " + table)
    check(wasm, install, pin)
    require(fixture_pin(sources) == input_pin and all(digest(out / k) == h for k, h in hashes.items()),
            "changed input or output artifacts")
    return {"paired_summary_sha256": pin, "inputs_sha256": input_pin, "sha256": hashes}


def verify(tools, install, wasm, pin, out, sources, input_pin):
    report = replay_jobs(tools, install, wasm, pin, out, sources, input_pin, oracle)
    report.update(depth_rows=45, pending_rejections=5, blocking_rejections=20, decimal_rows=25)
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="ascii")
    print("Windows and Node matched 45 task results, 5 pending and 20 blocking rejections, 25 Decimal fields")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("depth", "decimal", "blocked"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--print-pin", action="store_true", help="Only fingerprint trusted input files")
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--inputs-sha256")
    args = parser.parse_args()
    files = fixtures(args.depth.resolve(), args.decimal.resolve(), args.blocked.resolve())
    if args.print_pin:
        print(fixture_pin(files))
    elif not all((args.install, args.wasm, args.packs, args.out, args.sha256, args.inputs_sha256)):
        parser.error("provide --install, --wasm, --packs, --out, --sha256 and --inputs-sha256")
    else:
        verify(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
               args.sha256.lower(), args.out.resolve(), files, args.inputs_sha256.lower())
