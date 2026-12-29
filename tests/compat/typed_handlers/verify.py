"""Compile the same C# 14 DLL for a pinned reference and a public-ABI C consumer."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
EXPECTED = [
    "41", "1",
    "-9", "79", "123", "17", "1", "-41", "125", "3", "123", "1234", "12345", "123",
    "1234", "123", "1324", "1324", "1", "32",
    "134526", "189324", "12356", "21", "31", "42", "51",
    "-10", "78", "0", "17", "77", "-160", "1245", "0", "1205", "1234", "1234", "0",
    "135", "124", "1325", "1325", "2", "33",
    "134527", "189325", "12357", "22", "32", "41", "52",
    "21", "21", "4", "17", "5", "656", "1235", "16", "1215", "123", "1234", "16",
    "21", "21", "12", "12", "21", "31",
    "12", "12", "15", "23", "32", "43", "53",
    "LocalFailures.Leaf",
    "System.DivideByZeroException", "System.NullReferenceException",
    "System.DivideByZeroException", "16",
    "1324", "125", "12", "126",
    "15", "1245", "135",
    "1324", "System.OverflowException", "12", "System.NullReferenceException",
]


def build(root):
    for name in ("Handlers", "Oracle"):
        target = root / name
        target.mkdir()
        for ext in (".csproj", ".cs"):
            shutil.copyfile(HERE / (name + ext), target / (name + ext))
    shutil.copyfile(HERE.parent / "csharp14/suite/Spans.cs", root / "Handlers/Spans.cs")
    # Keep the try block over 255 bytes in optimized IL.
    (root / "Handlers/Large.cs").write_text(
        "using System;\npublic static partial class Cases {\n"
        "public static int Large(int x) {\ntry {\nint v = 64 / x;\n"
        + "v = unchecked(v + x);\n" * 160
        + "return v;\n} catch (DivideByZeroException) { return -41; }\n}\n}\n",
        encoding="utf-8",
    )
    # More than 20 short clauses force a fat table. Narrowing it leaves
    # room for extra section headers without changing any RVA or IL byte.
    guards = "".join(
        f"        try {{ if (x == {i}) throw null; }}\n"
        "        catch (NullReferenceException) { trace[0] = trace[0] * 10 + 6; }\n"
        for i in range(10, 28)
    )
    (root / "Handlers/Sections.cs").write_text(
        """using System;
public static partial class Cases
{
    public static int Sections(int x)
    {
        int[] trace = new int[1];
        trace[0] = 1;
        try
        {
            try { Fault(x); }
            finally { trace[0] = trace[0] * 10 + 2; }
        }
        catch (DivideByZeroException) when (Mark(trace, 3, x) == 0) { Mark(trace, 4, x); }
        catch (ArithmeticException) { Mark(trace, 5, x); }
""" + guards + """        return trace[0];
    }
}
""", encoding="utf-8")
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"PLATFORM", "LIB"}}
    sdk = subprocess.check_output(["dotnet", "--version"], cwd=root, env=env,
                                  text=True, timeout=30).strip()
    if not sdk.startswith("10."):
        raise RuntimeError(f"expected .NET 10 SDK, got {sdk}")
    print("SDK", sdk, flush=True)
    subprocess.run(["dotnet", "build", "Oracle", "-c", "Release", "--nologo",
                    "-p:NuGetAudit=false", "--disable-build-servers", "-m:1"],
                   cwd=root, env=env, check=True, timeout=180)
    folder = root / "Oracle/bin/Release/net10.0"
    rows = subprocess.check_output(
        ["dotnet", "--fx-version", "10.0.10", folder / "Oracle.dll"],
        cwd=root, env=env, text=True, timeout=45).splitlines()
    if rows != EXPECTED:
        raise RuntimeError(f"reference changed {rows}")
    return folder / "Handlers.dll", rows


def corrupted(root, dll):
    image = dll.read_bytes()
    seen = set()
    for line in (root / "layout.txt").read_text(encoding="utf-8").splitlines():
        name, *numbers = line.split()
        body, length, count = map(int, numbers)
        seen.add(name)
        il = body + (image[body + 1] >> 4) * 4
        section = (il + length + 3) & ~3
        fat = name == "Large"
        stride = 24 if fat else 12
        size = int.from_bytes(image[section + 1:section + 4], "little")
        if image[section] != (0x41 if fat else 1) or size != count * stride + 4:
            raise RuntimeError(f"unexpected EH layout for {name}")
        clause = section + 4
        width = 4 if fat else 1
        pos = clause + (8 if fat else 4)
        offset_width = 4 if fat else 2
        start = int.from_bytes(image[pos - offset_width:pos], "little")
        extent = start + int.from_bytes(image[pos:pos + width], "little")
        if image[il + extent - 2] != 0xde:  # leave.s
            raise RuntimeError(f"unexpected protected exit in {name}")
        edits = [
            ("operand", pos, (extent - start - 1).to_bytes(width, "little"), 3),
            ("overlap", pos, (extent - start + 1).to_bytes(width, "little"), 3),
            ("branch", il + extent - 2, b"\x2b", 3),
            ("enter", il + extent - 1, b"\x00", 3),
        ]
        if name == "Nested":
            # Outer try ends inside the first handler, after its initial pop.
            edits.append(("cross", pos + stride, bytes([extent + 1]), 3))
            unknown = image.index(b"DivideByZeroException\x00")
            edits.append(("unknown", unknown, b"X", 5))
            facade = image.index(b"System.Runtime\x00")
            edits.append(("facade", facade, b"X", 5))
        if name == "Ordered":
            # The third catch reuses the first handler.
            edits.append(("duplicate", clause + 2 * stride + 5,
                          image[clause + 5:clause + 8], 3))
            # A single try may have sibling catches, but not a sibling finally.
            edits.append(("siblings", clause, b"\x02\0" + image[clause + 2:clause + 8]
                          + bytes(4), 3))
        if name == "Cleanup":
            handler = int.from_bytes(image[clause + 5:clause + 7], "little")
            end = il + handler + image[clause + 7]
            if image[clause] != 2 or image[end - 1] != 0xdc or handler != extent:
                raise RuntimeError("expected inner finally ending in endfinally")
            edits.extend([
                ("fault-leave", end - 2, b"\xde\x00", 3),
                ("filter-overlaps-try", clause, b"\x01", 3),
                ("rethrow-in-try", il + extent - 2, b"\xfe\x1a", 3),
                ("endfinally-in-try", il + extent - 2, b"\x00\xdc", 3),
                ("ret-in-finally", end - 1, b"\x2a", 3),
                ("fallthrough", end - 1, b"\x00", 3),
                ("leave-finally", end - 2, b"\xde\x00", 3),
            ])
        if name == "FilterOrder":
            handler = int.from_bytes(image[clause + 5:clause + 7], "little")
            first = int.from_bytes(image[clause + 8:clause + 12], "little")
            if (image[clause] != 1 or first != extent or image[il + first] != 0x75 or
                    image[il + first + 6] != 0x2d or
                    image[il + handler - 4:il + handler] != b"\xfe\x03\xfe\x11"):
                raise RuntimeError("expected isinst, brtrue.s and cgt.un / endfilter")
            edits.extend([
                ("filter-operand", clause + 8, (first + 1).to_bytes(4, "little"), 3),
                ("filter-sibling", clause + stride + 8, handler.to_bytes(4, "little"), 3),
                ("filter-fallthrough", il + handler - 2, b"\x00\x00", 3),
                ("filter-underflow", il + handler - 4, b"\x26\x26", 3),
                ("endfilter-in-try", il + extent - 2, b"\xfe\x11", 3),
                ("filter-branch", il + first + 7, bytes([handler - first - 8]), 3),
            ])
        for label, offset, replacement, status in edits:
            data = bytearray(image)
            if label == "fault-leave":
                data[clause] = 4
            data[offset:offset + len(replacement)] = replacement
            path = root / f"{name}-{label}.dll"
            path.write_bytes(data)
            yield path, name, str(status)
    if seen != {"Nested", "Ordered", "Large", "Cleanup", "FilterOrder"}:
        raise RuntimeError(f"missing layout data {seen}")

    table, ordinary = map(int, (root / "local.txt").read_text(encoding="utf-8").split())
    for label, token, stage, status in (("ordinary", ordinary, "CustomOrder", "5"),
                                        ("bad-rid", 0x02ffffff, "invalid-image", "3")):
        data = bytearray(image)
        data[table + 12:table + 16] = token.to_bytes(4, "little")
        path = root / f"CustomOrder-{label}.dll"
        path.write_bytes(data)
        yield path, stage, status

    # Each edit preserves the first section, so ignoring the chain would
    # incorrectly let the x == 0 filter catch and produce a normal result.
    split = (root / "fault.dll").read_bytes()
    first = int((root / "sections.txt").read_text(encoding="utf-8"))
    second = first + 28
    third = second + 28
    if (split[first:first + 4] != b"\x81\x1c\0\0" or
            split[second:second + 4] != b"\xc1\x1c\0\0" or
            split[third:third + 4] != b"\x01\xdc\0\0"):
        raise RuntimeError("expected small/fat/small chain")
    edits = [
        ("kind", second, b"\xc2", "invalid-image"),
        ("stride", second + 1, b"\x1b", "invalid-image"),
        ("oversize", second + 1, b"\xff\xff\xff", "invalid-image"),
        ("reserved", third + 2, b"\x01", "Sections"),
        ("fat-operand", second + 8, (13).to_bytes(4, "little"), "Sections"),
        ("duplicate", third + 16, split[third + 4:third + 16], "Sections"),
        ("continuation", third, b"\x81", "invalid-image"),
    ]
    for label, at, replacement, stage in edits:
        data = bytearray(split)
        data[at:at + len(replacement)] = replacement
        if label == "continuation":
            data[third + 220:third + 224] = bytes(4)
        path = root / f"Sections-{label}.dll"
        path.write_bytes(data)
        yield path, stage, "3"
    # Move the filter into its own second section. The endfilter would
    # no longer belong to an active filter in the first section.
    header = b"\x81\x10\x00\x00"
    chain = (header + split[first + 4:first + 16] +
             header + split[first + 16:second] + split[second:third + 220])
    data = bytearray(split)
    data[first:first + len(chain)] = chain
    path = root / "Sections-orphan-filter.dll"
    path.write_bytes(data)
    yield path, "Sections", "3"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--plan", type=Path)
    args = parser.parse_args()
    native = args.native.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="novaclr-typed-handlers-") as tmp:
        root = Path(tmp)
        dll, expected = build(root)
        if args.plan:
            subprocess.run([args.plan.resolve(strict=True), dll, root / "fault.dll"],
                           cwd=root, check=True, timeout=30)
        rows = subprocess.check_output([native, dll, root / "fault.dll"],
                                       cwd=root, text=True, timeout=60).splitlines()
        if rows != expected:
            raise RuntimeError(f"expected {expected} but received {rows}")
        failures = list(corrupted(root, dll))
        for check in failures:
            subprocess.run([native, *check], cwd=root, check=True, timeout=15)
        print(f".NET 10.0.10 matched {len(rows)} rows, rejected {len(failures)} EH cases")


if __name__ == "__main__":
    main()
