"""Index only the executed, retargeted MemberRefs of the delegate slot probes."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys

from assign import PACK_VERSION, SDK, digest, require
from protected import invoke
import priority
import replay


SOURCE = priority.FIXTURE / "delegate_refs"
ARCHIVE = priority.ARCHIVE / "delegate-refs.json"
ENTRY = "SlotCases::Exercise"
NAMES = ("Equals", "GetHashCode", "op_Equality", "op_Inequality", "GetInvocationList")
BASE = set(NAMES[:2])
MULTI = set(NAMES)
MODES = {"base": ("System.Delegate", BASE), "multi": ("System.MulticastDelegate", MULTI)}
SUITES = {"delegate_" + mode: len(names) for mode, (_, names) in MODES.items()}
FILES = {"tokens.tsv", "wrong.dll", "direct.dll"} | {
    mode + ext for mode in ("ordinary", *MODES) for ext in (".dll", ".tsv")}


def inputs():
    return {"fixture": replay.source_digest("priority/delegate_refs"),
            "consumer": digest(priority.FIXTURE / "consumer.c")}


def reference(folder):
    return {name: digest(folder / name) for name in FILES}


def verify_sites(mode, sites, tokens, trace):
    # Only the changed slots count. The ordinary and both invalid images
    # are controls, and a wrapper's other external calls are out of scope.
    _, names = MODES[mode]
    expected = Counter(names)
    expected["GetHashCode"] += 1
    priority.check_trace(sites, {ENTRY})
    require(Counter(tokens.get(s["token"]) for s in sites) == expected, "incomplete delegate slots")
    hits = Counter(line for line in trace if tokens.get(line.split("\t")[3]) in names)
    selected = {}
    for site in sites:
        opcode = "28" if tokens[site["token"]].startswith("op_") else "6F"
        require(site["caller"] == ENTRY and site["method"] == "06000001" and site["opcode"] == opcode and
                re.fullmatch("[0-9a-f]{64}", site["binding"]), "invalid delegate site")
        selected["\t".join(site[k] for k in priority.TRACE)] = priority.SAMPLES
    require(hits == selected, "delegate trace mismatch")


def archived(path=ARCHIVE):
    data = json.loads(path.read_bytes())
    require(data["sdk"] == SDK and data["runtime"] == PACK_VERSION and data["inputs"] == inputs(),
            "delegate input drift")
    require(data["native"] != data["plain"] and set(data["sites"]) == set(MODES), "delegate host or mode")
    require(set(data["reference"]) == FILES and
            len({v for k, v in data["reference"].items() if k.endswith(".dll")}) == 5 and
            len({v for k, v in data["reference"].items() if k.endswith(".tsv") and k != "tokens.tsv"}) == 1,
            "delegate reference images or vectors")
    for stamp in (data["native"], data["plain"], *data["reference"].values(), data["raw"]):
        require(re.fullmatch("[a-f0-9]{64}", stamp) and stamp != "0"*64, "invalid delegate digest")
    raw = ("\n".join(data["trace"]) + "\n").encode("ascii")
    require(hashlib.sha256(raw).hexdigest() == data["raw"] and
            all(len(row.split("\t")) == len(priority.TRACE) for row in data["trace"]),
            "delegate trace drift")
    tokens = data["tokens"]
    require(len(tokens) == len(MULTI) and set(tokens.values()) == MULTI and
            all(re.fullmatch("0A[0-9A-F]{6}", k) for k in tokens), "delegate token table")
    by_name = {name: token for token, name in tokens.items()}
    table = "".join(name + "\t" + by_name[name] + "\n" for name in NAMES)
    require(data["reference"]["tokens.tsv"] in {
        hashlib.sha256(table.replace("\n", end).encode("ascii")).hexdigest() for end in ("\n", "\r\n")},
        "delegate token digest")
    for mode, sites in data["sites"].items():
        verify_sites(mode, sites, tokens, data["trace"])
    return data


def bindings(path=ARCHIVE):
    return {"delegate_" + m: priority.bindings(s) for m, s in archived(path)["sites"].items()}


def decode(folder, reader, mode, trace, tokens):
    # MethodDef and MemberRef tokens overlap across the three modules.
    target = folder / "priority" / (mode + ".dll")
    target.parent.mkdir(exist_ok=True)
    shutil.copyfile(folder / target.name, target)
    lines = invoke(folder, "exec", "--fx-version", PACK_VERSION, reader, target)
    calls = [r for r in map(json.loads, lines.splitlines()) if r["suite"] == "priority"]
    selected, stamps = priority.join(calls, trace, {ENTRY})
    owner, names = MODES[mode]
    require(all(c["type"] == owner and c["name"] in names and c["name"] == tokens[c["token"]]
                for c in selected), "wrong delegate declaration")
    return [dict(c, suite="delegate_" + mode) for c in selected], [
        dict(zip((*priority.TRACE, "binding"), row, strict=True)) for row in stamps]


def read_tokens(folder):
    return {token: name for name, token in (line.split("\t") for line in
            (folder / "tokens.tsv").read_text(encoding="ascii").splitlines())}


def rebuild(work, reader, path=ARCHIVE):
    data = archived(path)
    folder = work / "delegate_refs"
    shutil.copytree(SOURCE, folder, ignore=shutil.ignore_patterns("bin", "obj", "__pycache__"))
    invoke(folder, "build", "Verifier.csproj", "-m:1", "-c", "Release", "-o", "out",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", work / "NuGet.Config")
    invoke(folder, "exec", "--fx-version", PACK_VERSION, folder / "out/Verifier.dll")
    require(reference(folder) == data["reference"] and read_tokens(folder) == data["tokens"],
            "delegate DLL or oracle drift")
    return [call for mode, sites in data["sites"].items()
            for call in decode(folder, reader, mode, sites, data["tokens"])[0]]


def capture(native, plain, out):
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    traced, control = out / "compat_priority.exe", out / "priority_plain.exe"
    shutil.copyfile(native, traced)
    shutil.copyfile(plain, control)
    data = {"sdk": SDK, "runtime": PACK_VERSION, "inputs": inputs(), "native": digest(traced),
            "plain": digest(control), "sites": {}}
    folder = out / "raw"
    with (out / "run.log").open("xb") as stream:
        subprocess.run([sys.executable, "-B", SOURCE / "verify.py", "--native", traced,
                        "--plain", control, "--output", folder], cwd=out, timeout=480,
                       stdout=stream, stderr=subprocess.STDOUT, check=True)
    data["reference"] = reference(folder)
    data["tokens"] = read_tokens(folder)
    raw = folder / "ordinary-raw.tsv"
    data["trace"] = raw.read_text(encoding="ascii").splitlines()
    data["raw"] = digest(raw)
    priority.inspect(folder / "ordinary.dll", out / "reader")
    for mode, (_, names) in MODES.items():
        require(digest(folder / (mode + "-raw.tsv")) == data["raw"], "delegate control flow drift")
        trace = [dict(zip(priority.TRACE, line.split("\t"), strict=True)) for line in sorted(set(data["trace"]))
                 if data["tokens"].get(line.split("\t")[3]) in names]
        _, sites = decode(folder, out / "reader/out/Surface.dll", mode, trace, data["tokens"])
        data["sites"][mode] = sites
        print(mode, "targeted executions", len(sites) * priority.SAMPLES, "declarations", len(names))
    target = out / ARCHIVE.name
    target.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8", newline="\n")
    archived(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("native", "plain", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    options = parser.parse_args()
    try:
        capture(options.native.resolve(strict=True), options.plain.resolve(strict=True), options.out.resolve())
    except (OSError, TypeError, KeyError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Delegate evidence rejected: {exc}")
