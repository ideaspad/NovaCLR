"""TASK-049/052. Strict offline review of Windows x64 and Node Wasm32 C ABI evidence.

Use the same trusted checkout and independent summary.json pin as check_pair.py.
When the run declares cached inputs, also supply their original directory and
separately retained digest with --reuse-inputs and --reuse-sha256. No compiler,
client or runtime is launched. This verifies retained files only. Embedded-file
layout checks target the paired Emscripten 3.1.56 -O1 build.

  python -B check_pair_artifacts.py --install DIR --out WASM_DIR --sha256 PIN

Exit codes are 0 for a match, 1 for rejected evidence and 2 for invalid usage.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

import check_pair
from check_pair import SUITES, require
from wasm import digest, reusable_inputs


STATIC_FILES = ("StaticExec.dll", "statics.txt", "readonly.dll", "mismatch.dll")
TOP = {"source_sha256", "interpreter", "subject", "backend", "optimization", "library",
       "windows_library", "header", "node", "emcc", "suites"}
ROW = {"inputs", "client", "wasm", "js", "exe", "lines", "normalized_output"}
UNSHARED = {"typed_handlers", "linq_exec"}


def unique(pairs):
    record = {}
    for key, value in pairs:
        require(key not in record, f"duplicate JSON field {key}")
        record[key] = value
    return record


def read_record(folder, pin):
    payload = (folder / "summary.json").read_bytes()
    require(hashlib.sha256(payload).hexdigest() == pin, "summary digest")
    doc = json.loads(payload, object_pairs_hook=unique)
    require(isinstance(doc, dict), "expected summary object")
    return doc


def check_metadata(report):
    require(SUITES["generic_static_exec"] == STATIC_FILES, "four static inputs required")
    require(set(report) in (TOP, TOP | {"reused_inputs"}), "unexpected report fields")
    require(report["subject"] == "NovaCLR C ABI static interpreter", "execution subject")
    require(re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", report["node"]), "Node version")
    require(re.fullmatch(r"emcc \(Emscripten gcc/clang-like replacement \+ linker emulating GNU ld\) "
                         r"3\.1\.56 \([0-9a-f]{40}\)", report["emcc"]), "Emscripten toolchain")
    require(isinstance(report["suites"], dict) and set(report["suites"]) == set(SUITES), "suite inventory")
    for name, files in SUITES.items():
        row = report["suites"][name]
        require(isinstance(row, dict) and set(row) == ROW, name + " unexpected fields")
        require(type(row["lines"]) is int and row["lines"] > 0, name + " positive line count")
        require(isinstance(row["inputs"], dict) and set(row["inputs"]) == set(files),
                name + " input inventory")
    inputs = report["suites"]["generic_static_exec"]["inputs"]
    require(len({inputs[f] for f in STATIC_FILES if f.endswith(".dll")}) == 3,
            "generic_static_exec distinct negative images")


def check_cache(report, prior, prior_pin):
    declared = "reused_inputs" in report
    require(declared == (prior is not None) == (prior_pin is not None), "prior input proof required only for reuse")
    if not declared:
        return 0
    names = sorted(set(SUITES) - UNSHARED)
    require(report["reused_inputs"] == {"summary_sha256": prior_pin, "suites": names},
            "prior fixture declaration")
    read_record(prior, prior_pin)
    # Preserve wasm.py's input-only contract. Never consult earlier execution
    # results or client binaries, and never reuse the two generated oracles.
    verified = reusable_inputs(prior, prior_pin)
    require(sorted(verified) == names, "reused suites")
    for name in names:
        paths, hashes = verified[name]
        require(tuple(p.name for p in paths) == SUITES[name] and
                report["suites"][name]["inputs"] == hashes, name + " changed cached input")
    return sum(len(verified[name][0]) for name in names)


def u32(data, pos):
    """Read a WebAssembly u32 without trusting declared section sizes."""
    result = 0
    for shift in range(0, 35, 7):
        require(pos < len(data), "truncated Wasm integer")
        byte = data[pos]
        pos += 1
        result |= (byte & 0x7f) << shift
        if byte < 0x80:
            require(result < 2**32, "Wasm integer overflow")
            return result, pos
    raise ValueError("invalid Wasm integer")


def segments(data):
    count, pos = u32(data, 0)
    active = []
    for _ in range(count):
        kind, pos = u32(data, pos)
        require(kind in (0, 1, 2), "unsupported Wasm data segment")
        if kind == 2:
            memory, pos = u32(data, pos)
            require(memory == 0, "unexpected Wasm memory index")
        if kind != 1:
            # The paired Emscripten 3.1.56 build uses nonnegative i32.const
            # offsets. Accept only this profile. Never allocate by address.
            require(data[pos:pos + 1] == b"\x41", "unexpected Wasm data offset")
            address, pos = u32(data, pos + 1)
            require(not (data[pos - 1] & 0x40) and address < 2**31 and
                    data[pos:pos + 1] == b"\x0b", "invalid Wasm data offset")
            pos += 1
        size, pos = u32(data, pos)
        require(size <= len(data) - pos, "truncated Wasm data segment")
        if kind != 1 and size:
            active.append((address, data[pos:pos + size]))
        pos += size
    require(pos == len(data), "trailing Wasm data bytes")
    active.sort(key=lambda entry: entry[0])
    end = 0
    for address, block in active:
        require(address >= end and address + len(block) <= 2**32, "overlapping Wasm initializers")
        end = address + len(block)
    return active


def initial_data(module):
    require(module[:8] == b"\0asm\1\0\0\0", "Wasm module header")
    pos = 8
    found = None
    while pos < len(module):
        kind = module[pos]
        size, pos = u32(module, pos + 1)
        require(size <= len(module) - pos, "truncated Wasm section")
        if kind == 11:
            require(found is None, "duplicate Wasm data section")
            found = segments(module[pos:pos + size])
        pos += size
    require(found, "missing active Wasm data")
    return found


def check_embedded(module, files):
    """Match the exact path, byte count and contents of each embedded input.

    For this -O1 profile Emscripten packs the ordered path and file bytes
    together, followed by a word-aligned table of (path, size, data) triples
    and a null path. These are linear-memory offsets, not file offsets.
    """
    entries = [(b"/" + name.encode("ascii") + b"\0", files[name]) for name in sorted(files)]
    require(entries and all(body for _, body in entries), "empty embedded input")
    packed = b"".join(tag + body for tag, body in entries)
    matches = []
    for address, block in initial_data(module):
        start = block.find(packed)
        if start == -1:
            continue
        require(block.find(packed, start + 1) == -1, "ambiguous embedded payload")
        cursor = address + start
        table = bytearray()
        for tag, body in entries:
            table.extend(struct.pack("<III", cursor, len(body), cursor + len(tag)))
            cursor += len(tag) + len(body)
        table.extend(b"\0" * 4)
        padding = -cursor % 4
        pos = cursor + padding - address
        require(block[pos - padding:pos] == b"\0" * padding and block[pos:pos + len(table)] == table,
                "embedded path, size or data pointer mismatch")
        matches.append(address + pos)
    require(len(matches) == 1, "expected one active embedded input table")
    return matches[0]


def output_records(raw):
    # Match line endings only. splitlines() alone also accepts form feed,
    # vertical tab, NEL and Unicode separators that are not SDK line breaks.
    text = raw.decode("utf-8").replace("\r\n", "\n")
    require(text and not re.search(r"[\r\v\f\x1c-\x1e\x85\u2028\u2029]", text), "invalid output separator")
    return text


def check_client(folder, files):
    require(len(files) > 0, "missing input files")
    with (folder / "client.exe").open("rb") as stream:
        header = stream.read(64)
        require(len(header) == 64 and header[:2] == b"MZ", "Windows executable header")
        stream.seek(int.from_bytes(header[60:64], "little"))
        require(stream.read(6) == b"PE\0\0\x64\x86", "Windows x64 client")
    js = (folder / "client.js").read_text(encoding="utf-8")
    require(re.search(r"""\bwasmBinaryFile\s*=\s*['"]client\.wasm['"]""", js)
            and "__emscripten_fs_load_embedded_files" in js, "Node embedded-file loader")
    check_embedded((folder / "client.wasm").read_bytes(), {f: (folder / f).read_bytes() for f in files})
    windows = output_records((folder / "windows.txt").read_bytes())
    node = output_records((folder / "wasm.txt").read_bytes())
    require(windows == node, "line endings or outputs differ")


def check(out, install, pin, prior=None, prior_pin=None):
    report = read_record(out, pin)
    require(not (install / "manifest.json").exists(), "expected an ordinary Windows CMake install")
    check_metadata(report)
    reused = check_cache(report, prior, prior_pin)
    for name, files in SUITES.items():
        try:
            check_client(out / name, files)
        except ValueError as error:
            raise ValueError(f"{name}: {error}") from error
    # Keep the original byte, source and normalized result checks authoritative.
    check_pair.check(out, install, pin)
    require(digest(out / "summary.json") == pin, "summary changed during review")
    return sum(map(len, SUITES.values())), reused


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True, help="retained Wasm32 run directory")
    parser.add_argument("--install", type=Path, required=True, help="matching CMake install directory")
    parser.add_argument("--sha256", type=str.lower, required=True, help="independent summary.json digest")
    parser.add_argument("--reuse-inputs", type=Path, help="previous run with the cached inputs")
    parser.add_argument("--reuse-sha256", type=str.lower, help="previous summary.json digest")
    args = parser.parse_args()
    if (args.reuse_inputs is None) != (args.reuse_sha256 is None):
        parser.error("use --reuse-inputs and --reuse-sha256 together")
    try:
        files, reused = check(args.out, args.install, args.sha256, args.reuse_inputs, args.reuse_sha256)
    except (ValueError, KeyError, TypeError, OSError, struct.error) as error:
        print(f"Pair evidence rejected: {error}", file=sys.stderr)
        return 1
    print(f"Verified {files} embedded files, {reused} from prior fixtures")
    return 0


if __name__ == "__main__":
    sys.exit(main())
