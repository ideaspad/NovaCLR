"""Link a diagnostic host from the trusted SDK and attempt local source-line recovery."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import product  # noqa: E402


def resolve_members_sha256(report, stage, override=None):
    pinned = product.INVENTORIES.get(stage)
    reported = report.get("members_sha256")
    if reported is not None:
        reported = str(reported).lower()
    if override is not None:
        expected = override.lower()
        if reported is not None:
            product.check(reported == expected, "members digest disagrees with product report")
        if pinned is not None:
            product.check(expected == pinned, f"members digest disagrees with pinned {stage} inventory")
        return expected
    if reported:
        if pinned is not None:
            product.check(reported == pinned, f"report members digest disagrees with pinned {stage} inventory")
        return reported
    product.check(pinned, f"missing members digest for {stage}")
    return pinned


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "zip", "report", "out"):
        parser.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--members-sha256")
    args = parser.parse_args()
    report = json.loads((args.report / "product.json").read_bytes())
    stage = report["stage"]
    members = resolve_members_sha256(report, stage, args.members_sha256)
    files = product.package(args.zip.read_bytes(), stage, args.sha256, members, args.root)
    product.check(report["zip_sha256"] == args.sha256.lower(), "foreign report")
    details = (args.report / "symbols.json").read_bytes()
    product.check(product.sha(details) == report["evidence"]["symbols.json"], "wrong symbol record")
    symbols = json.loads(details)
    args.out.mkdir()
    results = {}
    for config, crt in (("Debug", "/MDd"), ("Release", "/MD")):
        work = args.out / config
        include = work / "novaclr"
        include.mkdir(parents=True)
        (include / "api.h").write_bytes(files[f"{config}/include/novaclr/api.h"])
        lib = f"{config}/lib/novaclr.lib"
        (work / "novaclr.lib").write_bytes(files[lib])
        item = symbols[lib]
        product.check(item["sha256"] == product.sha(files[lib]), "wrong library")
        pin = item.get("private_pdb_sha256")
        if pin:
            pdb = (args.report / "private" / (pin + ".pdb")).read_bytes()
            product.check(product.sha(pdb) == pin, "wrong archived compiler symbols")
            (work / "novaclr.pdb").write_bytes(pdb)
        cmd = ["cl.exe", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4", "/WX", crt,
               "/Z7", "/I.", str(Path(__file__).with_name("symbolize.cpp")), "/Fe:probe.exe",
               "/link", "novaclr.lib", "bcrypt.lib", "dbghelp.lib", "/INCREMENTAL:NO", "/DEBUG:FULL",
               "/PDB:probe.pdb", "/PDBALTPATH:%_PDB%", "/MAP:probe.map"]
        build = subprocess.run(cmd, cwd=work, capture_output=True, timeout=120, check=False)
        (work / "link.log").write_bytes(build.stdout + build.stderr)
        product.check(build.returncode == 0 and b"LNK4099" not in build.stdout + build.stderr,
                      f"link or debug data failure in {work}")
        pdb = (work / "probe.pdb").read_bytes()
        guid, age = product.pdb_info(pdb)
        result = dict(guid=guid, age=age, host_pdb=product.sha(pdb), host=product.sha((work / "probe.exe").read_bytes()),
                      library=item["sha256"], compiler_pdb=pin, command=cmd)
        for name in ("missing", "relocated"):
            target = work / name
            target.mkdir()
            shutil.copyfile(work / "probe.exe", target / "probe.exe")
            if name == "relocated":
                shutil.copyfile(work / "probe.pdb", target / "probe.pdb")
            win = os.environ["SystemRoot"]
            proc = subprocess.run([target / "probe.exe"], cwd=target, env={"SystemRoot": win,
                                  "PATH": str(Path(win) / "System32"), "TEMP": str(target), "TMP": str(target)},
                                  timeout=60, capture_output=True, check=False)
            (target / "probe.stdout").write_bytes(proc.stdout)
            (target / "probe.stderr").write_bytes(proc.stderr)
            product.check(proc.returncode in (0, 3), f"host failed in {target}")
            symbol, filename, line = proc.stdout.decode("utf8", "replace").strip().split(",")
            if name == "missing":
                product.check(proc.returncode == 3 and symbol == "-", "unexpected symbols without local PDB")
            if proc.returncode == 0:
                source = files["sources/src/host/api.cpp"].decode("utf8").splitlines()
                product.check(Path(filename).name == "api.cpp" and "ncr_query" in source[int(line) - 1],
                              "source line not bound to ncr_query")
            result[name] = dict(symbol=symbol, filename=Path(filename).name, line=int(line), code=proc.returncode)
        results[config] = result
    product.save(args.out / "symbolization.json", results)
    print({cfg: row["relocated"] for cfg, row in results.items()})
    return 3  # Local diagnostic host only. No archive grants or release decision.


if __name__ == "__main__":
    sys.exit(main())
