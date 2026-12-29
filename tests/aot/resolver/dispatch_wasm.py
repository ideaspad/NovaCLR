"""Build and run the mixed wide packages and multi-image table under Node Wasm32.

python -B tests/aot/resolver/dispatch_wasm.py SOURCE_ROOT AOTC FRESH_DIR --packs "C:/Program Files/dotnet/packs"
"""

import argparse
from collections import Counter
import hashlib
import importlib.util
import os
from pathlib import Path
import re
import subprocess

import verify


# Only translation units used by checked static wide calls. No typed service
# stubs, alternate resolver or stripped-down model of the runtime.
SOURCES = (
    "base/sha256", "metadata/pe", "metadata/tables", "metadata/signature", "metadata/type_spec",
    "metadata/image", "metadata/assembly_refs", "metadata/method_identity", "metadata/generic_constraints",
    "metadata/linked_generic", "vm/managed_calls", "ir/program", "interp/execute", "aot/bridge",
)


def tools(root, packs):
    spec = importlib.util.spec_from_file_location("aot_wasm", root / "tests/aot/wasm.py")
    wasm = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(wasm)
    env, node, compiler, disassemble = wasm.toolchain(packs, "10.0.14")
    env.update(EMCC_CORES="1", BINARYEN_CORES="1", PYTHONDONTWRITEBYTECODE="1")
    if packs:
        env["FROZEN_CACHE"] = "True"
    return env, node, compiler, disassemble


def command(env, out, *args):
    print(subprocess.list2cmdline(args), flush=True)
    subprocess.run(args, env=env, cwd=out, timeout=720, check=True)


def build(out, env, cxx, sources):
    objects = []
    for source in sources:
        obj = out / (source.stem + ".o")
        if obj in objects:
            raise ValueError("duplicate object name")
        command(env, out, *cxx, "-c", source, "-o", obj)
        objects.append(obj)
    return objects


def check_entries(out, name, sources, env, disassemble):
    # Match generated methods against the actual table, including distinct
    # symbols for identical RIDs from different packages in a -g2 build.
    expected = Counter()
    for source in sources:
        for symbol, body in re.findall(r"static int32_t ((?:entry|helper)_\d+(?:_d\d+)?)\(.*?\{(.*?)\n\}",
                                       source.read_text(encoding="utf-8"), re.DOTALL):
            expected[symbol, body.count("f.call(")] += 1
    command(env, out, disassemble, f"{name}.wasm", "-o", f"{name}.wat")
    wat = (out / f"{name}.wat").read_text(encoding="utf-8")
    js = (out / f"{name}.js").read_text(encoding="utf-8")
    if re.search(r"\(call \$novaclr::aot::(?:entry|helper)_\d+", wat):
        raise ValueError("direct generated business edge")
    elements = Counter(item for line in wat.splitlines() if line.startswith(" (elem ")
                       for item in line.rstrip(")").split())
    blocks = wat.split("\n (func ")[1:]
    actual = Counter()
    for block in blocks:
        match = re.match(r"\$novaclr::aot::((?:entry|helper)_\d+(?:_d\d+)?)\\28", block)
        if not match:
            continue
        symbol = match.group(1)
        label, signature = block.split("\n", 1)[0].split(" ", 1)
        args = "(param $0 i32)" + (" (param $1 i32)" if symbol.startswith("helper") else "")
        if elements[label] != 1 or signature != args + " (result i32)":
            raise ValueError(f"missing table entry or incorrect signature for {symbol}")
        actual[symbol, block.count("(call $novaclr::interp::Frame::call")] += 1
    enter = [block for block in blocks if block.startswith("$novaclr::interp::Execution::enter")]
    for invoke, args in (("invoke_ii", "a1"), ("invoke_iii", "a1,a2")):
        if (len(enter) != 1 or "(call $" + invoke + "\n" not in enter[0] or
                not re.search(rf"function {invoke}\([^}}]*return getWasmTableEntry\(index\)\({args}\)", js)):
            raise ValueError(f"missing table dispatch through {invoke}")
    data = (out / f"{name}.wasm").read_bytes()
    if data[:4] != b"\0asm" or not expected or actual != expected:
        raise ValueError(f"unexpected compiled entries in {name}")
    print(name, "Wasm entries", sum(actual.values()), "frame calls",
          sum(calls * n for (_, calls), n in actual.items()), "SHA256", hashlib.sha256(data).hexdigest(), flush=True)


def verify_generated(out, compiler, env, node, cxx, objects, disassemble):
    local = out / "bin/Release/net10.0/Local.dll"
    peer = out / "Peer/bin/Release/net10.0/Peer.dll"
    remote = local.with_name("Remote.dll")
    verify.emit_dispatch(out, compiler, "wasm32")
    methods = verify.wide_tokens(out)
    flags = ["--wide-bridge", remote, *methods[:6], "--wide-helpers"]
    verify.run(out, compiler, local, "all-wasm32.cpp", "wasm32", *flags, *methods[6:-1])
    verify.run(out, compiler, local, "some-wasm32.cpp", "wasm32", *flags, *(methods[i] for i in (6, 8, 10, 11)))
    flags = ["-sENVIRONMENT=node", "-sALLOW_MEMORY_GROWTH", "-sASSERTIONS=1", "-sSTACK_SIZE=2097152"]
    host = Path(__file__).resolve().parent
    helpers, dispatch = build(out, env, cxx, [host / "helpers.cpp", host / "dispatch.cpp"])
    for name in ("all", "some", "dispatch"):
        primary = out / f"{name}-wasm32.cpp"
        sources = [primary]
        parts = build(out, env, cxx, sources)
        files = [local, remote]
        args = []
        if name == "dispatch":
            secondary = out / "peer-wasm32.cpp"
            sources.append(secondary)
            parts.extend(build(out, env, [*cxx, "-Dgenerated_mixed=peer_mixed"], [secondary]))
            files.insert(1, peer)
            files.append(out / "dispatch-rows.txt")
            parts.append(dispatch)
        else:
            files.append(out / "helper-rows.txt")
            args.append(name)
            parts.append(helpers)
        embedded = [arg for file in files for arg in ("--embed-file", f"{file}@/{file.name}")]
        command(env, out, *cxx, *flags, *embedded, *parts, *objects, "-o", f"{name}.js")
        command(env, out, node, f"{name}.js", *(f"/{file.name}" for file in files), *args)
        check_entries(out, name, sources, env, disassemble)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--packs", type=Path)
    args = parser.parse_args()
    root, compiler, out = (path.resolve() for path in (args.root, args.compiler, args.out))
    out.mkdir(parents=True)
    os.environ.update(TEMP=str(out), TMP=str(out))
    env, node, cxx, disassemble = tools(root, args.packs)
    command(env, out, *cxx, "--version")
    command(env, out, node, "--version")
    verify.fixture(out)
    cxx = [*cxx, "-std=c++17", "-fexceptions", "-O1", "-g2", "-Wall", "-Wextra", "-Werror",
           "-I", root / "src", "-I", root / "docs/contracts"]
    objects = build(out, env, cxx, [root / f"src/{name}.cpp" for name in SOURCES])
    verify_generated(out, compiler, env, node, cxx, objects, disassemble)


if __name__ == "__main__":
    main()
