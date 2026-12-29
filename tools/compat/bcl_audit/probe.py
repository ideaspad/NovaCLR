"""Isolated official implementation probes through the C11 priority consumer."""
from pathlib import Path
import csv
import os
import subprocess
from paths import verify_runtime, require, digest


def invoke(host, dll, cases):
    return subprocess.run([host, dll, cases], env={"PATH": os.path.join(os.environ["SystemRoot"], "System32"),
                          "SystemRoot": os.environ["SystemRoot"]}, capture_output=True, timeout=90)


def probe(host, runtime, out):
    verify_runtime(runtime)
    sentinel = out / "resolve.tsv"
    sentinel.write_text("AuditOnlyMissingType\tNoSuchMethod\t0\t0\t0\t0\t0\n", encoding="ascii")
    vb = out / "original.tsv"
    vb.write_text("Microsoft.VisualBasic.Conversion\tFix\t0\t1\t-1\t-2147483648\t2147483647\n"
                  "Microsoft.VisualBasic.Conversion\tInt\t0\t1\t-1\t-2147483648\t2147483647\n"
                  "Microsoft.VisualBasic.Strings\tLen\t4\t4\t4\t4\t4\n", encoding="ascii")
    result = invoke(host, runtime / "Microsoft.VisualBasic.Core.dll", vb)
    require(result.returncode == 0 and result.stdout.decode().splitlines() == [
        "PASS Microsoft.VisualBasic.Conversion::Fix 5", "PASS Microsoft.VisualBasic.Conversion::Int 5",
        "PASS Microsoft.VisualBasic.Strings::Len 5", "NovaCLR priority methods=3 rows=15 exceptions=0"],
        f"original path failed {result.stderr!r}")
    (out / "original.log").write_bytes(result.stdout)
    with (out / "loads.csv").open("x", encoding="utf-8", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["file", "sha256", "phase", "diagnostic"])
        for dll in sorted(runtime.glob("*.dll")):
            # Walk the CLI data directory only to exclude the native runtime binaries.
            with dll.open("rb") as stream:
                stream.seek(60)
                stream.seek(int.from_bytes(stream.read(4), "little") + 24)
                header = stream.read(232)
            if not any(header[224:232] if header[:2] == b"\x0b\x02" else header[208:216]):
                continue
            result = invoke(host, dll, sentinel)
            diag = " ".join(result.stderr.decode(errors="replace").split())
            require(result.returncode == 1 and ("resolve failed status=4" in diag or
                    diag.startswith("load failed status=")) and "destroy failed" not in diag,
                    f"unexpected probe: {dll.name} {diag}")
            writer.writerow([dll.name, digest(dll), "LOAD_REJECTED" if diag.startswith("load") else "LOADED", diag])
            file.flush()

