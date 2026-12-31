"""Deterministic, closed, primitive signatures drawn from the audited public inventory."""
import re


PRIMITIVES = set("""Boolean Byte SByte Char Int16 UInt16 Int32 UInt32 Int64 UInt64
                    IntPtr UIntPtr Single Double""".split())
OWNERS = {"System." + name for name in PRIMITIVES}
OWNERS.update(("System.Math", "System.MathF", "System.Convert", "System.BitConverter",
               "System.Numerics.BitOperations"))
WIDE = {"Int64", "UInt64", "IntPtr", "UIntPtr", "Double"}
OPERATIONS = set("""
    Abs Add BigMul BitDecrement BitIncrement Ceiling Clamp CompareTo CopySign Crc32C Equals
    Floor FusedMultiplyAdd GetHashCode GetNumericValue IEEERemainder ILogB Ieee754Remainder
    LeadingZeroCount Log2 Max MaxMagnitude MaxMagnitudeNumber MaxNumber Min MinMagnitude
    MinMagnitudeNumber MinNumber PopCount RotateLeft RotateRight Round RoundUpToPowerOf2
    ScaleB Sign Sqrt Subtract TrailingZeroCount Truncate ToLowerInvariant ToUpperInvariant
    DoubleToInt64Bits DoubleToUInt64Bits Int32BitsToSingle Int64BitsToDouble
    SingleToInt32Bits SingleToUInt32Bits UInt32BitsToSingle UInt64BitsToDouble
""".split())
SIGNATURE = re.compile(r"cc=(00|20) arity=0 required=(\d+) \(([\w,]*)\)->(\w+)")


def operand(kind, value):
    if kind == "Boolean":
        return f"(({value} & 1) != 0)"
    return f"((System.{kind})({value}))"


def primitive(row):
    owner, name = row["type"], row["name"]
    if row["scope"] != "public" or row["kind"] != "method" or owner not in OWNERS:
        return
    if not row["assembly_identity"].startswith("System.Runtime,"):
        return
    match = SIGNATURE.fullmatch(row["signature"])
    if not match:
        return
    mode, arity, params, result = match.groups()
    types = params.split(",") if params else []
    if result not in PRIMITIVES or not set(types) <= PRIMITIVES or len(types) != int(arity):
        return
    if not (name in OPERATIONS or name.startswith("Is") or
            (name.startswith("To") and name[2:] in PRIMITIVES)):
        return
    if mode == "20" and owner[7:] not in PRIMITIVES:
        return
    # Avoid invalid Convert pairs rather than calling them and ignoring throws.
    if owner == "System.Convert" and "Char" in (result, *types) and (
            {"Single", "Double", "Boolean"} & {result, *types}):
        return
    receiver = operand(owner[7:], "x") if mode == "20" else owner
    args = []
    for n, kind in enumerate(types):
        value = "x" if n == 0 and mode == "00" else "3"
        if name in ("Clamp", "IsBetween") and n > 0:
            value = "2" if n == 1 else "31"
        if name == "Round" and n == 1:
            value = "1"
        args.append(operand(kind, value))
    expr = f"{receiver}.{name}({', '.join(args)})"
    if result == "Boolean":
        expr = f"({expr} ? 1 : 0)"
    elif result == "Single":
        expr = f"System.BitConverter.SingleToInt32Bits({expr})"
    elif result == "Double":
        expr = f"System.BitConverter.DoubleToInt64Bits({expr})"
    if owner == "System.Char":
        values = [48, 65, 0xD812]
    elif owner == "System.Convert" or (owner == "System.UIntPtr" and name == "ToUInt32"):
        values = [0, 37]
    elif owner == "System.Boolean" or "Boolean" in types:
        values = [0, 1]
    elif name in ("Log2", "ILogB", "Sqrt"):
        values = [1, 64]
    else:
        values = [-7, 37]
    yield "lo", f"unchecked((int)({expr}))", values
    if result in WIDE:
        # The public ABI returns i32. Re-evaluate the same pure input for bits 32..63.
        yield "hi", f"unchecked((int)((ulong)({expr}) >> 32))", values


def groups(rows, extras=None, extension=None):
    index = 0
    for row in sorted(rows, key=lambda item: item["case_id"]):
        choices = list(primitive(row))
        if not choices and extras is not None and row["scope"] == "public":
            other = extras.select(row)
            if other:
                expression, values = other
                choices = [("extra", expression, values)]
        if extension is not None:
            choices = [] if choices else list(extension(row))
        for part, expression, values in choices:
            if len(set(values)) != len(values) or not values or not all(
                    type(x) is int and -2**31 <= x < 2**31 for x in values):
                raise ValueError("invalid or duplicate test vector")
            index += 1
            yield dict(member=row, method=f"S{index:05}", part=part, expression=expression, values=values)
