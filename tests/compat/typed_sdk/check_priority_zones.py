"""Replay only the two .32 zone fixtures from a trusted linked Priority pair.

Keep the original Windows comparison and separately test the actual non-Windows
IL branches on Node. This does not certify a Web system time-zone provider.
Run python -B check_priority_zones.py --pair PAIR --native EXE --wasm WASM32
    --sha256 PIN --packs DOTNET/packs --out NEW.
Requires the linked pair's Oracle output, the matching .NET 10.0.14 Windows x64
SDK with Emscripten 3.1.56, Node, and a reviewed Wasm summary SHA256. Repeat
--native for additional Windows hosts. Nonzero exit leaves partial evidence.
"""
import argparse
from contextlib import closing
import json
from pathlib import Path
import shutil
import subprocess
import sys

from check_pair import require
from priority_framework import PINNED, framework_files, verify_framework
from priority_timers import WINDOWS, local_methods, web_stdout
from priority_wasm import INPUTS, PRIORITY_STACK, platform_diagnostics
from wasm import COMPAT, ROOT, Toolchain, digest, run

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
try:
    from joint_pe import Image
finally:
    sys.path.pop(0)


def check_guard(image, method):
    # call System.OperatingSystem::IsWindows(), brtrue.s +2, ldarg.0, ret.
    # Only this proven short exit permits an identity projection.
    code = method.code
    require(code[:1] == b"\x28" and code[4:9] == b"\x0a\x2d\x02\x02\x2a"
            and len(code) > 9, method.full_name + " guard")
    parent, name, sig = image.row(10, int.from_bytes(code[1:4], "little"))
    require(parent & 7 == 1 and image.string(name) == "IsWindows"
            and image.blob(sig) == b"\x00\x00\x02", "IsWindows signature")
    scope, name, namespace = image.row(1, parent >> 3)
    require(scope & 3 == 2 and image.string(name) == "OperatingSystem"
            and image.string(namespace) == "System", "IsWindows owner")
    ref = image.row(35, scope >> 2)
    require(ref[:5] == (10, 0, 0, 0, 0) and image.string(ref[6]) == "System.Runtime"
            and not image.string(ref[7]) and image.blob(ref[5]).hex() == "b03f5f7f11d50a3a",
            "IsWindows reference")


def inspect_fixture(path):
    archive = json.loads((COMPAT / "coverage/priority-summary.json").read_text(encoding="utf-8"))
    groups = {}
    guards = {owner + "::Windows" + name for owner, names in WINDOWS.items() for name in names}
    methods = []
    with closing(Image(path, archive["dll_sha256"])) as image:
        bounds = image.first + [image.counts[6] + 1]
        for rid in range(1, image.counts[2] + 1):
            owner = image.type_name(rid)
            if owner not in WINDOWS:
                continue
            require(owner not in groups, "duplicate fixture")
            groups[owner] = str(0x02000000 | rid)
            for index in range(bounds[rid - 1], bounds[rid]):
                method = image.method(f"06{index:06X}")
                if method.flags & 0x17 != 0x16:
                    continue
                require(method.ordinary_il() and method.signature == b"\x00\x01\x08\x08",
                        method.full_name + " shape")
                if method.full_name in guards:
                    check_guard(image, method)
                methods.append(method.full_name)
    require(set(groups) == set(WINDOWS) and guards == local_methods(methods)
            and len(set(methods)) == len(methods), "zone fixtures")
    return [groups[name] for name in sorted(groups)], sorted(methods), guards


def reference(pair, out, dotnet, methods, tokens):
    binary = pair / "original/bin/Oracle/release"
    require(digest(binary / "Priority.dll") == digest(out / "Priority.dll"), "oracle fixture")
    for name, pin in PINNED["win-x64"].items():
        require(digest(dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14" / name) == pin,
                "x64 reference " + name)
    raw = run(out, None, dotnet, "--fx-version", "10.0.14", binary / "Oracle.dll", "--batch", *tokens)
    (out / "cases.tsv").write_bytes(raw)
    rows = {}
    for line in raw.decode("utf-8").splitlines():
        owner, name, *values = line.split("\t")
        key = owner + "::" + name
        require(key not in rows and len(values) == len(INPUTS)
                and all(-(2**31) <= int(x) < 2**31 for x in values), "reference " + key)
        rows[key] = values
    require(list(rows) == methods, "reference order or coverage")
    return rows


def project(rows, guards):
    table = []
    for key, values in rows.items():
        expected = map(str, INPUTS) if key in guards else values
        table.append("\t".join([*key.split("::"), *expected]) + "\n")
    return "".join(table)


def link(tools, wasm, out, embedded):
    # file_packager.bat otherwise searches PATH for an unrelated Python.
    tools.env["EMSDK_PYTHON"] = str(tools.cxx[0])
    shutil.copyfile(COMPAT / "priority/consumer.c", out / "client.c")
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        "-DNOVACLR_PRIORITY_WEB_STATUS=1", "-I", wasm / "include", "-c", "client.c", "-o", "client.o")
    files = [opt for name in embedded for opt in ("--embed-file", name + "@/" + name)]
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node", *PRIORITY_STACK,
        "-sALLOW_MEMORY_GROWTH", "client.o", wasm / "lib/libnovaclr.a", *files, "-o", "client.js")


def capture(out, tag, command, target, table, lines, errors):
    load = [arg for dep in framework_files(target, PINNED[target]) for arg in ("--load", dep)]
    result = subprocess.run([*command, *load, "Priority.dll", table], cwd=out,
                            capture_output=True, timeout=120)
    (out / (tag + ".txt")).write_bytes(result.stdout)
    (out / (tag + ".err")).write_bytes(result.stderr)
    require(result.returncode == int(bool(errors))
            and result.stdout.decode().splitlines() == web_stdout(lines, errors, INPUTS)
            and result.stderr.decode().splitlines() == errors, tag + " output or status")


def verify(pair, natives, wasm, pin, packs, out):
    verify_framework(pair, {"framework_sha256": PINNED})
    require(digest(wasm / "summary.json") == pin, "Wasm summary")
    manifest = json.loads((wasm / "summary.json").read_text(encoding="utf-8"))
    require(digest(wasm / "lib/libnovaclr.a") == manifest["library"]
            and digest(wasm / "include/novaclr.h") == manifest["header"], "Wasm inputs")
    out.mkdir(parents=True)
    for target in PINNED:
        (out / target).mkdir()
        for name in framework_files(target, PINNED[target]):
            shutil.copyfile(pair / name, out / name)
    embedded = verify_framework(out, {"framework_sha256": PINNED})
    shutil.copyfile(pair / "Priority.dll", out / "Priority.dll")
    tokens, methods, guards = inspect_fixture(out / "Priority.dll")
    rows = reference(pair, out, packs.parent / "dotnet.exe", methods, tokens)
    (out / "web.tsv").write_text(project(rows, guards), encoding="utf-8", newline="\n")
    total = len(rows) * len(INPUTS)
    lines = [f"PASS {name} {len(INPUTS)}" for name in rows]
    lines.append(f"NovaCLR priority methods={len(rows)} rows={total} exceptions=0")
    errors = platform_diagnostics(out, lines, [])
    inputs = ("Priority.dll", "cases.tsv", "web.tsv")
    hashes = {name: digest(out / name) for name in inputs}
    for i, exe in enumerate(natives):
        capture(out, f"windows-{i}", [exe], "win-x64", "cases.tsv", lines, [])
    tools = Toolchain(packs)
    link(tools, wasm, out, (*inputs, *embedded))
    node = [tools.node, "client.js"]
    capture(out, "web-vs-windows", node, "win-x86", "cases.tsv", lines, errors)
    capture(out, "web-vs-branch", node, "win-x86", "web.tsv", lines, [])
    require(all(digest(out / name) == sha for name, sha in hashes.items()), "changed input")
    verify_framework(out, {"framework_sha256": PINNED})
    report = {"rows": total, "guarded_rows": len(guards) * len(INPUTS),
              "web_vs_windows_differences": len(errors), "web_vs_branch_differences": 0,
              "oracle_sha256": digest(pair / "original/bin/Oracle/release/Oracle.dll"),
              "node": run(out, tools.env, tools.node, "--version").decode().strip(),
              "windows_hosts": [digest(exe) for exe in natives], "wasm_summary": pin,
              "wasm_library": manifest["library"], "framework": PINNED, "release_approval": None,
              "sha256": {p.name: digest(p) for p in out.iterdir() if p.is_file()}}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8")
    print(f"PASS {len(rows)} methods, {total} rows, {len(guards)} checked guards, "
          f"{len(errors)} Windows-reference differences on Web, zero branch mismatches")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("pair", "wasm", "packs", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--native", type=Path, action="append", required=True)
    parser.add_argument("--sha256", required=True)
    args = parser.parse_args()
    verify(args.pair.resolve(), [p.resolve(strict=True) for p in args.native], args.wasm.resolve(),
           args.sha256.lower(), args.packs.resolve(), args.out.resolve())
