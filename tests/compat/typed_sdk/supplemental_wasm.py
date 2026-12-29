"""Replay previously generated narrow local and async boundary fixtures on Windows and Node."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import runpy
import shutil
import subprocess

from check_pair import check, require
from priority_wasm import build_clients, INPUTS, SOURCE
from wasm import Toolchain, digest


def fixtures(narrow, callbacks):
    return {"NarrowSlots.dll": narrow / "NarrowSlots.dll", "slots.tsv": narrow / "slots.tsv",
            "AsyncCases.dll": callbacks / "bin/AsyncCases/release/AsyncCases.dll",
            **{f: callbacks / f for f in ("oracle.tsv", "callbacks.tsv", "all.tsv")}}


def fixture_pin(paths):
    payload = {name: digest(path) for name, path in paths.items()}
    return hashlib.sha256(json.dumps(payload, sort_keys=True).encode("ascii")).hexdigest()


def storage_oracle(out):
    # The generated IL adds an i32 constant, stores into a narrow local, then
    # loads it as i32. The final uint32 bits are interpreted as the i32 result.
    specs = (("Boolean", 8, False), ("Char", 16, False), ("Int16", 16, True),
             ("UInt16", 16, False), ("UInt32", 32, True))
    rows = []
    for name, bits, signed in specs:
        offset = 1 << (bits - 1) if signed else 0
        results = [str((x + 0x1234ABC5 + offset) % (1 << bits) - offset) for x in INPUTS]
        rows.append("\t".join(("Storage", name, *results)))
    require((out / "slots.tsv").read_text(encoding="ascii").splitlines() == rows,
            "storage width reference")
    return [f"PASS Storage::{name} 5" for name, _, _ in specs]


def oracle(out, baseline=False, b17=False, b18=False):
    # Keep the unsupported calls in the same order as the C# oracle. A rejected
    # call must preserve the result slot and must not prevent the recovery call.
    driver = runpy.run_path(str(SOURCE / "async_cases/verify_async.py"))
    callbacks, pending = driver["CALLBACKS"], driver["PENDING"]
    old = ("Completed", "ResultProperty", "Faulted", "FromResult", "ValueResult", "Race")
    completed = (*old, "Join", "Continue")
    terminal = (*completed, "Suspend")
    supported = () if baseline else old if b17 else completed if b18 else terminal
    require(driver["INPUTS"] == INPUTS and driver["LEGACY_TERMINAL"] == old
            and driver["B18_TERMINAL"] == completed and driver["TERMINAL"] == terminal
            and len(callbacks) == 6 and callbacks[-1] == "Recovery"
            and tuple(pending) == (*terminal[:5], "Join", "Race", "Continue", "Suspend"),
            "review changed async matrix")
    entries = [("AsyncCallbacks", method) for method in callbacks]
    entries[-1:-1] = [("AsyncThrows", "Uncaught"), *(("AsyncPending", method) for method in pending)]
    rows = (out / "oracle.tsv").read_text(encoding="ascii").splitlines()
    cases, good, passed, failures, tokens = [], [], [], [], set()
    for row, entry in zip(rows, entries, strict=True):
        token, owner, name, *values = row.split("\t")
        require((owner, name) == entry and re.fullmatch("06[0-9A-F]{6}", token)
                and token not in tokens and len(values) == len(INPUTS), "callback reference shape")
        tokens.add(token)
        cases.append(row.split("\t", 1)[1])
        values = list(map(int, values))
        require(all(-(2**31) <= value < 2**31 for value in values), "callback i32 values")
        if owner == "AsyncPending" and name in terminal:
            if name == "Suspend":
                # Cancellation and fault follow different catch blocks. A
                # successful completion resumes the unchecked addition.
                expected = [-9 if x < 0 else -11 if x == 0 else (x + 19 + 2**31) % 2**32 - 2**31
                            for x in INPUTS]
            elif name == "Join":
                # Task.WhenAll preserves the input order (x, ~x, x). Reduce
                # the unchecked result to a signed 32-bit value.
                expected = [((31 * x + ~x + x + 2**31) % 2**32) - 2**31 for x in INPUTS]
            else:
                expected = [~x if name == "Race" else x for x in INPUTS]
            require(values == expected, "terminal task result " + name)
        if owner == "AsyncCallbacks" or (owner == "AsyncPending" and name in supported):
            good.append(cases[-1])
            passed.append(f"PASS {owner}::{name} 5")
            continue
        for x, value in zip(INPUTS, values, strict=True):
            if owner == "AsyncThrows":
                code, site = 6, 0x0E if x < 0 else 0x19
                reason = "System.Threading.Tasks." + (
                    "TaskCanceledException" if x < 0 else "TaskSchedulerException")
            else:
                code, reason = 5, pending[name]
                site = {"Completed": 5, "ResultProperty": 6, "Faulted": 5}.get(name, 0)
                if b17 and name == "Continue":
                    site, reason = 0x0D, "unsupported typed slot"
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            failures.append(f"{owner}::{name} input={x} expected={value} actual={sentinel} status={code}")
            failures.append(f"  invoke: 0x{token} IL_{site:04X}: {reason} [AsyncCases.dll!{owner}.{name}]")
    for file, expected in (("all.tsv", cases), ("callbacks.tsv", good)):
        require((out / file).read_text(encoding="ascii").splitlines() == expected, file + " projection")
    return passed, failures


def verify(tools, install, wasm, pair_pin, out, sources, input_pin, baseline=False, b17=False, b18=False):
    check(wasm, install, pair_pin)
    require(fixture_pin(sources) == input_pin, "trusted fixture digest")
    out.mkdir(parents=True)
    for file, path in sources.items():
        shutil.copyfile(path, out / file)
    copies = {name: out / name for name in sources}
    require(fixture_pin(copies) == input_pin, "copied fixtures")
    passed, failures = oracle(out, baseline, b17, b18)
    slots = storage_oracle(out)
    inputs = [name for name in sources if name != "oracle.tsv"]
    hashes = build_clients(tools, install, wasm, out, inputs)
    hashes["oracle.tsv"] = digest(out / "oracle.tsv")
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)

    def compare(dll, cases, expected, errors):
        recorded = []
        for backend, command in (("windows", [out / "client.exe"]), ("node", [tools.node, "client.js"])):
            proc = subprocess.run([*command, dll, cases], cwd=out, env=tools.env,
                                  timeout=240, capture_output=True)
            for suffix, content in (("txt", proc.stdout), ("err", proc.stderr)):
                target = out / f"{backend}-{Path(cases).stem}.{suffix}"
                target.write_bytes(content)
                hashes[target.name] = digest(target)
            diagnostics = proc.stderr.decode().splitlines()
            require(proc.returncode == int(bool(errors)) and proc.stdout.decode().splitlines() == expected
                    and diagnostics == errors, backend + " " + cases)
            recorded.append(diagnostics)
        require(recorded[0] == recorded[1], cases + " diagnostic sites")

    compare("NarrowSlots.dll", "slots.tsv", slots + ["NovaCLR priority methods=5 rows=25 exceptions=0"], [])
    terminal = 0 if baseline else 30 if b17 else 40
    resumed = 0 if baseline or b17 or b18 else 5
    unsupported = 45 - terminal - resumed
    summary = f"NovaCLR priority methods={len(passed)} rows={30 + terminal + resumed} exceptions=0"
    compare("AsyncCases.dll", "callbacks.tsv", passed + [summary], [])
    compare("AsyncCases.dll", "all.tsv", passed + ["NovaCLR priority methods=16 rows=80 exceptions=5"],
            failures)
    check(wasm, install, pair_pin)
    require(fixture_pin(sources) == input_pin and all(digest(out / k) == v for k, v in hashes.items()),
            "changed supplemental artifacts")
    report = {"paired_summary_sha256": pair_pin, "inputs_sha256": input_pin, "sha256": hashes,
              "narrow_rows": 25, "callback_rows": 30, "terminal_task_rows": terminal,
              "resumed_task_rows": resumed, "uncaught_exceptions": 5, "unsupported_calls": unsupported}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(f"Windows and Node matched 25 narrow results, 30 callback results, {terminal} terminal task "
          f"results, {resumed} resumed task results, 5 exceptions, {unsupported} rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("narrow", "callbacks"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--print-pin", action="store_true", help="Only fingerprint trusted input files")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--baseline", action="store_true", help="Expect the original nine Task rejections")
    mode.add_argument("--b17", action="store_true", help="Expect six completed task cases and three rejections")
    mode.add_argument("--b18", action="store_true", help="Expect eight completed task cases and one rejection")
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--inputs-sha256")
    args = parser.parse_args()
    files = fixtures(args.narrow.resolve(), args.callbacks.resolve())
    if args.print_pin:
        print(fixture_pin(files))
    elif not all((args.install, args.wasm, args.packs, args.out, args.sha256, args.inputs_sha256)):
        parser.error("provide --install, --wasm, --packs, --out, --sha256 and --inputs-sha256")
    else:
        verify(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
               args.sha256.lower(), args.out.resolve(), files, args.inputs_sha256.lower(),
               args.baseline, args.b17, args.b18)
