"""Compare explicit writable Span<int> and Span<char> overloads on a generated assembly."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from assign import PACK_VERSION, SDK, digest, require
from protected import invoke
import priority
import replay
import srm


MODULE = "SpanRefs"
SUITE = "span_refs"
LABEL = "compat_priority_span_refs"
INTEGERS = 52
CHARACTERS = {"SpanRefs::EnumerateRunes": "0A00003A", "SpanRefs::EnumerateLines": "0A00003E"}
COUNT = INTEGERS + len(CHARACTERS)
ARCHIVE = priority.ARCHIVE / "span-refs.json"
SOURCE = priority.ARCHIVE / "span_refs"
RUNTIME = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
MEMORY = "System.Memory, Version=10.0.0.0, Culture=neutral, PublicKeyToken=cc7b13ffcd2ddd51"
COLLECTIONS = "System.Collections, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
COMPARER = "class [System.Collections]System.Collections.Generic.Comparer`1"
SEARCH = "method<Int32,class [System.Runtime]System.Collections.Generic.IComparer`1<Int32>>"


def is_target(row):
    return row["opcode"] == "28" and (row["token"].startswith("2B") or
                                      row["token"] == CHARACTERS.get(row["caller"]))


def inputs():
    return {"oracle": replay.source_digest("coverage/span_refs"),
            "consumer": digest(priority.FIXTURE / "consumer.c")}


def prepare(folder):
    folder.mkdir()
    (folder / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    (folder / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    for path in (SOURCE / "Oracle.csproj", SOURCE / "Program.cs"):
        shutil.copyfile(path, folder / path.name)
    invoke(folder, "build", "Oracle.csproj", "-m:1", "-c", "Release", "-o", "out",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", folder / "NuGet.Config")
    result = invoke(folder, "exec", "--fx-version", PACK_VERSION, folder / "out/Oracle.dll")
    require(result.strip() == f"{PACK_VERSION} {COUNT}", "wrong SpanRefs reference")
    return srm.reference(folder, MODULE)


def check_rows(rows):
    entries = {r["entry"] for r in rows}
    priority.check_trace(rows, entries)
    require(len(entries) == COUNT and len(rows) == 133, "wrong SpanRefs entry or site count")
    raw = hashlib.sha256()
    bindings = set()
    for i in range(1, COUNT + 1):
        sites = sorted((r for r in rows if r["method"] == f"{0x06000000 + i:08X}"),
                       key=lambda r: int(r["site"][3:], 16))
        if i > INTEGERS:
            require(len(sites) == 5 and sites[0]["opcode"] == "73" and
                    sites[0]["token"] == "0A000039" and is_target(sites[1]) and
                    sites[1]["caller"] in CHARACTERS, "wrong SpanRefs character target")
            target = sites[1]
            require(all(r["opcode"] == "28" and int(r["token"], 16) == int(target["token"], 16) + j
                        for j, r in enumerate(sites[2:], 1)), "wrong SpanRefs enumerator")
        else:
            require(len(sites) in (2, 3), "wrong SpanRefs call count")
            target = sites[-1]
            require(target["opcode"] == "28" and target["token"] == f"{0x2B000000 + i:08X}" and
                    target["caller"].startswith(MODULE + "::"), "wrong SpanRefs MethodSpec")
        require(all(r["caller"] == r["entry"] == target["caller"] and
                    re.fullmatch("[a-f0-9]{64}", r["binding"]) for r in sites),
                "inconsistent SpanRefs caller")
        if i == INTEGERS:
            require(target["caller"] == "SpanRefs::BinarySearch_XD" and len(sites) == 3 and
                    sites[1]["opcode"] == "28" and sites[1]["token"] == "0A000004",
                    "missing SpanRefs comparer")
        constructors = sites[:1] if i >= INTEGERS else sites[:-1]
        require(all(r["opcode"] == "73" and r["token"].startswith("0A") for r in constructors),
                "wrong SpanRefs preparation")
        bindings.add(target["binding"])
        execution = "".join("\t".join(row[key] for key in priority.TRACE) + "\n" for row in sites)
        raw.update(execution.encode("ascii") * priority.SAMPLES)
    require(len(bindings) == COUNT, "duplicate writable Span overload")
    return raw.hexdigest()


def archived(path=ARCHIVE):
    data = json.loads(path.read_bytes())
    require(data["sdk"] == SDK and data["runtime"] == PACK_VERSION and data["inputs"] == inputs(),
            "SpanRefs source drift")
    require(set(data["reference"]) == {"SpanRefs.dll", "cases.tsv", "sites.tsv"}, "wrong SpanRefs reference")
    for stamp in (data["native"], data["plain"], *data["reference"].values()):
        require(re.fullmatch("[0-9a-f]{64}", stamp) and stamp != "0"*64, "invalid SpanRefs digest")
    require(data["native"] != data["plain"] and data["raw"] == check_rows(data["sites"]),
            "SpanRefs host or trace mismatch")
    return data


def bindings(path=ARCHIVE):
    return priority.bindings(row for row in archived(path)["sites"] if is_target(row))


def character_target(selected, caller):
    sequence = [r for r in selected if r["caller"] == caller]
    ctor, target, move, current, value = sequence
    rune = caller == "SpanRefs::EnumerateRunes"
    iterator = "System.Text.SpanRuneEnumerator" if rune else "System.Text.SpanLineEnumerator"
    item = "[System.Runtime]System.Text.Rune" if rune else "[System.Runtime]System.ReadOnlySpan`1<Char>"
    require(ctor["op"] == "73" and ctor["name"] == ".ctor" and ctor["identity"] == RUNTIME and
            ctor["instantiation"] == "valuetype [System.Runtime]System.Span`1<Char>" and
            ctor["signature"] == "cc=20 arity=0 required=1 (!0[])->Void", "wrong character view")
    require(target["name"] == caller.split("::")[1] and target["type"] == "System.MemoryExtensions" and
            target["token"] == CHARACTERS[caller] and target["identity"] == MEMORY and
            target["signature"] == "cc=00 arity=0 required=1 (valuetype [System.Runtime]System.Span`1<Char>)"
                                   f"->valuetype [System.Memory]{iterator}", "wrong writable character overload")
    require(all(r["type"] == iterator and r["identity"] == MEMORY for r in (move, current)) and
            move["name"] == "MoveNext" and move["signature"] == "cc=20 arity=0 required=0 ()->Boolean" and
            current["name"] == "get_Current" and
            current["signature"] == f"cc=20 arity=0 required=0 ()->valuetype {item}" and
            value["identity"] == RUNTIME and value["name"] == ("get_Value" if rune else "get_Length") and
            value["type"] == ("System.Text.Rune" if rune else "System.ReadOnlySpan`1") and
            value["signature"] == "cc=20 arity=0 required=0 ()->Int32", "wrong character iterator")
    return target


def select(calls, rows, folder):
    selected, stamps = priority.join(calls, rows, {r["entry"] for r in rows})
    chars = [character_target(selected, caller) for caller in CHARACTERS]
    selected = [r for r in selected if r["caller"] not in CHARACTERS]
    targets = [call for call in selected if call["op"] == "28" and call["token"].startswith("2B")]
    for call in targets:
        require(call["identity"] == MEMORY and call["type"] == "System.MemoryExtensions" and
                " (valuetype [System.Runtime]System.Span`1<!!0>," in call["signature"] and
                call["instantiation"] in ("method<Int32>", "method<Int32,Int32>", SEARCH),
                "wrong writable Span declaration")
    # The default comparer is input to the last MethodSpec. Check the
    # getter independently; it is not a writable Span overload.
    getter, = [call for call in selected if call["op"] == "28" and call["token"].startswith("0A")]
    search, = [call for call in targets if call["instantiation"] == SEARCH]
    require(getter["caller"] == search["caller"] == "SpanRefs::BinarySearch_XD" and
            search["name"] == "BinarySearch" and getter["identity"] == COLLECTIONS and
            getter["type"] == "System.Collections.Generic.Comparer`1" and getter["name"] == "get_Default" and
            getter["signature"] == f"cc=00 arity=0 required=0 ()->{COMPARER}<!0>" and
            getter["instantiation"] == COMPARER + "<Int32>", "unexpected comparer getter")
    # Constructors are needed to supply real array-backed views. Verify them
    # against the DLL but retain only the target MethodSpecs in the index.
    setup = Counter()
    for call in selected:
        if call["op"] == "73":
            require(call["name"] == ".ctor" and call["identity"] == RUNTIME and
                    call["instantiation"] == f"valuetype [System.Runtime]{call['type']}<Int32>",
                    "wrong SpanRefs constructor")
            setup[call["type"], call["signature"]] += 1
    array = "cc=20 arity=0 required=1 (!0[])->Void"
    sliced = "cc=20 arity=0 required=3 (!0[],Int32,Int32)->Void"
    require(setup == {("System.Span`1", array): INTEGERS, ("System.ReadOnlySpan`1", array): 16,
                      ("System.ReadOnlySpan`1", sliced): 2}, "unexpected SpanRefs construction")
    targets.extend(chars)
    observed = {"\t".join(row[k] for k in priority.TRACE) for row in rows if is_target(row)}
    expected = (folder / "sites.tsv").read_text(encoding="ascii").splitlines()
    require(len(targets) == len(expected) == COUNT and observed == set(expected), "missing SpanRefs calls")
    return [dict(r, suite=SUITE) for r in targets], stamps


def rebuild(work, reader, path=ARCHIVE):
    report = archived(path)
    folder = work / "span_refs/priority"
    folder.parent.mkdir()
    require(prepare(folder) == report["reference"], "SpanRefs assembly or reference changed")
    lines = invoke(work, "exec", "--fx-version", PACK_VERSION, reader, folder / "SpanRefs.dll")
    calls = [r for r in map(json.loads, lines.splitlines()) if r["suite"] == "priority"]
    return select(calls, report["sites"], folder)[0]


def capture(native, plain, out):
    out.mkdir(parents=True)
    folder = out / "priority"
    prior = inputs()
    reference = prepare(folder)
    traced, control = out / "compat_priority.exe", out / "priority_plain.exe"
    shutil.copyfile(native, traced)
    shutil.copyfile(plain, control)
    require(digest(traced) != digest(control), "same SpanRefs host twice")
    expected = []
    for line in (folder / "cases.tsv").read_text(encoding="utf-8").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == MODULE and len(values) == priority.SAMPLES, "malformed reference")
        expected.append(f"PASS {owner}::{name} {priority.SAMPLES}")
    require(len(set(expected)) == len(expected) == COUNT, "incomplete SpanRefs reference")
    expected.append(f"NovaCLR priority methods={COUNT} rows={COUNT * priority.SAMPLES} exceptions=0")
    for host, args in ((traced, ["raw.tsv"]), (control, [])):
        result = subprocess.run([host, "SpanRefs.dll", "cases.tsv", *args], cwd=folder,
                                capture_output=True, timeout=240)
        (out / (host.stem + ".log")).write_bytes(result.stdout + result.stderr)
        require(not result.returncode and not result.stderr and result.stdout.decode().splitlines() == expected,
                f"SpanRefs host failed: {host}")
    require(reference == srm.reference(folder, MODULE), "changed SpanRefs input")
    raw = folder / "raw.tsv"
    rows = [dict(zip(priority.TRACE, line.split("\t"), strict=True))
            for line in sorted(set(raw.read_text(encoding="ascii").splitlines()))]
    calls = priority.inspect(folder / "SpanRefs.dll", out / "reader")
    _, stamps = select(calls, rows, folder)
    data = {"sdk": SDK, "runtime": PACK_VERSION, "inputs": prior, "reference": reference,
            "native": digest(traced), "plain": digest(control), "raw": digest(raw),
            "sites": [dict(zip((*priority.TRACE, "binding"), row, strict=True)) for row in stamps]}
    target = out / ARCHIVE.name
    target.write_text(json.dumps(data, sort_keys=True, indent=2) + "\n", encoding="utf-8", newline="\n")
    archived(target)
    print("SpanRefs.dll SHA256", reference["SpanRefs.dll"])
    print(expected[-1], "writable declarations", COUNT)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    try:
        root = options.output.resolve() if options.output else Path(tempfile.mkdtemp(prefix="spanrefs-")) / "run"
        capture(options.native.resolve(strict=True), options.plain.resolve(strict=True), root)
        if not options.output:
            shutil.rmtree(root.parent)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as exc:
        if getattr(exc, "stdout", None):
            print(exc.stdout, file=sys.stderr)
        sys.exit(f"SpanRefs rejected: {exc}")
