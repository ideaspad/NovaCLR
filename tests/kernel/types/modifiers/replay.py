"""Replay the 58 TEST-077 modifier failures with the installed C ABI."""
import argparse
import collections
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
for option in ("snapshot", "install", "out"):
    parser.add_argument("--" + option, type=Path, required=True)
parser.add_argument("--debug", action="store_true")
args = parser.parse_args()
src, sdk, out = (p.resolve() for p in (args.snapshot, args.install, args.out))
host = Path(__file__).resolve().parents[2] / "coverage/csharp/host.c"
log = src / "observations.jsonl"
digest = "10282b4df61f0258f9faa917aef8f1dd36f93f0f43704307c2799b05ac729183"


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


if sha(log) != digest:
    raise ValueError("Expected TEST-077 frozen Release trio evidence")
groups = collections.defaultdict(list)
for line in log.read_text(encoding="utf-8").splitlines():
    row = json.loads(line)
    if row["diagnostic"] == "Modified signature requires additional validation":
        groups[row["failure_image"]].append(row)
if sum(map(len, groups.values())) != 58:
    raise ValueError("Unexpected baseline")

out.mkdir(parents=True, exist_ok=False)
crt = ["/MDd", "/Od", "/RTC1"] if args.debug else ["/MD", "/O2", "/DNDEBUG"]
lib = sdk / "lib/novaclr.lib"
subprocess.run(["cl.exe", "/nologo", "/TC", "/std:c11", "/utf-8", "/W4", "/WX", *crt,
                "/DFRAMEWORK", "/I", sdk / "include", host, "/Fe:compare.exe", "/link", lib,
                "bcrypt.lib"], cwd=out, check=True)
framework = ["System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll"]
for name in framework:
    shutil.copyfile(src / name, out / name)
counts = collections.Counter()
with (out / "report.jsonl").open("w", encoding="utf-8") as report:
    for name, cases in groups.items():
        shutil.copyfile(src / name, out / name)
        if sha(out / name) != cases[0]["asm_hash"]:
            raise ValueError("Changed user image")
        requests = [c["entry"].replace("::", " ") + " " +
                    ("-" if c["argument"] is None else str(c["argument"])) for c in cases]
        data = "\n".join(requests) + "\n"
        (out / (name + ".in")).write_text(data, encoding="ascii")
        result = subprocess.run([out / "compare.exe", name, *framework], input=data,
                                text=True, capture_output=True, cwd=out, check=True)
        (out / (name + ".tsv")).write_text(result.stdout, encoding="utf-8")
        for sample, request, text in zip(cases, requests, result.stdout.splitlines(), strict=True):
            s = text.split("\t")
            if len(s) != 15 or s[0] != sample["entry"] or s[1] != request.split()[-1] or s[2] != "invoke":
                raise ValueError(text)
            if s[3] == "0":
                if int(s[4]) != sample["expected"]:
                    raise ValueError(text)
            elif s[3] != "8" or s[5] != "8" or s[9:13] != ["0", "0", "1", "1"] or not s[13]:
                raise ValueError(text)
            counts[s[13] or "MATCH"] += 1
            print(json.dumps(dict(image=name, entry=s[0], argument=s[1], expected=sample["expected"],
                                  actual=s[4], code=s[3], phase=s[5], token=s[6], il=s[7],
                                  steps=s[9], effects=s[10], diagnostic=s[13], origin=s[14])), file=report)
files = [Path(__file__).resolve(), host, log, lib, *out.glob("*.dll"), out / "compare.exe", out / "report.jsonl"]
(out / "hashes.json").write_text(json.dumps({str(p): sha(p) for p in files}, indent=2), encoding="utf-8")
print(counts)
