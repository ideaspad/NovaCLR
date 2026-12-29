"""Replay the synthetic print meter with a retained Wasm32 SDK and Node.js.

Build one C11 client with the same managed payload, without running any
Windows client or passing a reference output to the WebAssembly module.
"""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

import print_meter as meter
from check_pair import check, require
from wasm import Toolchain, digest, run


WIDTH_CHECK = b"""\
#include <stddef.h>
#include <stdint.h>
#if !defined(__wasm32__) || !defined(__EMSCRIPTEN__)
#error Expected Emscripten Wasm32
#endif
_Static_assert(sizeof(void *) == 4 && sizeof(size_t) == 4, "Wasm32 address width");
_Static_assert(sizeof(uint64_t) == 8 && sizeof(int32_t) == 4, "ABI handle and result widths");
"""
CC = ("-std=c11", "-Wall", "-Wextra", "-Werror", "-O1", "-Iinclude",
      "-include", "width.h", "-c", "client.c", "-o", "client.o")
LINK = ("-O1", "-fexceptions", "-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH",
        "client.o", "lib/libnovaclr.a")
OUTPUTS = ("client.js", "client.wasm", "rows.tsv", "diagnostics.tsv")


def isolated_node(node, directory):
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        for name in ("client.js", "client.wasm"):
            shutil.copyfile(directory / name, work / name)
            require(digest(work / name) == digest(directory / name), f"changed {name}")
        result = subprocess.run([node, "client.js"], cwd=work, env=meter.run.host_environment(),
                                capture_output=True, timeout=90)
        require({p.name: digest(p) for p in work.iterdir()} ==
                {p: digest(directory / p) for p in ("client.js", "client.wasm")},
                "unexpected file in Node working directory")
    require(result.returncode == 0,
            f"Node returned {result.returncode}: {result.stderr.decode('utf-8', 'replace')[-1800:]}")
    return {"rows.tsv": result.stdout, "diagnostics.tsv": result.stderr}


def compare_observations(raw, ref):
    rows = raw["rows.tsv"].decode("utf-8")
    errors = raw["diagnostics.tsv"].decode("utf-8")
    meter.compare(rows, errors, ref["observations"])
    return {"values": sum(len(line.split("\t")) - 2 for line in rows.splitlines()),
            "rejections": len(errors.splitlines())}


def read_pair(args):
    check(args.wasm, args.install, args.sha256)
    raw = (args.wasm / "summary.json").read_bytes()
    require(meter.sdk.digest(raw) == args.sha256, "paired summary changed during verification")
    return json.loads(raw)


def build_client(args, pair, ref):
    out = args.out
    require(all(not out.is_relative_to(folder) for folder in
                (meter.run.ROOT, meter.HERE.parent, args.wasm, args.install, args.reference)),
            "fresh output outside sources and evidence required")
    out.mkdir(parents=True)
    tools = Toolchain(args.packs)
    # file_packager.bat also needs the SDK Python via PATH on Windows.
    python = Path(tools.cc[0])
    tools.env.update(PYTHONDONTWRITEBYTECODE="1", EMCC_CORES="1", BINARYEN_CORES="1",
                     FROZEN_CACHE="1", EMSDK_PYTHON=str(python),
                     PATH=str(python.parent) + os.pathsep + tools.env["PATH"])
    require(run(out, tools.env, *tools.cc, "--version").decode().splitlines()[0] == pair["emcc"],
            "emcc version")
    require(run(out, meter.run.host_environment(), tools.node, "--version").decode().strip() == pair["node"],
            "Node version")
    with tempfile.TemporaryDirectory(dir=out) as temp:
        work = Path(temp)
        (work / "width.h").write_bytes(WIDTH_CHECK)
        sources = {"client.c": (meter.SOURCE, digest(meter.SOURCE)),
                   "include/novaclr.h": (args.wasm / "include/novaclr.h", pair["header"]),
                   "lib/libnovaclr.a": (args.wasm / "lib/libnovaclr.a", pair["library"])}
        embed = []
        for name, sha in sorted(ref["inputs_sha256"].items()):
            sources[name] = (args.reference / name, sha)
            embed.extend(["--embed-file", f"{name}@/{name}"])
        for name, (src, sha) in sources.items():
            (work / name).parent.mkdir(exist_ok=True)
            shutil.copyfile(src, work / name)
            require(digest(work / name) == sha, f"changed {name} during copy")
        run(work, tools.env, *tools.cc, *CC)
        run(work, tools.env, *tools.cxx, *LINK, *embed, "-o", "client.js")
        for name, (src, sha) in sources.items():
            require(digest(work / name) == sha == digest(src), f"changed {name} during build")
        for name in ("client.js", "client.wasm"):
            shutil.copyfile(work / name, out / name)
    raw = isolated_node(tools.node, out)
    for name, content in raw.items():
        (out / name).write_bytes(content)
    compare_observations(raw, ref)


def evidence(args, pair, ref):
    out = args.out
    require((out / "client.wasm").read_bytes().startswith(b"\0asm\x01\0\0\0"), "Wasm module")
    raw = {name: (out / name).read_bytes() for name in ("rows.tsv", "diagnostics.tsv")}
    counts = compare_observations(raw, ref)
    require(counts == {"values": 21, "rejections": 36}, "scenario incomplete")
    return {"backend": "Node Wasm32", "interpreter": True, "scenario": "synthetic-print-kiosk",
            "profiles": list(meter.SHIFTS), "paired_summary_sha256": args.sha256,
            "reference_sha256": args.reference_sha256, "source_sha256": pair["source_sha256"],
            "node": pair["node"], "emcc": pair["emcc"], "header": pair["header"],
            "library": pair["library"], "consumer_sha256": digest(meter.SOURCE),
            "width_check_sha256": meter.sdk.digest(WIDTH_CHECK),
            "compile": list(CC), "link": list(LINK), "embedded_sha256": ref["inputs_sha256"],
            "outputs_sha256": {name: digest(out / name) for name in OUTPUTS}, **counts}


def compare_windows(args, pair, ref):
    win = meter.pinned(args.windows / "summary.json", args.windows_sha256)
    # This comparison runs only after independently validating the Wasm module's
    # own output. Nothing from the Windows client is used for Wasm execution.
    native = argparse.Namespace(install=args.install, frozen_lib=None, output=args.windows,
                                library_sha256=pair["windows_library"],
                                reference_sha256=args.reference_sha256)
    require(win == meter.evidence(native, ref, meter.identity(native), win["build"]), "Windows evidence")
    for name in ("rows.tsv", "diagnostics.tsv"):
        wasm_rows = (args.out / name).read_bytes().replace(b"\r\n", b"\n")
        windows_rows = (args.windows / name).read_bytes().replace(b"\r\n", b"\n")
        require(wasm_rows == windows_rows, f"cross-host {name}")
    print("Matched Windows installation after normalizing line endings", args.windows_sha256)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for action in ("run", "verify", "replay"):
        cmd = sub.add_parser(action)
        for name in ("install", "wasm", "out", "reference"):
            cmd.add_argument("--" + name, type=Path, required=True)
        cmd.add_argument("--sha256", required=True, help="independently retained paired SDK SHA-256")
        cmd.add_argument("--reference-sha256", required=True)
        if action == "run":
            cmd.add_argument("--packs", type=Path, required=True)
        else:
            cmd.add_argument("--summary-sha256", required=True, help="digest from the Node print-meter run")
            cmd.add_argument("--windows", type=Path, help="optional print-meter Windows evidence directory")
            cmd.add_argument("--windows-sha256")
    args = parser.parse_args()
    for name, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, name, value.resolve())
    pair = read_pair(args)
    ref = meter.read_reference(args.reference, args.reference_sha256)
    target = args.out / "summary.json"
    if args.command == "run":
        build_client(args, pair, ref)
        require(read_pair(args) == pair and meter.read_reference(args.reference, args.reference_sha256) == ref,
                "changed inputs")
        raw = meter.sdk.encode(evidence(args, pair, ref))
        with target.open("xb") as stream:
            stream.write(raw)
        print("Node Wasm32 21 values, 36 rejections, summary.json", meter.sdk.digest(raw))
        return
    require(bool(args.windows) == bool(args.windows_sha256), "specify both Windows evidence and digest")
    saved = meter.pinned(target, args.summary_sha256)
    require(saved == evidence(args, pair, ref), "retained Node evidence")
    if args.command == "replay":
        node = shutil.which("node")
        require(node and run(args.out, meter.run.host_environment(), node, "--version").decode().strip()
                == pair["node"], "Node version")
        raw = isolated_node(node, args.out)
        compare_observations(raw, ref)
        require(all(data == (args.out / name).read_bytes() for name, data in raw.items()), "Node replay")
        print("Replayed Node Wasm32 module, stdout and stderr match")
    if args.windows:
        compare_windows(args, pair, ref)
    print("Verified Node Wasm32 21 values, 36 rejections", args.summary_sha256)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, TypeError, KeyError, RuntimeError, OSError, subprocess.SubprocessError) as exc:
        sys.exit(f"print_meter_wasm: {exc}")
