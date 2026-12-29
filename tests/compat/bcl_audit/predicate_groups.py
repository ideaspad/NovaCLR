"""Pack identical oracle rows into exact functions; still compare every output mask individually."""
import argparse
from hashlib import sha256
from itertools import groupby
from pathlib import Path
import struct
import subprocess
import sys

from predicate_bits import ORACLE
from migration import require


def encode(values, kind):
    chunks = [tuple(values[i:i + 128]) for i in range(0, len(values), 128)]
    patterns = list(dict.fromkeys(chunks))
    selector = []
    at = 0
    for pattern, copies in groupby(chunks):
        at += sum(1 for _ in copies)
        selector.append(f"        if (group < {at}) return {patterns.index(pattern)};")
    bodies = []
    for index, pattern in enumerate(patterns):
        at = 0
        lines = []
        for value, copies in groupby(pattern):
            at += sum(1 for _ in copies)
            lines.append(f"            if (offset < {at}) return {value};")
        bodies.append(f"        if (pattern == {index}) {{\n" + "\n".join(lines) + "\n        }")
    return f"""
    static int Select{kind}(int group)
    {{
{chr(10).join(selector)}
        return -1;
    }}

    static int Expected{kind}(int pattern, int offset)
    {{
{chr(10).join(bodies)}
        return -1;
    }}

    public static int {kind}Flags(int group)
    {{
        int pattern = Select{kind}(group);
        int first = group << 7;
        int limit = first + 128;
        if (limit > {len(values)}) limit = {len(values)};
        for (int i = first; i < limit; ++i)
            if (Raw{kind}(i) != Expected{kind}(pattern, i - first)) return i + 1;
        return 0;
    }}
"""


def build(work):
    source = Path(__file__).with_name("PredicateBits.cs").read_text(encoding="utf8")
    data = (work / "PredicateBits.out").read_bytes()
    require(sha256(data).hexdigest() == ORACLE, "wrong ungrouped oracle")
    masks = [x for x, in struct.iter_unpack("<i", data)]
    source = source.split("    public static void Main()", 1)[0]
    source = source.replace("HalfFlags(", "RawHalf(").replace("NativeFlags(", "RawNative(")
    source += encode(masks[:65536], "Half") + encode(masks[65536:], "Native")
    source += """
    public static void Main()
    {
        if (IntPtr.Size != 8 || !BitConverter.IsLittleEndian || Environment.Version.ToString() != "10.0.14")
            throw new PlatformNotSupportedException();
        using var output = new BinaryWriter(Console.OpenStandardOutput());
        for (int i = 0; i < 512; i++) output.Write(HalfFlags(i));
        for (int i = 0; i < 1537; i++) output.Write(NativeFlags(i));
    }
}
"""
    (work / "GroupedBits.cs").write_text(source, encoding="utf8")
    subprocess.run([sys.executable, "-B", work / "csc.py", "GroupedBits"], cwd=work, check=True)
    require((work / "GroupedBits.out").read_bytes() == bytes(2049 * 4), "grouped masks do not round-trip")
    print("PASS .NET decoded all 65,536 Half and 196,656 NFloat masks individually")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--work", type=Path, required=True)
    build(parser.parse_args().work.resolve())
