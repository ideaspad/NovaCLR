"""Replay Priority's mixed stream writers, including JsonDocument/JsonSerializer, on both hosts.

Use the Priority.dll and cases.tsv from the same fresh .NET 10.0.14 priority capture.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from json_writer_il import JSON, REQUIRED_IMAGES, digest, require


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "raw", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    caller = (args.raw / "Priority.dll").resolve()
    digest_caller = digest(caller)
    cases = (args.raw / "cases.tsv").read_text(encoding="utf-8").splitlines()
    selected = [s for s in cases if s.split("\t", 1)[0] in {"Json32Cases", "JsonString32Cases"}]
    require(len(selected) == 39 and len(set(s.split("\t")[1] for s in selected)) == 39,
            "mixed writer fixture set changed")
    tsv = out / "json.tsv"
    tsv.write_text("\n".join(selected) + "\n", encoding="utf-8")
    for file, expected in REQUIRED_IMAGES.items():
        require(digest(args.runtime / file) == expected, f"unexpected framework input: {file}")
    loads = [part for name in ("Microsoft.VisualBasic.Core", "System.Runtime", "System.Private.CoreLib",
                              "System.Memory", "System.Text.Encodings.Web", "System.Text.Json")
             for part in ("--load", (args.runtime / (name + ".dll")).resolve())]
    result = []
    for host in ("priority_plain", "bcl_audit_host"):
        extra = [out / "raw.tsv", out / "managed.tsv"] if host == "bcl_audit_host" else []
        proc = subprocess.run([(args.hosts / (host + ".exe")).resolve(), *loads, caller, tsv, *extra],
                              capture_output=True, cwd=out, timeout=600)
        (out / (host + ".log")).write_bytes(proc.stdout + proc.stderr)
        require(proc.returncode == 0 and proc.stdout.count(b"PASS ") == 39 and
                b"methods=39 rows=195 exceptions=0" in proc.stdout, f"failed {host}")
        result.append(proc.stdout)
    require(result[0] == result[1], "mixed writer results differ between hosts")
    enters = Counter()
    exits = Counter()
    for line in (out / "managed.tsv").read_text(encoding="utf-8").splitlines():
        fields = line.split("\t")
        if fields[5] != JSON or fields[1] != digest_caller:
            continue
        key = fields[0], fields[7]
        if fields[8] == "enter":
            enters[key] += 1
        elif fields[8] in ("return", "unwind"):
            exits[key] += 1
    require(enters == exits, "unbalanced linked writer frames")
    for case, method in (
        ("Json32Cases::CharsKeys", "WriteStartObject"), ("Json32Cases::ValueTokens", "WriteNumberValue"),
        ("Json32Cases::EncodedProperties", "Dispose"), ("JsonString32Cases::Serialize", "get_BytesCommitted"),
        ("JsonString32Cases::Raw", "WriteEndArray"), ("JsonString32Cases::Document", "Flush"),
        ("JsonString32Cases::SplitUtf8", "get_BytesPending")
    ):
        key = case, "System.Text.Json.Utf8JsonWriter::" + method
        require(enters[key] >= 5, f"missing linked writer call: {key}")
    for row in selected:
        cls, name = row.split("\t")[:2]
        if (cls == "Json32Cases" and name != "RejectIndent") or name in (
            "Document", "Node", "Serialize", "Raw", "Segments", "MissingRaw", "InvalidRaw", "EmptyRaw",
            "SplitUtf16", "SplitUtf8", "MixedSegments", "RawIndented"
        ):
            key = f"{cls}::{name}", "System.Text.Json.Utf8JsonWriter::.ctor"
            require(enters[key] >= 5, f"writer construction lost managed execution: {key}")
    print(f"Mixed JSON stream PASS: 39 methods / 195 rows, {sum(enters.values())} direct IL calls")


if __name__ == "__main__":
    main()
