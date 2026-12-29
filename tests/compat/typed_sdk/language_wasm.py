"""Compare C# 14 DLL variants and historical language versions through the installed Windows and Wasm32 C ABI."""

import argparse
import json
from pathlib import Path
import shutil
import sys

from check_pair import check, require
from wasm import COMPAT, Toolchain, digest, run


def compare(tools, install, wasm, summary, out):
    check(wasm, install, summary)
    out.mkdir(parents=True)
    shutil.copyfile(COMPAT / "language_host/host.c", out / "host.c")
    host = out / "host.exe"
    run(out, tools.env, "cl", "/nologo", "/TC", "/std:c11", "/MD", "/W4", "/WX", "/utf-8",
        "/I" + str(install / "include"), "host.c", "/Fehost.exe", "/link", "/machine:x64",
        install / "lib/novaclr.lib")
    cases = out / "cases"
    driver = COMPAT / "language_variants/verify.py"
    print(run(out, tools.env, sys.executable, "-B", driver, host, cases, "--strict").decode(), flush=True)
    report = json.loads((cases / "summary.json").read_bytes())
    require(report["strict"] is True and report["accepted"] is True and
            report["counts"] == {"passed": 136} and report["host_sha256"] == digest(host), "strict control")
    configs = ("Release", "Debug")
    variants = ("original", "changed", "renamed", "combined")
    rows = {(r["config"], r["variant"]): r for r in report["assemblies"]}
    require(len(rows) == len(report["assemblies"]) == 8 and
            set(rows) == {(c, v) for c in configs for v in variants}, "matrix")
    history = out / "history"
    driver = COMPAT / "language_history/verify.py"
    print(run(out, tools.env, sys.executable, "-B", driver, host, history).decode(), flush=True)
    past = json.loads((history / "summary.json").read_bytes())
    sizes = {"7.3": 6, "8.0": 8, "9.0": 11, "10.0": 13, "11.0": 15,
             "12.0": 17, "13.0": 19, "14.0": 21}
    groups = {(r["language"], r["config"]): r for r in past["assemblies"]}
    require(past["accepted"] is True and past["passed"] == 220 and
            past["host_sha256"] == digest(host) and len(past["assemblies"]) == 16 and
            set(groups) == {(v, c) for v in sizes for c in configs}, "language history")
    embed = []
    for (version, config), row in groups.items():
        folder = history / version / config
        image = folder / "History.dll"
        require(digest(image) == row["image_sha256"] and row["missing_refused"] is True and
                row["counts"] == {"passed": sizes[version]} and
                digest(folder / "reference.json") == row["reference_sha256"], "history DLL")
        name = image.relative_to(out).as_posix()
        embed.extend(["--embed-file", name + "@/" + name])
    for (config, variant), row in rows.items():
        folder = cases / variant / config
        image = folder / "CSharp14.dll"
        require(digest(image) == row["image_sha256"] and
                digest(folder / "reference.json") == row["reference_sha256"], "oracle or DLL")
        name = image.relative_to(out).as_posix()
        embed.extend(["--embed-file", name + "@/" + name])
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        "-I", wasm / "include", "-c", "host.c", "-o", "host.o")
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node",
        "-sALLOW_MEMORY_GROWTH", "host.o", wasm / "lib/libnovaclr.a", *embed, "-o", "host.js")
    refused = 0
    for (config, variant), row in rows.items():
        folder = cases / variant / config
        image = folder / "CSharp14.dll"
        expected = (folder / "host.tsv").read_text(encoding="utf-8").splitlines()
        names = [line.split("\t", 1)[0] for line in expected]
        misses = 17 if variant in ("renamed", "combined") else 0
        require(len(names) == 17 + misses and len(set(names)) == len(names) and
                len(row["old_names_refused"]) == misses and row["counts"] == {"passed": 17},
                "case count")
        raw = run(out, tools.env, tools.node, "host.js", image.relative_to(out).as_posix(), *names)
        target = folder / "wasm.tsv"
        target.write_bytes(raw)
        require(raw.decode("utf-8").splitlines() == expected, f"{config} {variant} output")
        row["wasm_output_sha256"] = digest(target)
        refused += misses
        print(config, variant, "matched", len(names), flush=True)
    for (version, config), row in groups.items():
        folder = history / version / config
        expected = (folder / "host.tsv").read_text(encoding="utf-8").splitlines()
        names = [line.split("\t", 1)[0] for line in expected]
        require(digest(folder / "host.tsv") == row["host_output_sha256"] and
                len(names) == sizes[version] + 1 and names[-1] == "MissingHistory",
                "history names")
        image = (folder / "History.dll").relative_to(out).as_posix()
        raw = run(out, tools.env, tools.node, "host.js", image, *names)
        target = folder / "wasm.tsv"
        target.write_bytes(raw)
        require(raw.decode("utf-8").splitlines() == expected, f"{version} {config} output")
        row["wasm_output_sha256"] = digest(target)
        print(version, config, "matched", len(names), flush=True)
    check(wasm, install, summary)
    report.update(history={"assemblies": past["assemblies"], "passed": past["passed"],
                           "matrix_sha256": digest(history / "matrix.tsv")})
    report.update(backend="Windows x64 and Node Wasm32 interpreters", paired_summary_sha256=summary,
                  client_sha256=digest(out / "host.c"), js_sha256=digest(out / "host.js"),
                  wasm_sha256=digest(out / "host.wasm"), refused_names=refused,
                  matrix_sha256=digest(cases / "matrix.tsv"))
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="Digest of the paired run summary")
    args = parser.parse_args()
    compare(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
            args.sha256.lower(), args.out.resolve())
