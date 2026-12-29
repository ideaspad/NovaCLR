"""Execute both C# 14 Combinations assemblies with the same C11 host on Windows and Node."""

import argparse
import json
from pathlib import Path
import runpy
import shutil

from check_pair import check, require
from wasm import COMPAT, Toolchain, digest, run


def compare(tools, install, wasm, pin, out, prior):
    check(wasm, install, pin)
    out.mkdir(parents=True)
    source = COMPAT / "priority"
    shutil.copyfile(source / "consumer.c", out / "client.c")
    run(out, tools.env, "cl", "/nologo", "/TC", "/std:c11", "/MD", "/W4", "/WX", "/utf-8",
        "/I" + str(install / "include"), "client.c", "/Feclient.exe", "/link", "/machine:x64",
        install / "lib/novaclr.lib")
    # Reuse the independent reference generator and its exact entry/order checks.
    driver = runpy.run_path(str(source / "combinations/verify_mixed.py"))
    driver["verify"](out, [out / "client.exe"])
    rows = {}
    inputs = {}
    embed = []
    for mode in ("Release", "Debug"):
        image = Path(mode) / "bin/Combinations" / mode.lower() / "Combinations.dll"
        cases = Path(mode) / "mixed.tsv"
        table = (out / cases).read_text(encoding="utf-8").splitlines()
        require(len(table) == 10 and all(len(line.split("\t")) == 7 for line in table), mode + " count")
        for path in (image, cases):
            if prior:
                require(digest(out / path) == digest(prior / path), "prior " + str(path))
            name = path.as_posix()
            inputs[name] = digest(out / path)
            embed.extend(["--embed-file", name + "@/" + name])
        rows[mode] = [image.as_posix(), cases.as_posix()]
    require(inputs[rows["Release"][0]] != inputs[rows["Debug"][0]], "identical configurations")
    require(inputs[rows["Release"][1]] == inputs[rows["Debug"][1]], "configuration reference mismatch")

    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        "-I", wasm / "include", "-c", "client.c", "-o", "client.o")
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node",
        "-sALLOW_MEMORY_GROWTH", "client.o", wasm / "lib/libnovaclr.a", *embed, "-o", "client.js")
    outputs = {}
    for mode, args in rows.items():
        windows = run(out, tools.env, out / "client.exe", *args)
        node = run(out, tools.env, tools.node, "client.js", *args)
        for file, data in (("windows.txt", windows), ("wasm.txt", node)):
            path = Path(mode) / file
            (out / path).write_bytes(data)
            outputs[path.as_posix()] = digest(out / path)
        require(windows.decode().splitlines() == node.decode().splitlines(), mode + " host mismatch")
        print(mode, "Windows x64 and Node Wasm32 matched 10 methods, 50 rows")
    check(wasm, install, pin)
    require(all(digest(out / name) == value for name, value in inputs.items()), "changed test inputs")
    clients = {f: digest(out / f) for f in ("client.c", "client.exe", "client.js", "client.wasm")}
    require(clients["client.c"] == digest(source / "consumer.c"), "client source changed")
    report = {"paired_summary_sha256": pin, "inputs": inputs, "outputs": outputs, "clients": clients,
              "configurations": list(rows), "methods_per_configuration": 10, "rows_per_configuration": 50}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="Previously saved SHA-256 of wasm/summary.json")
    parser.add_argument("--prior", type=Path, help="Also compare with a prior verify_mixed.py output")
    args = parser.parse_args()
    compare(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
            args.sha256.lower(), args.out.resolve(), args.prior)
