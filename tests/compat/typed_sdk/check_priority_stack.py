"""Diagnose the Task32 reentrant call with two checked Emscripten stacks.

Use --expect-small-overflow to reproduce the 64 KiB regression on the
original build. Later compilers may also pass with the smaller stack.
"""

import argparse
from pathlib import Path
import re
import shutil
import subprocess

from check_pair import require
from priority_wasm import INPUTS, PRIORITY_STACK, SOURCE
from wasm import Toolchain, digest, run


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("packs", "wasm", "pair", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--expect-small-overflow", action="store_true")
    args = parser.parse_args()
    tools = Toolchain(args.packs.resolve())
    out = args.out.resolve()
    wasm = args.wasm.resolve()
    lib = wasm / "lib/libnovaclr.a"
    out.mkdir(parents=True)
    for source, name in ((SOURCE / "consumer.c", "client.c"), (args.pair / "Priority.dll", "Priority.dll")):
        shutil.copyfile(source, out / name)
        require(digest(source) == digest(out / name), name)
    print("libnovaclr.a", digest(lib), "Priority.dll", digest(out / "Priority.dll"))
    table = (args.pair / "x86.tsv").read_bytes().splitlines()
    entry, = [line for line in table if line.startswith(b"Task32Cases\tReentrant\t")]
    require(len(entry.split(b"\t")) == 2 + len(INPUTS), "reference columns")
    (out / "entry.tsv").write_bytes(entry + b"\n")
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-O1", "-I", wasm / "include", "-c", "client.c", "-o", "client.o")
    for size, flags in (("small", ("-sSTACK_SIZE=65536", "-sSTACK_OVERFLOW_CHECK=2")),
                        ("normal", PRIORITY_STACK)):
        run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node", *flags,
            "-sALLOW_MEMORY_GROWTH", "client.o", lib, "--embed-file", "Priority.dll@/Priority.dll",
            "--embed-file", "entry.tsv@/entry.tsv", "-o", size + ".js")
        result = subprocess.run([tools.node, size + ".js", "Priority.dll", "entry.tsv"], cwd=out,
                                env=tools.env, capture_output=True, timeout=120)
        (out / (size + ".txt")).write_bytes(result.stdout)
        (out / (size + ".err")).write_bytes(result.stderr)
        if size == "small" and result.returncode:
            match = re.search(rb"stack overflow \(Attempt to set SP to (0x\w+), "
                              rb"with stack limits \[(0x\w+) - (0x\w+)\]\)", result.stderr)
            require(match, "unexpected 64 KiB failure")
            sp, low, high = (int(v, 16) for v in match.groups())
            require(sp < low and high - low == 65536, "invalid overflow range")
            print(size, match.group().decode())
        else:
            require(size != "small" or not args.expect_small_overflow, "64 KiB did not overflow")
            require(result.returncode == 0 and not result.stderr, "client " + size)
            require(result.stdout.splitlines() == [
                b"PASS Task32Cases::Reentrant 5", b"NovaCLR priority methods=1 rows=5 exceptions=0"],
                "reentrant output " + size)
            print(size, *flags, "passed")


if __name__ == "__main__":
    main()
