"""python -B entry.py RELEASE_BUILD PREPARED_DIR NEW_OUTPUT

Independent unchanged-body control on MSVC x64. Requires prepare.py outputs.
Fails closed on missing methods, mismatched binaries or incorrect checksums.
"""

import argparse
import json
from pathlib import Path
import re
from statistics import median
import subprocess
from uuid import uuid4

from measure import expected, stats
from prepare import HERE, ROOT, digest, run


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release_build", type=Path)
    parser.add_argument("prepared_dir", type=Path)
    parser.add_argument("new_output", type=Path)
    args = parser.parse_args()
    build = args.release_build.resolve()
    prepared = args.prepared_dir.resolve()
    folder = args.new_output.resolve()
    folder.mkdir()
    source = prepared / "base/entries.cpp"
    manifest = json.loads((prepared / "build.json").read_text(encoding="utf-8"))
    if digest(source) != manifest["variants"]["base"]["entries_sha256"]:
        raise ValueError("AOT input changed")
    targets = re.findall(r"static int32_t (entry_\d+)\(", source.read_text(encoding="utf-8"))
    if len(set(targets)) != 100:
        raise ValueError("Expected 100 generated entries")
    (folder / "targets.inc").write_text(
        "".join(f"{{aot::{t}, direct<aot::{t}>}},\n" for t in targets), encoding="utf-8",
    )
    run(folder, "cl", "/nologo", "/std:c++17", "/MD", "/EHsc", "/utf-8", "/W4", "/WX",
        "/O2", "/Ob2", "/GL", "/DNDEBUG", "/I", ROOT / "src", "/I", folder,
        "/I", source.parent, HERE / "entry.cpp", build / "tools/aot/novaclr_aot_bridge.lib",
        build / "novaclr.lib", "/Feentry.exe", "/link", "/LTCG", "/OPT:NOICF", "/MAP")
    exe = folder / "entry.exe"
    data = {"exe_sha256": digest(exe), "base": manifest["variants"]["base"],
            "source_sha256": digest(HERE / "entry.cpp"), "script_sha256": digest(Path(__file__)),
            "run_id": str(uuid4()), "processes": []}
    checksum = expected(-1)
    ratios = []
    for iteration in range(7):
        times = {}
        for mode in (("direct", "slot") if iteration % 2 == 0 else ("slot", "direct")):
            output = subprocess.check_output([exe, prepared / "base/Rules.dll", mode],
                                             cwd=folder, text=True, timeout=120)
            rows = [list(map(int, line.split())) for line in output.splitlines()]
            if len(rows) != 16 or any(t <= 0 or c != checksum for t, c in rows):
                raise ValueError("Invalid timing or checksum")
            samples = [t for t, _ in rows]
            times[mode] = median(samples[5:])
            data["processes"].append({"round": iteration + 1, "mode": mode, "batch_ns": samples,
                                      "checksum": checksum, "median_ns": times[mode]})
        ratios.append(times["slot"] / times["direct"])
    data["slot_over_direct"] = stats(ratios)
    print(data["slot_over_direct"])
    (folder / "entry.json").write_text(json.dumps(data, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
