"""Bind executed priority IL sites to their actual external metadata references."""

import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from assign import PACK_VERSION, ROOT, SDK, digest, require, write_csv
from protected import invoke
import replay

HERE = Path(__file__).resolve().parent
FIXTURE = ROOT / "tests/compat/priority"
ARCHIVE = ROOT / "tests/compat/coverage"
SOURCE = "compat_priority"
TRACE = ("caller", "site", "opcode", "token", "entry", "method")
FIELDS = {"7B", "7C", "7D", "7E", "7F", "80"}
OPS = FIELDS | {"28", "6F", "73"}
ENTRY = r"[A-Za-z_]\w*Cases::[A-Za-z_]\w*"
SAMPLES = 5


def binding(identity, owner, name, signature, instantiation):
    # Keep the archive compact. This includes the full declaring AssemblyRef
    # and the exact signature, even for an accessor of an indexed property.
    data = [identity, owner, name, signature, instantiation]
    return hashlib.sha256("\0".join(data).encode()).hexdigest()


def bindings(rows):
    return {(row["caller"] + "#" + row["method"], row["site"], row["opcode"], row["binding"])
            for row in rows}


def site(row):
    stamp = binding(*(row[k] for k in ("identity", "type", "name", "signature", "instantiation")))
    return row["caller"] + "#" + row["method"], row["site"], row["op"], stamp


def check_claim(row, sites):
    raw = binding(*(row[k] for k in ("assembly_identity", "type", "member_ref", "call_signature",
                                    "instantiation")))
    require((row["caller"], row["site"], row["opcode"], raw) in sites, "unverified priority claim")
    if row["kind"] == "property":
        require(row["member_ref"] in ("get_" + row["name"], "set_" + row["name"]),
                "wrong priority accessor name")
        match = re.fullmatch(r"cc=(08|28) arity=0 required=(\d+) \((.*)\)->(.+)", row["signature"])
        require(match, "unsupported priority property")
        convention, count, parameters, value = match.groups()
        if row["member_ref"].startswith("set_"):
            parameters = parameters + ("," if parameters else "") + value
            count, value = str(int(count) + 1), "Void"
            # init-only setters carry the required custom modifier on the
            # return type. It is absent from the Property row itself. The
            # exact modified signature must also match the trace above.
            init = "modreq([System.Runtime]System.Runtime.CompilerServices.IsExternalInit) Void"
            if row["call_signature"].endswith("->" + init):
                value = init
        method = "00" if convention == "08" else "20"
        require(row["call_signature"] ==
                f"cc={method} arity=0 required={count} ({parameters})->{value}",
                "priority property signature mismatch")
    elif row["kind"] == "event":
        event = row["signature"]
        if not event.startswith("class "):
            event = "class " + event
        require(row["member_ref"] in ("add_" + row["name"], "remove_" + row["name"]) and
                row["call_signature"] in {f"cc={cc} arity=0 required=1 ({event})->Void"
                                          for cc in ("00", "20")}, "priority event mismatch")
    else:
        kind = "field" if row["opcode"] in FIELDS else (
            "constructor" if row["member_ref"] == ".ctor" else "method")
        require(row["kind"] == kind, "priority member kind mismatch")
        require(row["member_ref"] == row["name"] and row["call_signature"] == row["signature"],
                "priority member mismatch")


def check_storage(op, flags):
    require(op in FIELDS and type(flags) is int and not flags & 0x40 and
            bool(flags & 0x10) == (op in ("7E", "7F", "80")), "unverified priority field storage")


def resolve(call, index):
    items, accessors = index
    op, identity, owner, name, signature = (call[k] for k in ("op", "identity", "type", "name", "signature"))
    require(op in OPS, "unexpected priority opcode")
    if op in FIELDS:
        key = identity, owner, "field", name, signature
        require(key in items, "unknown priority field")
        flags = items[key][3]
        # Both inventories now carry verified FieldDef attributes. Family
        # visibility alone does not imply static or instance storage.
        check_storage(op, flags)
        return key
    require((op != "73" or name == ".ctor") and
            (name != ".ctor" or op in ("28", "73")) and
            (op != "6F" or signature.startswith(("cc=20 ", "cc=30 "))),
            "wrong priority calling convention")
    access = identity, owner, "accessor", name, signature
    if name.startswith(("get_", "set_", "add_", "remove_")):
        require(access in accessors, "missing priority accessor")
        # MethodSemantics is authoritative, including setter-only properties
        # and indexer overloads with the same metadata name.
        operation, member = name.split("_", 1)
        category = "property" if operation in ("get", "set") else "event"
        prefix = identity, owner, category, member
        candidates = [key for key in items if key[:4] == prefix and accessors[access] in items[key][3]]
        require(len(candidates) == 1, f"priority accessor has no unique {category}")
        return candidates[0]
    key = identity, owner, "constructor" if name == ".ctor" else "method", name, signature
    require(key in items, f"unknown priority member {key}")
    return key


def build_reader(work):
    work.mkdir()
    for path in (HERE / "Calls.cs", ARCHIVE / "FamilyCases.cs", HERE.parent / "surface/Surface.csproj",
                 HERE.parent / "surface/Signatures.cs"):
        shutil.copyfile(path, work / path.name)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    (work / "global.json").write_text(
        json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
    invoke(work, "build", "Surface.csproj", "-m:1", "-c", "Release", "-o", "out",
           "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    return work / "out/Surface.dll"


def inspect(dll, work, reader=None):
    if reader is None:
        reader = build_reader(work)
    target = work / "priority" / dll.name
    target.parent.mkdir(exist_ok=True)
    shutil.copyfile(dll, target)
    lines = invoke(work, "exec", "--fx-version", PACK_VERSION, reader, target)
    return [row for row in map(json.loads, lines.splitlines()) if row["suite"] == "priority"]


def read_trace(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        require(tuple(reader.fieldnames or ()) == TRACE, "unexpected trace header")
        return list(reader)


def check_trace(rows, entries):
    seen = set()
    for row in rows:
        require(set(row) in (set(TRACE), set(TRACE) | {"binding"}) and
                all(isinstance(row[k], str) and row[k] for k in row) and
                row["entry"] in entries and row["caller"] and
                re.fullmatch(r"06[0-9A-F]{6}", row.get("method", "")) and
                re.fullmatch(r"IL_[0-9A-F]{4,8}", row.get("site", "")) and
                re.fullmatch(r"(04|06|0A|2B)[0-9A-F]{6}", row.get("token", "")) and
                row.get("opcode") in OPS, "invalid trace record")
        key = row["entry"], row["method"], row["site"]
        require(key not in seen, "duplicate traced invocation")
        seen.add(key)
    require(seen, "empty trace")


def join(calls, rows, entries):
    """Require an observed IL boundary, method, token and opcode. Never infer a branch."""
    wrappers = [call["caller"] for call in calls if call.get("entry")]
    require(sorted(wrappers) == sorted(entries), "host and DLL entry sets differ")
    references = {}
    for call in calls:
        if call.get("entry"):
            continue
        loc = call["method"], call["site"]
        require(loc not in references, "duplicate decoded location")
        references[loc] = call
    check_trace(rows, entries)
    selected, stamps = {}, []
    for trace in rows:
        loc = trace["method"], trace["site"]
        if trace["token"][:2] in ("04", "06"):
            require(loc not in references, "local token replaced an external reference")
            continue
        call = references.get(loc)
        require(call and call["op"] == trace["opcode"] and call["token"] == trace["token"] and
                call["caller"] == trace["caller"], "traced site does not match DLL")
        if call.get("local"):
            allowed = {"method": ("2B",), "type": ("0A", "2B"), "array": ("0A",),
                       "vararg": ("0A",) if trace["opcode"] == "28" else ()}
            require("binding" not in trace and trace["token"][:2] in allowed.get(call["local"], ()),
                    "non-declaration claimed as external")
            continue
        require(call["flags"] == 0, "unexpected AssemblyRef flags")
        fingerprint = binding(*(call[k] for k in ("identity", "type", "name", "signature", "instantiation")))
        if "binding" in trace:
            require(fingerprint == trace["binding"], "traced signature changed")
        stamps.append([*(trace[k] for k in TRACE), fingerprint])
        selected[loc] = call
    require(selected, "no external calls in trace")
    return [selected[k] for k in sorted(selected)], sorted(stamps)


def check_pass(log):
    names = []
    for line in log.splitlines():
        if line.startswith("PASS "):
            match = re.fullmatch(rf"PASS ({ENTRY}) {SAMPLES}", line)
            require(match, "invalid priority pass line")
            names.append(match[1])
    require(names and len(set(names)) == len(names), "missing or duplicate priority pass")
    expected = f"NovaCLR priority methods={len(names)} rows={SAMPLES * len(names)} exceptions=0"
    require([s for s in log.splitlines() if s.startswith("NovaCLR priority ")] == [expected],
            "incomplete priority replay")
    return sorted(names)


def inputs():
    return {
        "fixture_sha256": replay.source_digest("priority"),
        "consumer_sha256": digest(FIXTURE / "consumer.c"),
    }


def archived(folder=ARCHIVE):
    summary = json.loads((folder / "priority-summary.json").read_bytes())
    require(summary["sdk"] == SDK and summary["runtime"] == PACK_VERSION and
            summary["inputs"] == inputs(), "priority source or SDK drift")
    path = folder / "priority-sites.csv"
    require(digest(path) == summary["sites_sha256"], "priority sites drift")
    entries = summary["entries"]
    require(entries and entries == sorted(set(entries)) and all(re.fullmatch(ENTRY, n) for n in entries)
            and summary["rows"] == SAMPLES * len(entries), "incomplete priority entries")
    for field in ("dll_sha256", "native_sha256", "plain_sha256", "cases_sha256", "trace_sha256"):
        value = summary[field]
        require(re.fullmatch("[a-f0-9]{64}", value) and value != "0"*64, "invalid priority digest")
    require(summary["native_sha256"] != summary["plain_sha256"], "same priority host used twice")
    with path.open(encoding="utf-8", newline="") as stream:
        reader = csv.DictReader(stream)
        require(tuple(reader.fieldnames or ()) == (*TRACE, "binding"), "invalid priority archive header")
        rows = list(reader)
    check_trace(rows, set(entries))
    require(all(r["token"].startswith(("0A", "2B")) and re.fullmatch("[0-9a-f]{64}", r["binding"])
                for r in rows), "invalid external trace")
    return summary, rows


def capture(native, plain, out):
    require(not out.exists(), "priority output already exists")
    out.mkdir(parents=True)
    prior = inputs()
    result = out / "raw"
    with tempfile.TemporaryDirectory(prefix="nclr-priority-") as tmp:
        work = Path(tmp)
        exe = work / "compat_priority.exe"
        control = work / "priority_plain.exe"
        shutil.copyfile(native, exe)
        shutil.copyfile(plain, control)
        require(digest(exe) != digest(control), "same priority host used twice")
        env = {k: v for k, v in os.environ.items() if k.upper() not in ("PLATFORM", "LIB")}
        env.update(TEMP=str(work), TMP=str(work), DOTNET_PROCESSOR_COUNT="1", PYTHONIOENCODING="utf-8")
        (work / "global.json").write_text(
            json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}), encoding="utf-8")
        run = subprocess.run([sys.executable, "-B", FIXTURE / "verify.py", "--native", exe,
                              "--plain", control, "--output", result], cwd=work, env=env, timeout=1500,
                             stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
        (out / "run.txt").write_text(run.stdout, encoding="utf-8")
        require(run.returncode == 0, f"priority driver failed, see {out / 'run.txt'}")
        entries = check_pass(run.stdout)
        dll = result / "Priority.dll"
        require(run.stdout.splitlines().count("Priority.dll SHA256 " + digest(dll)) == 1,
                "priority host DLL changed")
        calls = inspect(dll, work / "reader")
        trace = result / "trace.tsv"
        _, rows = join(calls, read_trace(trace), entries)
        require(prior == inputs(), "priority input changed during replay")
        sites = out / "priority-sites.csv"
        write_csv(sites, [*TRACE, "binding"], rows)
        summary = {
            "sdk": SDK, "runtime": PACK_VERSION, "inputs": prior, "entries": entries,
            "rows": len(entries) * SAMPLES, "dll_sha256": digest(dll),
            "native_sha256": digest(exe), "plain_sha256": digest(control),
            "cases_sha256": digest(result / "cases.tsv"), "trace_sha256": digest(trace),
            "sites_sha256": digest(sites),
        }
        (out / "priority-summary.json").write_text(
            json.dumps(summary, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        archived(out)
        print(f"priority passed: methods={len(entries)} rows={summary['rows']} external={len(rows)}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--native", type=Path, required=True)
    cli.add_argument("--plain", type=Path, required=True)
    cli.add_argument("--out", type=Path, required=True)
    args = cli.parse_args()
    try:
        capture(args.native.resolve(strict=True), args.plain.resolve(strict=True), args.out.resolve())
    except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Priority evidence rejected: {exc}")
