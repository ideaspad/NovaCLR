"""Join literal behavior evidence by declaration. Never grant direct field-load credit."""
import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from assign import digest, PACK_VERSION, require, SDK, write_csv
import evidence
import literal_evidence as raw
import preflight
import priority
import protected

HERE = Path(__file__).resolve().parent
FIXTURE = priority.FIXTURE
HOSTS = {"native": "compat_priority.exe", "plain": "priority_plain.exe"}
INFO = "8a2738c219da0feea93a3ac73b0f197f5b0994f2c977beafd122986260f1c51f"
INLINE = "de2a3afd271b5f0464952941da6c220045047a44cb02a4fbd36b375e8c51b67d"
SURFACE = "e8a786b9add916963a72f2b0f0d3c169633fec4fb810aa5e4d65f17d64c88071"
NAMES = ("Literal", "Static", "Init", "Flags", "Value", "Type")
FIELDS = 46
INLINE_METHODS = 5577
CONTROLS = ("ReadOnlyValue", "Control")
INFO_FILES = ("LiteralInfo.dll", "fields.tsv", "cases.tsv", "reject.tsv", "oracle.out", "oracle.err",
              "native.out", "plain.out", "native.err", "plain.err", "raw.tsv", "reject-raw.tsv",
              "reject-native.out", "reject-plain.out", "reject-native.err", "reject-plain.err")
INLINE_FILES = ("Inline.dll", "fields.tsv", "cases.tsv", "native.log", "plain.log", "reference.log")


def sources():
    return {str(p.relative_to(FIXTURE).as_posix()): digest(p)
            for suite in ("literal_info", "literals") for p in sorted((FIXTURE / suite).iterdir())
            if p.suffix in (".csproj", ".cs") or p.name == "verify.py"}


def artifacts(root):
    return {f"{suite}/{file}": digest(root / suite / file)
            for suite, files in (("literal_info", INFO_FILES), ("literals", INLINE_FILES)) for file in files}


def capture(native, plain, surface, out):
    out.mkdir(parents=True)
    for label, file in (("native", native), ("plain", plain)):
        shutil.copyfile(file, out / HOSTS[label])
    hosts = {k: digest(out / v) for k, v in HOSTS.items()}
    require(len(set(hosts.values())) == 2, "need two different hosts")
    before = sources()
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}))
    for name in ("literal_info", "literals"):
        extra = ["--surface", surface] if name == "literals" else []
        with (out / (name + ".log")).open("xb") as log:
            subprocess.run([sys.executable, "-B", FIXTURE / name / "verify.py", "--native", out / HOSTS["native"],
                            "--plain", out / HOSTS["plain"], "--output", out / name, *extra],
                           cwd=out, timeout=1350, stdout=log, stderr=subprocess.STDOUT, check=True)
    require(sources() == before, "literal fixture changed")
    summary = {"sdk": SDK, "runtime": PACK_VERSION, "hosts": hosts, "sources": before, "files": artifacts(out)}
    (out / "capture.json").write_text(json.dumps(summary, indent=2, sort_keys=True) + "\n",
                                     encoding="utf-8", newline="\n")


def decode(info, inline):
    require(digest(info) == INFO and digest(inline) == INLINE, "unexpected fixture DLL")
    with tempfile.TemporaryDirectory(prefix="novaclr-literal-semantics-") as tmp:
        work = Path(tmp)
        for path in (HERE / "LiteralSemantics.cs", HERE.parent / "surface/Signatures.cs",
                     HERE.parent / "surface/Surface.csproj"):
            shutil.copyfile(path, work / path.name)
        (work / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}))
        (work / "NuGet.Config").write_text(
            "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
        protected.invoke(work, "build", "Surface.csproj", "-m:1", "-c", "Release", "-o", "out",
                         "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
        rows = protected.invoke(work, "exec", "--fx-version", PACK_VERSION,
                                work / "out/Surface.dll", info, inline).splitlines()
    split = FIELDS * len(NAMES)
    require(len(rows) == split + INLINE_METHODS, "incomplete PE inventory")
    return rows[:split], rows[split:]


def inline_body(value):
    # Roslyn folds 1 to a comparison. The other nonnegative constants
    # select high (zero) or low bits before the XOR with the original input.
    require(0 <= value <= 0xFFFF, "unexpected constant range")
    if value == 1:
        return "0216FE016A6902612A"
    if value <= 8:
        load = bytes([0x16 + value])
    elif value <= 127:
        load = bytes([0x1F, value])
    else:
        load = b"\x20" + value.to_bytes(4, "little")
    return "022C04166A2B" + (bytes([len(load) + 1]) + load).hex().upper() + "6A6902612A"


def lines(path):
    return path.read_text(encoding="utf-8").splitlines()


def inline_evidence(folder, surface, hosts, fields, decoded):
    inventory = surface / "surface.jsonl"
    report = json.loads((folder / "summary.json").read_bytes())
    require(digest(inventory) == report["surface"] == SURFACE and report["hosts"] == hosts and
            report["literal_fields"] == INLINE_METHODS and report["rows_per_host"] == INLINE_METHODS * 5 and
            all(report["files"][name] == digest(folder / name) for name in INLINE_FILES[:3]),
            "inline input mismatch")
    require(lines(folder / "reference.log") == [f"{PACK_VERSION} {INLINE_METHODS}"], "inline oracle mismatch")
    expected = [f"PASS InlineCases::F{i:05d} 5" for i in range(INLINE_METHODS)]
    expected.append(f"NovaCLR priority methods={INLINE_METHODS} rows={INLINE_METHODS * 5} exceptions=0")
    for label in HOSTS:
        require(lines(folder / (label + ".log")) == expected, "incomplete inline host")
    identities, refs = {}, []
    for item in map(json.loads, lines(inventory)):
        if item["kind"] == "assembly":
            identities[item["assembly"]] = item["identity"]
        if item["kind"] == "field" and item["flags"] & 0x47 == 0x46:
            refs.append(item)
    matched = {}
    items = zip(refs, lines(folder / "fields.tsv"), lines(folder / "cases.tsv"), decoded, strict=True)
    for i, (ref, entry, case, code) in enumerate(items):
        name = f"F{i:05d}"
        require(entry.split("\t") == [name, ref["assembly"], ref["type"], ref["name"]],
                "inline field mapping changed")
        key = identities[ref["assembly"]], ref["type"], "field", ref["name"], ref["signature"]
        if key not in fields:
            continue
        value = int(fields[key]["value"])
        method = f"{0x06000001 + i:08X}"
        require(code.split("\t") == [name, method, inline_body(value)] and key not in matched,
                "inline projection mismatch")
        require(case.split("\t") == ["InlineCases", name, str(value), *map(str, raw.INPUTS[1:])],
                "inline value mismatch")
        matched[key] = ("InlineCases::" + name, method)
    require(len(refs) == INLINE_METHODS and fields.keys() == matched.keys(), "missing inline evidence")
    return matched


def trace(name, token, member):
    entry = "LiteralInfo::" + name
    calls = [(5, "28", 1), (15, "6F", 2), (21 if member == 7 else 20, "6F", member)]
    if name.startswith("Type"):
        calls.extend(((26, "6F", 8), (36, "28", 1), (41, "28", 9)))
    return [f"{entry}\tIL_{offset:04X}\t{op}\t0A{rid:06X}\t{entry}\t{token}"
            for offset, op, rid in calls] * len(raw.INPUTS)


def info_evidence(folder, hosts, records, decoded):
    report = json.loads((folder / "summary.json").read_bytes())
    require(report["sdk"] == SDK and report["runtime"] == PACK_VERSION and report["hosts"] == hosts and
            report["fields"] == FIELDS and report["direct_credits_added"] == 0 and
            report["expect_unsupported"] is False, "wrong FieldInfo batch")
    oracle = lines(folder / "oracle.out")
    require(len(oracle) == 278 and not lines(folder / "oracle.err"), "invalid FieldInfo reference")
    cases, hits, passes, tokens = [], [], [], {}
    for i, (field, declaration) in enumerate(zip(records, lines(folder / "fields.tsv"), strict=True)):
        key = raw.key(field)
        task, identity, owner, name, signature = declaration.split("\t")
        require(key == (identity, owner, "field", name, signature) and task == field["task"] and
                key not in tokens, "FieldInfo field mapping changed")
        methods = []
        for j, prefix in enumerate(NAMES):
            index = len(NAMES) * i + j
            entry = f"{prefix}{i:02}"
            token = f"{0x06000001 + index:08X}"
            method, rid, il, *target = decoded[index].split("\t")
            require((method, rid, target) == (entry, token, [identity, owner, name]),
                    "FieldInfo PE target mismatch")
            value = (1, 1, 0, 0x8056, int(field["value"]), 1)[j]
            expected = [str(value ^ x) for x in raw.INPUTS]
            require(oracle[index].split("\t") == [entry, token, il, *expected], "FieldInfo value mismatch")
            cases.append("\t".join(["LiteralInfo", entry, *expected]))
            hits.extend(trace(entry, token, min(7, j + 3)))
            passes.append(f"PASS LiteralInfo::{entry} 5")
            methods.append(token)
        tokens[key] = methods
    passes.append("NovaCLR priority methods=276 rows=1380 exceptions=0")
    require(len(records) == FIELDS and len(decoded) == 276 and lines(folder / "cases.tsv") == cases,
            "invalid FieldInfo vectors")
    require(lines(folder / "raw.tsv") == hits, "invalid FieldInfo call sequence")
    rejected, controls, diagnostics = [], [], []
    for i, name in enumerate(CONTROLS):
        token = f"{0x06000115 + i:08X}"
        values = [str(x ^ (65535 if i else 0)) for x in raw.INPUTS]
        row = oracle[276 + i].split("\t")
        require(row[:2] == [name, token] and row[3:] == values, "incorrect FieldInfo control")
        controls.append("\t".join(["LiteralInfo", name, *values]))
        rejected.extend(trace(name, token, 10 if i else 7))
    for x in raw.INPUTS:
        sentinel = (1 << 31) - 1 if x == -(1 << 31) else -(1 << 31)
        diagnostics.extend((f"LiteralInfo::ReadOnlyValue input={x} expected={x} actual={sentinel} status=5",
                            "  invoke: 0x06000115 IL_0015: GetValue requires a literal field "
                            "[LiteralInfo.dll!LiteralInfo.ReadOnlyValue]"))
    require(lines(folder / "reject.tsv") == controls and lines(folder / "reject-raw.tsv") == rejected,
            "invalid FieldInfo negative control")
    for label in HOSTS:
        require(lines(folder / (label + ".out")) == passes and not lines(folder / (label + ".err")) and
                lines(folder / ("reject-" + label + ".out")) ==
                ["PASS LiteralInfo::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"] and
                lines(folder / ("reject-" + label + ".err")) == diagnostics,
                "unexpected FieldInfo host result")
    require(report["positive"] == dict(methods=276, rows_per_host=1380, status_5_per_host=0,
                                       trace_rows=len(hits)) and
            report["negative"] == dict(methods=2, rows_per_host=10, status_5_per_host=5,
                                       trace_rows=len(rejected)) and
            all(report["artifacts"][f] == digest(folder / f) for f in INFO_FILES), "changed FieldInfo report")
    return tokens


def audit(replay, raw_replay, gate, surface, out):
    hosts = {k: digest(replay / v) for k, v in HOSTS.items()}
    capture_record = json.loads((replay / "capture.json").read_bytes())
    require(capture_record == {"sdk": SDK, "runtime": PACK_VERSION, "hosts": hosts,
                               "sources": sources(), "files": artifacts(replay)}, "semantic replay drift")
    # The underlying audit checks both host binaries, the real reference
    # Constant table, both emitted PEs, every trace and the direct worklist.
    with tempfile.TemporaryDirectory(prefix="novaclr-semantic-audit-") as tmp:
        proof = Path(tmp) / "literals"
        raw.audit(raw_replay, gate, surface, proof)
        for file in ("summary.json", "literal-fields.csv", "remaining.csv"):
            require(digest(proof / file) == digest(gate / "literals" / file), "raw/load supplement mismatch")
    prior = gate / "literals"
    summary = json.loads((prior / "summary.json").read_bytes())
    require(summary["verified_literals"] == FIELDS and summary["direct_credit"] == 0 and
            all(hosts[k] == summary["capture"][k] for k in HOSTS), "different semantic hosts")
    records = preflight.read_rows(prior / "literal-fields.csv")
    fields = {raw.key(r): r for r in records}
    require(len(records) == len(fields) == FIELDS, "duplicate literal record")
    info, inline = replay / "literal_info", replay / "literals"
    ir, compiled = decode(info / "LiteralInfo.dll", inline / "Inline.dll")
    methods = info_evidence(info, hosts, records, ir)
    matches = inline_evidence(inline, surface, hosts, fields, compiled)
    rows = []
    for key, field in fields.items():
        raw_type = "System.Char" if field["signature"] == "Char" else "System.Int32"
        rows.append([field["task"], *key, field["field_def"], field["value"], "8056", 1, 1, 0,
                     field["type"], raw_type, *methods[key], 5, field["reflection"], field["read_method"],
                     field["read_site"], field["reads"], *matches[key], 5, field["load"], field["load_method"],
                     field["load_member"], field["exception"], field["caught"]])
    out.mkdir(parents=True)
    target = out / "semantic-fields.csv"
    write_csv(target, ["task", *evidence.KEY, "field_def", "value", "attributes_hex", "is_literal",
                       "is_static", "is_init_only", "boxed_type", "raw_type",
                       *(n.lower() + "_method" for n in NAMES), "samples_per_method",
                       "raw_entry", "raw_method", "raw_site", "raw_samples", "inline_entry", "inline_method",
                       "inline_samples", "load_entry", "load_method", "load_member", "exception", "caught"], rows)
    result = {"scope": "literal behavior only, no direct load successes", "direct_credit": 0,
              "fields": len(fields), "by_task": dict(Counter(r[0] for r in rows)),
              "field_info_samples_per_host": 1380, "field_info_trace_rows": 4830,
              "inline_samples_per_host": 230, "raw_samples_per_host": 230, "caught_load_samples_per_host": 230,
              "ordinary_storage_rejections_per_host": 5, "control_passes_per_host": 5,
              "preflight_sha256": digest(gate / "summary.json"), "raw_load_sha256": digest(prior / "summary.json"),
              "fields_sha256": digest(target), "capture": capture_record}
    (out / "semantic-summary.json").write_text(json.dumps(result, indent=2, sort_keys=True) + "\n",
                                               encoding="utf-8", newline="\n")
    print("Verified literal declarations", len(fields), "direct credits 0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    for name, options in (("capture", ("native", "plain", "surface", "out")),
                          ("audit", ("replay", "raw-replay", "gate", "surface", "out"))):
        sub = actions.add_parser(name)
        for option in options:
            sub.add_argument("--" + option, type=Path, required=True)
    arguments = vars(parser.parse_args())
    operation = capture if arguments.pop("action") == "capture" else audit
    try:
        operation(**{name: path.resolve() for name, path in arguments.items()})
    except (OSError, KeyError, TypeError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Literal semantics rejected: {exc}")
