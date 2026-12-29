"""Generate the .NET 10 C# direct vector probes in ../Vector28.cs."""
import argparse
from pathlib import Path

OUTPUT = Path(__file__).resolve().parents[1] / "Vector28.cs"
TYPES = {"sbyte": 8, "byte": 8, "short": 16, "ushort": 16, "int": 32, "uint": 32,
         "long": 64, "ulong": 64, "float": 32, "double": 64, "nint": None, "nuint": None}
SIGNED = ("sbyte", "short", "int", "long", "nint")
WIDTHS = (64, 128, 256, 512)


def method(name, statements, values):
    yield ""
    yield f"    public static int {name}(int x)"
    yield "    {"
    for line in statements:
        yield "        " + line
    for i, expr in enumerate(values):
        prefix = "int hash = " if not i else "hash = hash * 31 + "
        yield f"        {prefix}(int)({expr});"
    yield "        return hash;"
    yield "    }"


def lanes(width, kind, bits):
    v = f"Vector{width}"
    lane = f"{v}<{kind}>.Count - 1" if not bits else str(width // bits - 1)
    # Native Vector64 has one lane on x64 and two on x86. The last scalar
    # lane is initialized to zero only in the latter case.
    scalar_lane = "0" if width == 64 and not bits else lane
    # Keep native values positive and avoid precision loss during float -> int.
    init = "(x & 63) + 11" if not bits or kind in ("float", "double") else "x + 11"
    statements = [f"var value = ({kind})({init});",
                  f"var all = {v}.Create(value);",
                  f"var scalar = {v}.CreateScalar(value);",
                  f"var changed = {v}.WithElement(scalar, {lane}, ({kind})(value + 3));"]
    # Only the low lane of CreateScalarUnsafe is initialized.
    expressions = [f"{v}.GetElement(all, {lane})", f"{v}.ToScalar(scalar)",
                   f"{v}.GetElement(scalar, {scalar_lane})", f"{v}.GetElement(changed, {lane})",
                   f"{v}.ToScalar({v}.CreateScalarUnsafe(value))",
                   f"{v}.GetElement({v}.Create<{kind}>(value), {lane})",
                   f"{v}.ToScalar({v}.CreateScalar<{kind}>(value))",
                   f"{v}.ToScalar({v}.CreateScalarUnsafe<{kind}>(value))"]
    if kind not in ("float", "double"):
        shift = "(x & 3) + 1"
        expressions += [f"{v}.ToScalar({v}.ShiftLeft(all, {shift}))",
                        f"{v}.ToScalar({v}.ShiftRightLogical(all, {shift}))"]
        if kind in SIGNED:
            expressions.append(f"{v}.ToScalar({v}.ShiftRightArithmetic(all, {shift}))")
    yield from method(f"{kind.capitalize()}{width}Lanes", statements, expressions)


def construct(width, kind, bits):
    v = f"Vector{width}"
    if bits and width > bits:
        count = width // bits
        args = [f"({kind})(seed + {i})" for i in range(count)]
        lines = ["int seed = (x & 31) + 1;", f"var value = {v}.Create("]
        for i in range(0, count, 4):
            tail = "," if i + 4 < count else ");"
            lines.append("    " + ", ".join(args[i:i + 4]) + tail)
        positions = sorted({0, count // 2, count - 1})
        yield from method(f"{kind.capitalize()}{width}Pack", lines,
                          [f"{v}.GetElement(value, {pos})" for pos in positions])
    if width > 64:
        part = f"Vector{width // 2}"
        lines = [f"var left = {part}.Create(({kind})((x & 31) + 1));",
                 f"var right = {part}.Create(({kind})((x & 15) + 35));",
                 f"var pair = {v}.Create(left, right);"]
        expressions = [f"{v}.ToScalar(pair)", f"{v}.GetElement(pair, {part}<{kind}>.Count)"]
        if kind == "int":
            expressions.append(f"{v}.ToScalar({v}.Create<int>(right, left))")
        yield from method(f"{kind.capitalize()}{width}Halves", lines, expressions)


def arithmetic(width):
    v = f"Vector{width}"
    lines = [f"var a = {v}.Create((x & 63) - 13);", f"var b = {v}.Create(3);"]
    binary = ("Add", "Subtract", "Multiply", "Divide", "BitwiseAnd", "BitwiseOr", "Xor",
              "AndNot", "Max", "Min", "Equals")
    expr = [f"{v}.ToScalar({v}.{op}(a, b))" for op in binary]
    expr += [f"{v}.ToScalar({v}.{op}(a))" for op in ("Negate", "Abs", "OnesComplement")]
    expr += [f"{v}.ToScalar({v}.{op})" for op in ("Multiply(a, 3)", "Multiply(3, a)", "Divide(a, 3)")]
    expr += [f"{v}.Sum(a)", f"{v}.Dot(a, b)", f"{v}.EqualsAll(a, b) ? 1 : 0",
             f"{v}.EqualsAny(a, b) ? 1 : 0"]
    expr += [f"{v}.ToScalar({v}<int>.{op})" for op in ("Zero", "One", "AllBitsSet")]
    yield from method(f"Arithmetic{width}", lines, expr)
    operators = ("a + b", "a - b", "a * b", "a * 3", "3 * a", "a / b", "a / 3", "a & b",
                 "a | b", "a ^ b", "~a", "-a", "+a", "a << 2", "a >> 2", "a >>> 2")
    comparisons = ["a == b ? 1 : 0", "a != b ? 1 : 0"]
    yield from method(f"Operators{width}", lines,
                      [f"{v}.ToScalar({op})" for op in operators] + comparisons)


def transforms(width):
    v = f"Vector{width}"
    names = ("Byte", "SByte", "Int16", "UInt16", "UInt32", "Int64", "UInt64",
             "Single", "Double", "NInt", "NUInt")
    lines = [f"var bits = {v}.Create(x);"]
    # Reinterpret the same bits twice, so subnormals and NaNs need no numeric cast.
    expr = [f"{v}.ToScalar({v}.AsInt32({v}.As{name}(bits)))" for name in names]
    expr.append(f"{v}.ToScalar({v}.AsInt32({v}.As<int, byte>(bits)))")
    yield from method(f"Reinterpret{width}", lines, expr)
    lines = [f"var seq = {v}.CreateSequence(x, 7);"]
    expr = [f"{v}.GetElement(seq, {width // 32 - 1})",
            f"{v}.GetElement({v}<int>.Indices, {width // 32 - 1})"]
    if width > 64:
        part = f"Vector{width // 2}"
        lines += [f"var low = {v}.GetLower(seq);", f"var high = {v}.GetUpper(seq);"]
        expr += [f"{part}.ToScalar(low)", f"{part}.ToScalar(high)",
                 f"{v}.ToScalar({v}.WithLower(seq, high))",
                 f"{v}.GetElement({v}.WithUpper(seq, low), {width // 64})",
                 f"{v}.GetElement({v}.Create<int>(high), {width // 64})"]
    yield from method(f"Sequence{width}", lines, expr)


def permute(width):
    v = f"Vector{width}"
    for kind, bits in TYPES.items():
        if not bits or width == bits:
            continue
        index = {"float": "int", "double": "long"}.get(kind, kind)
        last = width // bits - 1
        lines = [f"var source = {v}.Create(({kind})((x & 31) + 1));",
                 f"var tail = {v}.WithElement(source, {last}, ({kind})((x & 15) + 47));",
                 f"var order = {v}.Create(({index}){last});",
                 f"var picked = {v}.Shuffle(tail, order);"]
        yield from method(f"{kind.capitalize()}{width}Shuffle", lines, [f"{v}.ToScalar(picked)"])
    for small in ("sbyte", "byte", "short", "ushort", "int", "uint", "float"):
        middle = width // (2 * TYPES[small])
        lines = [f"var value = {v}.Create(({small})((x & 31) + 3));",
                 f"var split = {v}.WithElement(value, {middle}, ({small})((x & 15) + 53));",
                 f"var low = {v}.WidenLower(split);",
                 f"var high = {v}.WidenUpper(split);",
                 f"var reversed = {v}.Narrow(high, low);"]
        expr = [f"{v}.ToScalar(low)", f"{v}.ToScalar(high)", f"{v}.ToScalar(reversed)",
                f"{v}.GetElement(reversed, {middle})"]
        yield from method(f"{small.capitalize()}{width}Widen", lines, expr)


def source():
    yield "// Generated with hardware/vector28.py. Each result incorporates actual lane values."
    yield "using System.Runtime.Intrinsics;"
    yield ""
    yield "public static class Vector28Cases"
    yield "{"
    for width in WIDTHS:
        for kind, bits in TYPES.items():
            yield from lanes(width, kind, bits)
            yield from construct(width, kind, bits)
        yield from arithmetic(width)
        yield from transforms(width)
        yield from permute(width)
    yield "}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    text = "\n".join(source()) + "\n"
    if args.check:
        if text != OUTPUT.read_text(encoding="utf-8"):
            raise ValueError("Vector28.cs differs from generator")
    else:
        OUTPUT.write_bytes(text.encode("ascii"))
    print(text.count("public static int "), "vector probes")


if __name__ == "__main__":
    main()
