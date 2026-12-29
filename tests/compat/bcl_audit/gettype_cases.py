"""TASK-054 Object.GetType. Replay bcl-scale, bcl-mixed or bcl-signed separately from two fresh .NET 10.0.14 comparisons.

Use --runtime FX --hosts HOSTS --capture REVIEWED_CAPTURE --out NEW. A pass includes
two known Object.GetType limitations and one separate System.Type.GetType control.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import INPUTS, invoke
from external_cases import build
from migration import ROOT, require
from scalar_cases import framework

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
import report

HERE = Path(__file__).resolve().parent
LOCK = {
    "Probe.dll": "cd9773cc1efb17b9c0472d71f1a5e9099974b4616f565508040f70549502b727",
    "oracle.tsv": "e2073269e8897d803c8b9b1202cf1116345a30301919daf80743e2f21a1d8c38",
    "sites.tsv": "b92a88806bbeb7deb8414988c72a00a97415c3bbbc0ca89d8cf08ba188efab9a",
}
LIMITS = {
    "List": (3, 5, "operand type mismatch"),
    "Exception": (5, 10, "unsupported external type handle"),
    "RuntimeId": (5, 10, "unbound external method"),  # System.Type.GetType, not Object.GetType.
}


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def save(path, value):
    path.write_text(json.dumps(value, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def replay(capture, out):
    phase = report.check_capture(capture)
    require(phase in (5, 6, 7), "expected a reviewed bcl-scale, bcl-mixed or bcl-signed capture")
    if phase == 5:
        batch, inputs = "bcl-scale", report.SCALE
    elif phase == 6:
        batch, inputs = "bcl-mixed", report.MIXED
    else:
        batch, inputs = "bcl-signed", report.SIGNED
    priority = capture / "priority"
    dll = priority / "Priority.dll"
    require(digest(dll) == json.loads((report.ARCHIVE / "priority-summary.json").read_bytes())["dll_sha256"],
            "wrong Priority.dll")
    sites, ops = Counter(), Counter()
    previous = b""
    with (priority / "audit.tsv").open("rb") as stream:
        for line in stream:
            if b"\t10072\t" in line:
                site = previous.decode().rstrip().split("\t")
                require(site[2] in ("28", "6F") and site[3] == "0A000105" and
                        line.decode().rstrip().split("\t") == site[:2] + ["10072", "00000000"] + site[4:],
                        "wrong historical route")
                sites[tuple(site)] += 1
                ops[site[2]] += 1
            previous = line
    callers = len({row[0] for row in sites})
    require((callers, len(sites), ops) == (24, 46, {"28": 25, "6F": 203}), "historical counts")
    (out / "replay.tsv").write_text("".join(f"{n}\t" + "\t".join(row) + "\n"
                                              for row, n in sorted(sites.items())), encoding="utf-8")
    save(out / "replay.json", {"capture": batch, "inputs": inputs, "priority": digest(dll),
                               "callers": callers, "sites": len(sites), "ops": ops, "dispatches": ops.total()})
    return dll, batch


def compare(hosts, out, label, images, caller, values, sites):
    observed, events, managed = invoke(hosts, out, label, images, caller, values)
    log = (out / f"{label}.priority_plain.log").read_text(encoding="utf-8")
    require(not managed.stat().st_size, "unexpected linked events")
    expected = []
    for name, answers in values.items():
        rows = [r for r in sites if r[0] == "Entry::" + name]
        if name in LIMITS:
            status, pc, reason = LIMITS[name]
            message = f"0x{rows[0][5]} IL_{pc:04X}: {reason} [Probe.dll!Entry.{name}]"
            require(log.count(message) == len(INPUTS), message)
            result = [(-2147483648, status)] * len(INPUTS)
        else:
            result = [(value, 0) for value in answers]
            if name != "Null":
                expected.extend(rows * len(INPUTS))
        require([observed[name, x] for x in INPUTS] == result, label + " " + name)
    visits, dispatches = [], []
    for i, row in enumerate(events):
        if row[0].split("::")[-1] in LIMITS:
            raise ValueError(f"unexpected visit {row}")
        if row in sites:
            visits.append(row)
        if row[2] == "10072":
            require(i and events[i-1][:2] + ["10072", "00000000"] + events[i-1][4:] == row,
                    f"unpaired dispatch {row}")
            dispatches.append(events[i-1])
    null = [row for row in sites if row[0] == "Entry::Null"]
    require(len(null) == 1 and null[0][2] == "6F" and visits.count(null[0]) == 5 and
            [row for row in visits if row != null[0]] == dispatches == expected, "Object.GetType sites")
    return {"object_inputs": (len(values)-1)*5, "match": (len(values)-len(LIMITS))*5,
            "limited": (len(LIMITS)-1)*5, "null_caught": 5, "dispatches": len(dispatches),
            "other_Type_GetType_control": 5}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("runtime", "hosts", "capture", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    opt = parser.parse_args()
    out, hosts = opt.out.resolve(), opt.hosts.resolve()
    out.mkdir(parents=True)
    print("Retained output:", out, flush=True)
    images = framework(opt.runtime.resolve())
    priority, batch = replay(opt.capture.resolve(), out)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}')
    source = (HERE / "gettype/Probe.cs.in").read_text(encoding="utf-8-sig")
    caller = build(out / "caller", "Probe", source, "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<Platform>AnyCPU</Platform><PlatformTarget>AnyCPU</PlatformTarget>"
                   "<UseSharedCompilation>false</UseSharedCompilation>"
                   "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>")
    inputs = [caller, priority, *images, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {path.name: digest(path) for path in inputs}
    save(out / "inputs.json", hashes)
    require(hashes[caller.name] == LOCK[caller.name], "caller drift")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller, images[1], priority],
                            cwd=out, capture_output=True, timeout=90)
    for path, data in (("oracle.tsv", oracle.stdout), ("sites.tsv", oracle.stderr)):
        (out / path).write_bytes(data)
    require(not oracle.returncode and all(digest(out / k) == LOCK[k] for k in ("oracle.tsv", "sites.tsv")),
            "oracle or site drift")
    values = {r[1]: list(map(int, r[2:])) for r in (x.split("\t") for x in oracle.stdout.decode().splitlines())}
    sites = [x.split("\t") for x in oracle.stderr.decode().splitlines()]
    summary = {k: compare(hosts, out, k, deps, caller, values, sites)
               for k, deps in (("loaded", images), ("isolated", []))}
    for suffix in ("results.tsv", "dispatch.tsv", "priority_plain.log"):
        require(digest(out / ("loaded." + suffix)) == digest(out / ("isolated." + suffix)), suffix)
    require(hashes == {path.name: digest(path) for path in inputs}, "inputs changed during verification")
    save(out / "fresh.json", summary)
    print(f"PASS {batch} replay 228 dispatches. Fresh Object.GetType per mode:", summary["loaded"])


if __name__ == "__main__":
    main()
