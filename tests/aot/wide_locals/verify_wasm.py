"""Compare the selected scalar component on Windows x64 and Node Wasm32.

python -B tests/aot/wide_locals/verify_wasm.py SOURCE_ROOT AOT_TOOLS_DIR NOVACLR_LIB FRESH_DIR
Use the x64 MSVC developer shell, .NET 10.0.14 Emscripten packs and Node.
The separate verify.py covers host ABI checks, including the optional second DLL.
"""

import hashlib
import os
from pathlib import Path
import subprocess
import sys

from verify import ROOTS, ROWS_PER_ROOT, fixture, selection

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import wasm


def run(out, *args, env=None, output=None):
    print(subprocess.list2cmdline(args), flush=True)
    subprocess.run(args, cwd=out, env=env, stdout=output, check=True, timeout=600)


def generate(out, compiler):
    app = out / "bin/Release/net10.0/Wide.dll"
    oracle = out / "oracle.txt"
    tokens = selection(oracle)
    for target in ("native", "wasm32"):
        run(out, compiler, app, target + ".cpp", target, *tokens)
    native = (out / "native.cpp").read_text(encoding="utf-8")
    web = (out / "wasm32.cpp").read_text(encoding="utf-8")
    marker = '"x64-windows", 64'
    if native.count(marker) != 1 or native.replace(marker, '"wasm32-emscripten", 32') != web:
        raise ValueError("target-specific I8 code generation")
    return app, oracle


def check_budgets(trace, token, row):
    status, _, method, offset, steps, frames, mask, hits, polls, _ = map(int, row[4:14])
    previous_frames, previous_polls = 1, 0
    for budget in range(steps + 1):
        cut = next(trace, "").split()
        if len(cut) != 10 or cut[:2] != ["B", str(budget)] or int(cut[5]) != budget:
            raise ValueError(("bad budget boundary", row, cut))
        result = list(map(int, cut[2:]))
        if budget == steps:
            if result != [status, method, offset, steps, frames, mask, hits, polls]:
                raise ValueError(("full budget mismatch", row, cut))
            continue
        stop, active, il, _, entered, selected, count, polled = result
        if stop != 7 or active >> 24 != 6 or il < 0 or (entered == 1 and active != token):
            raise ValueError(("budget did not stop", row, cut))
        if not previous_frames <= entered <= frames or not previous_polls <= polled <= polls:
            raise ValueError(("budget path mismatch", row, cut))
        if selected != ((1 << entered) - 1) & mask or count != (entered + 1) // 2:
            raise ValueError(("budget selection mismatch", row, cut))
        if not budget and (il or polled or entered != 1):
            raise ValueError(("bad initial budget", row, cut))
        previous_frames, previous_polls = entered, polled


def validate_trace(left, right, records):
    for index, (x64, web) in enumerate(zip(left, right, strict=True), 1):
        if x64 != web:
            raise ValueError(("target mismatch", index, x64, web))
    trace = iter(left)
    high_bits = 0
    budgets = 0
    totals = [0] * 5
    tokens = {}
    seen = set()
    for source in records:
        if source.startswith("token "):
            _, raw, root = source.split()
            token = int(raw, 16)
            if token >> 24 != 6 or token in tokens.values() or root in tokens:
                raise ValueError(("bad root", source))
            tokens[root] = token
            continue
        name, x, y, expected = source.split()
        row = next(trace, "").split()
        key = (name, x, y)
        if (not tokens or name != root or key in seen or
                len(row) != 15 or row[:4] != ["R", name, x, y]):
            raise ValueError(("input mismatch", source, row))
        seen.add(key)
        status, value, method, offset, steps, frames, mask, hits, polls, fallback = map(int, row[4:14])
        overflow = expected == "System.OverflowException"
        divide = expected == "System.DivideByZeroException"
        if overflow or divide:
            if status != 6 or row[-1] != expected or method != token:
                raise ValueError(("exception mismatch", source, row))
        elif status or value != int(expected) or method or offset or row[-1] != "-":
            raise ValueError(("result mismatch", source, row))
        # Each round reaches the generated Leaf via an interpreted Hop.
        single_call = name in ("Magnitude", "SelectSigned", "CompareSigned", "SumSigned", "ShiftSigned",
                               "CallChecked", "CallCompare")
        rounds = 1 + (int(y) & 3) if name == "Signed" else (3 if name == "CallShift" else int(single_call))
        if (frames != 1 + 2 * rounds or hits != 1 + rounds or mask != ((1 << frames) - 1) & 0x155 or
                not 0 < steps < 1000 or not 0 <= polls <= steps):
            raise ValueError(("selection mismatch", row))
        if fallback != rounds:
            raise ValueError(("incompatible root counted", row))
        # Leaf returns an unsigned I8 shifted right by 30. With only the
        # low word retained the result would always be in [0, 3].
        if name == "Leaf" and not 0 <= value <= 3:
            high_bits += 1
        check_budgets(trace, token, row)
        budgets += steps + 1
        totals[0] += 1
        totals[1] += hits
        totals[2] += frames - hits
        totals[3] += overflow
        totals[4] += divide
    summary = next(trace, None)
    if (tuple(tokens) != ROOTS or totals[0] != len(ROOTS) * ROWS_PER_ROOT or
            not high_bits or not totals[3] or not totals[4] or
            next(trace, None) is not None or summary != "T " + " ".join(map(str, [*totals, budgets]))):
        raise ValueError(("incomplete trace", summary))
    return summary, high_bits


def check_trace(out, oracle):
    left = (out / "x64.txt").read_text(encoding="ascii").splitlines()
    right = (out / "wasm32.txt").read_text(encoding="ascii").splitlines()
    records = oracle.read_text(encoding="ascii").splitlines()
    summary, high_bits = validate_trace(left, right, records)
    digest = hashlib.sha256(("\n".join(left) + "\n").encode("ascii")).hexdigest()
    print("MATCH", summary, "high-word witnesses", high_bits, "normalized trace SHA256", digest)


def compare(root, tools, libraries, out, app, oracle):
    run(out, "cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/MD", "/O2", "/W4", "/WX",
        "/DNDEBUG", "/bigobj", f"/I{root / 'src'}", HERE / "component.cpp", "native.cpp",
        tools / "novaclr_aot_bridge.lib", *libraries, "/Fe:native.exe")
    with (out / "x64.txt").open("wb") as output:
        run(out, out / "native.exe", app, oracle, "x64-windows", output=output)

    packs = Path(os.environ["ProgramFiles"]) / "dotnet/packs"
    env, node, compiler, disassembler = wasm.toolchain(packs, "10.0.14")
    env.update(EMCC_CORES="1", BINARYEN_CORES="1", EM_FROZEN_CACHE="1", PYTHONDONTWRITEBYTECODE="1")
    run(out, *compiler, "--version", env=env)
    run(out, node, "--version", env=env)
    sources = [root / path for path in wasm.SOURCES if path != "tests/aot/bridge_test.cpp"]
    run(out, *compiler, "-std=c++17", "-fexceptions", "-O2", "-g2", "-Wall", "-Wextra", "-Werror",
        "-I", root / "src", "-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH", "-sSTACK_OVERFLOW_CHECK=2",
        "--embed-file", f"{app}@/Wide.dll", "--embed-file", f"{oracle}@/oracle.txt", *sources,
        HERE / "component.cpp", "wasm32.cpp", "-o", "wide.js", env=env)
    with (out / "wasm32.txt").open("wb") as output:
        run(out, node, "wide.js", "/Wide.dll", "/oracle.txt", "wasm32-emscripten", env=env, output=output)
    check_trace(out, oracle)
    run(out, disassembler, "wide.wasm", "-o", "wide.wat", env=env)
    texts = [(out / name).read_text(encoding="utf-8") for name in ("wasm32.cpp", "wide.wat", "wide.js")]
    wasm.verify_module(*texts)
    for path in (app, oracle, out / "wide.wasm"):
        print(hashlib.sha256(path.read_bytes()).hexdigest(), path)


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    root, tools, lib, out = (Path(arg).resolve() for arg in sys.argv[1:])
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    fixture(out)
    app, oracle = generate(out, tools / "novaclr_aotc.exe")
    compare(root, tools, [lib], out, app, oracle)


if __name__ == "__main__":
    main()
