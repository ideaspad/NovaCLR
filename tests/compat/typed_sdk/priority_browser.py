"""Replay the paired Priority.dll in web-only Emscripten modules."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import time

from check_pair import check, require
from priority_framework import verify_framework
from priority_wasm import (INPUTS, PRIORITY_STACK, SOURCE, WINDOWS_OPTIONS, check_copies,
                           expected, platform_diagnostics)
from priority_timers import report_counts, web_flags, web_stdout
from wasm import COMPAT, Toolchain, digest, run


PAGE = Path(__file__).with_suffix(".html")
SERVER = COMPAT.parent / "aot/browser/run.py"
FILES = ("Priority.dll", "cases.tsv", "x86.tsv", "x86-lf.tsv")
LOAD_MARKER = b"/*NOVACLR_LOADS*/[]"


def framework_files(pair, record):
    names = verify_framework(pair, record)
    return {name: record["framework_sha256"]["win-x86"][name.removeprefix("win-x86/")]
            for name in names}


def load_args(framework):
    return [arg for name in framework for arg in ("--load", "/" + name)]


def browser_page(framework):
    page = PAGE.read_bytes()
    require(page.count(LOAD_MARKER) == 1, "browser argument template")
    return page.replace(LOAD_MARKER, json.dumps(load_args(framework)).encode("ascii"))


def verify_inputs(args):
    check(args.wasm, args.install, args.sha256)
    pair = args.pair
    require(digest(pair / "summary.json") == args.priority_sha256, "priority digest")
    record = json.loads((pair / "summary.json").read_bytes())
    require(record["paired_summary_sha256"] == args.sha256, "base build")
    require(record["rows"] == record["methods"] * len(INPUTS), "input count")
    verify_framework(pair, record)
    for name in (*FILES, "lf.tsv"):
        require(digest(pair / name) == record["sha256"][name], name)
    require(digest(SOURCE / "consumer.c") == record["sha256"]["client.c"], "client source")
    check_copies(pair, True)
    return record


def build(args, record):
    out = args.out
    wasm = args.wasm
    framework = framework_files(args.pair, record)
    tools = Toolchain(args.packs)
    out.mkdir(parents=True)
    embed = []
    for name in (*FILES, *framework):
        target = out / name
        target.parent.mkdir(exist_ok=True)
        shutil.copyfile(args.pair / name, target)
        expected_hash = framework[name] if name in framework else record["sha256"][name]
        require(digest(target) == expected_hash, "embedded " + name)
        embed.extend(["--embed-file", name + "@/" + name])
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        *web_flags(out), "-I", wasm / "include", "-c", SOURCE / "consumer.c", "-o", "client.o")
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=web", *PRIORITY_STACK,
        "-sALLOW_MEMORY_GROWTH", "-sMODULARIZE", "-sEXPORT_NAME=loadNova",
        "-sINVOKE_RUN=0", "-sEXIT_RUNTIME=1", "-sEXPORTED_RUNTIME_METHODS=callMain",
        "client.o", wasm / "lib/libnovaclr.a", *embed, "-o", "bundle.js")
    return framework


def windows_rows(reference):
    entry = f"PASS {WINDOWS_OPTIONS} {len(INPUTS)}"
    return len(INPUTS) if entry in reference[0] else 0


class Reports(list):
    """Fixed projections plus timing alternatives for independently witnessed waits."""

    timing = None


def expected_runs(reference, pair, observed=None):
    """Derive all required results and check the permitted timed-wait outcomes."""
    lines, raw, narrow = reference
    reports = Reports()
    if observed is None and web_flags(pair):
        reports.timing = (reference, pair)
    for case, errors in zip(FILES[1:], (raw, narrow, []), strict=True):
        stream = observed[len(reports)]["err"] if observed else ()
        diagnostics = platform_diagnostics(pair, lines, errors, browser=True, observed=stream)
        stdout = "".join(line + "\n" for line in web_stdout(lines, diagnostics, INPUTS))
        reports.append((case, diagnostics, lines[-1], hashlib.sha256(stdout.encode()).hexdigest()))
    return reports


def validate(result, module, reports, browser, framework=()):
    agent = result.get("userAgent", "")
    require("Chrome/" in agent, "browser identity")
    if browser in ("chrome.exe", "msedge.exe"):
        require((" Edg/" in agent) == (browser == "msedge.exe"), "unexpected browser")
    require(result["wasm"] == hashlib.sha256(module).hexdigest(), "browser module")
    require(len(result["runs"]) == 3, "web run count")
    if getattr(reports, "timing", None):
        reports = expected_runs(*reports.timing, observed=result["runs"])
    for row, (case, diagnostics, total, stdout) in zip(result["runs"], reports, strict=True):
        require(row["table"] == case, "reference order")
        if framework:
            require(row.get("argv") == [*load_args(framework), "/Priority.dll", "/" + case],
                    case + " framework arguments")
        else:
            require("argv" not in row, case + " unexpected framework arguments")
        require(row["status"] == row["exit"] == 1, case + " exit")
        require(row["err"] == diagnostics, case + " diagnostics")
        require(row["total"] == total, case + " total")
        require(row["stdout"] == stdout, case + " stdout")


def collect_priority(browser, js, module, page, hold=1500):
    # Edge may return from its launcher before the isolated browser has
    # finished the three tables. Keep both the server and profile alive for
    # the remainder of the same deadline even when the launcher exits early.
    server = runpy.run_path(str(SERVER))
    with server["isolated_profile"]() as profile:
        # The three full tables include per-input diagnostics for synchronous waits.
        with server["serve"](js, module, page, hold, report_limit=256 * 1024) as (address, received, finished):
            flags = ["--headless=new", "--dump-dom", "--no-first-run", "--no-default-browser-check",
                     "--disable-background-networking", "--disable-extensions", "--disable-sync",
                     "--disable-component-update", "--disable-default-apps", "--disable-gpu",
                     f"--user-data-dir={profile}"]
            deadline = time.monotonic() + hold + 30
            process = subprocess.run(
                [browser, *flags, address], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                timeout=hold + 30, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            if process.returncode == 0 and not finished.is_set():
                print(browser.name, "waiting for isolated page", flush=True)
                finished.wait(max(0, deadline - time.monotonic()))
        require(process.returncode == 0 and len(received) == 1,
                f"{browser.name} exit {process.returncode}, reports {len(received)}")
        return received[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("work", "out", "packs"):
        parser.add_argument("--" + name, required=True, type=Path)
    parser.add_argument("--wasm", type=Path, help="paired Wasm build (default: WORK/wasm32)")
    parser.add_argument("--pair", type=Path, help="priority input pair (default: WORK/priority-pair)")
    parser.add_argument("--install", type=Path, help="Windows install (default: WORK/install)")
    parser.add_argument("--browser", type=Path, action="append", required=True)
    parser.add_argument("--jobs", type=int, choices=(1, 2), default=1,
                        help="number of isolated browser profiles to run concurrently")
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--priority-sha256", required=True)
    args = parser.parse_args()
    args.work = args.work.resolve(strict=True)
    args.pair = (args.pair or args.work / "priority-pair").resolve(strict=True)
    args.wasm = (args.wasm or args.work / "wasm32").resolve(strict=True)
    args.install = (args.install or args.work / "install").resolve(strict=True)
    args.packs = args.packs.resolve(strict=True)
    args.out = args.out.resolve()
    browsers = [path.resolve(strict=True) for path in args.browser]
    require(len({path.name.lower() for path in browsers}) == len(browsers), "duplicate browser")
    record = verify_inputs(args)
    reference = expected(args.pair, record["methods"], True)
    runs = expected_runs(reference, args.pair)
    framework = build(args, record)
    js = (args.out / "bundle.js").read_bytes()
    module = (args.out / "bundle.wasm").read_bytes()
    page = browser_page(framework)

    def run_browser(browser):
        return collect_priority(browser, js, module, page)

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(run_browser, browsers))
    reports = {}
    windows = windows_rows(reference)
    for browser, result in zip(browsers, results, strict=True):
        raw = args.out / (browser.name + ".json")
        raw.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
        validate(result, module, runs, browser.name, framework)
        reports[browser.name] = {"sha256": digest(raw), "user_agent": result["userAgent"],
                                 "platform_differences": [len(reference[1]), len(reference[2]), 0],
                                 "unsupported_clock_rows_per_run": len(INPUTS),
                                 "unsupported_windows_options_rows_per_run": windows,
                                 "matched_x86_lf": record["rows"] - len(INPUTS) - windows}
        if runs.timing:
            counts = [report_counts(row["err"]) for row in result["runs"]]
            reports[browser.name].update(web_counts=counts,
                                         platform_differences=[c["differences"] for c in counts],
                                         matched_x86_lf=record["rows"] - counts[-1]["unsupported"]
                                         - counts[-1]["differences"])
        print(browser.name, record["rows"], reports[browser.name], flush=True)
    require(verify_inputs(args) == record, "changed inputs")
    summary = {"paired_sha256": args.sha256, "priority_sha256": args.priority_sha256,
               "files": {name: digest(args.out / name)
                         for name in (*FILES, *framework, "bundle.js", "bundle.wasm")},
               "methods": record["methods"], "rows": record["rows"], "reports": reports,
               "complete_match": False, "release_approval": None}
    require(all(summary["files"][name] == sha for name, sha in framework.items()), "changed framework copy")
    (args.out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
