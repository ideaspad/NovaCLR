"""Verify optimized V08 x64 machine edges before running the private test host."""

import hashlib
from pathlib import Path
import re
import struct
import subprocess
import sys


def owned_ranges(base, records):
    # MSVC can split one function when saving another nonvolatile register.
    # Accept contiguous chained fragments only when the embedded parent is
    # an exact earlier runtime-function triple. Mere adjacency is not proof.
    owners = {}
    ranges = {}
    previous_end = 0
    for record, parent in records:
        begin, end, _ = record
        if not previous_end <= begin < end:
            raise ValueError("invalid runtime function ordering")
        if parent is None:
            owner = base + begin
        else:
            owner = owners.get(parent)
            if owner is None or ranges[owner] != base + begin:
                raise ValueError("unverified chained runtime function")
        owners[record] = owner
        ranges[owner] = base + end
        previous_end = end
    return ranges


def function_ranges(image: bytes) -> tuple[int, dict[int, int]]:
    # Inspect only this build's trusted PE32+ executable. .pdata bounds avoid
    # mistaking an adjacent function's call instruction for the caller's.
    pe = struct.unpack_from("<I", image, 0x3C)[0]
    if image[pe:pe + 6] != b"PE\0\0\x64\x86":
        raise ValueError("expected an AMD64 PE image")
    count = struct.unpack_from("<H", image, pe + 6)[0]
    size = struct.unpack_from("<H", image, pe + 20)[0]
    optional = pe + 24
    if size < 144 or struct.unpack_from("<H", image, optional)[0] != 0x20B:
        raise ValueError("expected a PE32+ optional header")
    base = struct.unpack_from("<Q", image, optional + 24)[0]
    pdata, length = struct.unpack_from("<II", image, optional + 112 + 3 * 8)
    sections = [struct.unpack_from("<III", image, optional + size + 40 * i + 12)
                for i in range(count)]

    def offset(address, span):
        files = [raw + address - rva for rva, disk, raw in sections
                 if rva <= address and address + span <= rva + disk]
        if len(files) != 1 or files[0] + span > len(image):
            raise ValueError("unavailable unwind data")
        return files[0]

    def parent(unwind):
        # x64 UNWIND_INFO v1. UNW_FLAG_CHAININFO follows an even number
        # of two-byte unwind slots, including padding for an odd code count.
        header, codes = struct.unpack_from("<BxB", image, offset(unwind, 4))
        if header & 7 != 1 or header >> 3 > 4:
            raise ValueError("unsupported x64 unwind information")
        if header >> 3 != 4:
            return None
        skip = 4 + 2 * (codes + codes % 2)
        return struct.unpack_from("<III", image, offset(unwind, skip + 12) + skip)

    if not length or length % 12:
        raise ValueError("invalid runtime function directory")
    start = offset(pdata, length)
    entries = struct.iter_unpack("<III", image[start:start + length])
    return base, owned_ranges(base, ((entry, parent(entry[2])) for entry in entries))


def verify(dumpbin: str, executable: Path, mode: str) -> str:
    def dump(*args):
        return subprocess.check_output(
            [dumpbin, "/nologo", *args, executable], timeout=45).decode("ascii", errors="replace")

    image = executable.read_bytes()
    base, ranges = function_ranges(image)
    symbols = {
        int(token): base + int(address, 16)
        for address, token in re.findall(
            r"^\s*\d+\s+[\dA-F]+\s+([\dA-F]{8})\s+legacy_(\d+)\b",
            dump("/exports"), re.MULTILINE | re.IGNORECASE)
    }
    tick, damage, armor = (symbols[0x06000001 + index] for index in range(3))
    if len({tick, damage, armor}) != 3 or any(start not in ranges for start in (tick, damage, armor)):
        raise ValueError("missing or aliased legacy procedure boundary")
    disassembly = dump("/disasm:nobytes")
    instructions = [
        (int(address, 16), instruction.strip())
        for address, instruction in re.findall(
            r"^\s*([\dA-F]{16}):[ \t]+([^\r\n]+)", disassembly, re.MULTILINE | re.IGNORECASE)
    ]
    report = [f"MSVC x64 {mode} SHA256 {hashlib.sha256(image).hexdigest()}"]
    for name, start, expected in [
        ("Tick", tick, damage if mode == "direct" else armor),
        ("Damage", damage, armor),
    ]:
        end = ranges[start]
        report.append(f"{name} RVA {start - base:08X}..{end - base:08X}")
        calls = []
        argument = None
        for address, instruction in instructions:
            if not start <= address < end:
                continue
            # Windows x64 passes the second argument (the input i32) in EDX.
            # For the constant case require an immediate after the last call.
            if mode == "folded" and name == "Tick":
                if re.match(r"\w+\s+(?:[er]?dx|d[lh])\s*,", instruction, re.I):
                    argument = instruction
                    report.append(f"  +{address - start:04X} {instruction}")
            if re.match(r"call\s+", instruction, re.I):
                target = re.search(r"\b([\dA-F]{16})\b", instruction, re.I)
                if target:
                    where = int(target[1], 16)
                    report.append(f"  +{address - start:04X} call RVA {where - base:08X}")
                    if where in symbols.values():
                        calls.append(where)
                    if mode == "folded" and name == "Tick" and where == armor:
                        if not re.fullmatch(r"mov\s+edx,\s*(?:0*14h|20)", argument or "", re.I):
                            raise RuntimeError("missing folded argument 20\n" + "\n".join(report))
                else:
                    report.append(f"  +{address - start:04X} {instruction}")
                argument = None
        if calls != [expected]:
            raise RuntimeError(f"unverified {name} edge, expected RVA {expected - base:08X}\n"
                               + "\n".join(report))
    report.append(f"Armor RVA {armor - base:08X}")
    return "\n".join(report)


def main():
    dumpbin, path, baseline, candidate, mode = sys.argv[1:]
    executable = Path(path)
    if mode not in ("direct", "inline", "folded"):
        raise ValueError("unknown legacy mode")
    evidence = verify(dumpbin, executable, mode)
    print(evidence, flush=True)
    completed = subprocess.run(
        [executable, baseline, candidate, mode], timeout=40, stdout=subprocess.PIPE, text=True)
    print(completed.stdout, end="")
    completed.check_returncode()
    executable.with_suffix(".evidence.txt").write_text(
        evidence + "\n" + completed.stdout, encoding="utf-8")


if __name__ == "__main__":
    main()
