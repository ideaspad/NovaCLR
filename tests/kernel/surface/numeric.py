"""Second, disjoint sample of calls with zero to two formal parameters."""
import re

import cases

ARITHMETIC = cases.PRIMITIVES | {"Half", "Decimal", "Int128", "UInt128"}
OWNER = ARITHMETIC | {"Math", "MathF", "Convert", "BitConverter", "Text.Rune", "Enum"}
RETURN = ARITHMETIC | {"Text.Rune", "TypeCode", "Globalization.UnicodeCategory"}
CONVERSIONS = {"Implicit", "Explicit"}
UNARY = {"UnaryPlus": "+", "UnaryNegation": "-", "OnesComplement": "~"}
BINARY = dict(Addition="+", Subtraction="-", Multiply="*", Division="/", Modulus="%",
              BitwiseAnd="&", BitwiseOr="|", ExclusiveOr="^", LeftShift="<<", RightShift=">>",
              UnsignedRightShift=">>>", Equality="==", Inequality="!=", LessThan="<",
              LessThanOrEqual="<=", GreaterThan=">", GreaterThanOrEqual=">=")
DECL = re.compile(r"cc=(00|08|10|20|28) arity=(0|1) required=([012]) \(([^()]*)\)->(.+)")
INVARIANT = "System.Globalization.CultureInfo.InvariantCulture"


def cast(kind, value):
    if kind == "Text.Rune":
        return f"new System.Text.Rune({value} + 64)"
    if kind == "Half":
        return f"((System.Half)(float)({value}))"
    return cases.operand(kind, value)


def words(result, expr, name):
    if result == "Decimal":
        for n in range(4):
            yield f"bits{n}", f"System.Decimal.GetBits({expr})[{n}]"
        return
    if result in ("Int128", "UInt128"):
        shift = ">>>" if name == "op_RightShift" else ">>"
        for n in range(4):
            yield f"bits{n}", f"unchecked((int)((System.UInt128)({expr}) {shift} {32 * n}))"
        return
    if result == "Boolean":
        expr = f"({expr} ? 1 : 0)"
    if result == "Text.Rune":
        expr = f"({expr}).Value"
    if result in ("Half", "Single", "Double"):
        bits = {"Half": 16, "Single": 32, "Double": 64}[result]
        expr = f"System.BitConverter.{result}ToInt{bits}Bits({expr})"
    yield "lo", f"unchecked((int)({expr}))"
    if result in cases.WIDE:
        yield "hi", f"unchecked((int)((ulong)({expr}) >> 32))"


def enums(mode, name, kinds, result):
    d = "System.DayOfWeek"
    value = f"(({d})x)"
    t = f"typeof({d})"
    if mode == "20":
        instance = f"((System.Enum){value})"
        if name in ("CompareTo", "Equals"):
            return result, f"{instance}.{name}({d}.Tuesday)"
        if name in ("GetTypeCode", "GetHashCode"):
            return result, f"{instance}.{name}()"
        if name == "HasFlag":
            return result, "((System.Enum)(System.IO.FileAccess)x).HasFlag(System.IO.FileAccess.Write)"
        return
    if any("Span" in k for k in kinds):
        return
    generic = mode == "10"
    prefix = f"System.Enum.{name}" + (f"<{d}>" if generic else "")
    typed = "" if generic else t + ", "
    if name in ("GetName", "IsDefined"):
        expr = f"{prefix}({typed}{value})"
        return ("Int32", expr + ".Length") if result == "String" else (result, expr)
    if name in ("GetNames", "GetValues", "GetValuesAsUnderlyingType"):
        return "Int32", f"{prefix}({'' if generic else t}).Length"
    if name == "GetUnderlyingType":
        return "Boolean", f"{prefix}({t}) == typeof(int)"
    if name == "Parse":
        arg = '(x == 1 ? "Monday" : "Tuesday")'
        arg += ", true" if kinds[-1] == "Boolean" else ""
        return "Int32", f"(({d}){prefix}({typed}{arg}))"
    if name == "ToObject":
        return "Int32", f"(({d}){prefix}({t}, {cast(kinds[-1], 'x')}))"


def operator(name, args, result):
    op = name[3:]
    checked = op.startswith("Checked")
    op = op.removeprefix("Checked")
    if op in CONVERSIONS:
        expr = f"(System.{result})({args[0]})"
    elif op in UNARY:
        expr = UNARY[op] + args[0]
    elif op in BINARY:
        expr = f"({args[0]} {BINARY[op]} {args[1]})"
    else:
        return
    context = "checked" if checked else "unchecked"
    return f"{context}({expr})"


def select(owner, mode, name, kinds, result):
    # Virtual Object overrides, native-sized and primitive operators can compile
    # into a different MemberRef or into no call at all.
    if name == "GetHashCode" or (name == "Equals" and kinds == ["Object"]):
        return
    if owner == "Enum":
        return enums(mode, name, kinds, result)
    if name == ".ctor":
        result = owner
    if mode == "10":
        if name not in ("CreateChecked", "CreateTruncating", "CreateSaturating", "ConvertToInteger",
                        "ConvertToIntegerNative"):
            return
        name += "<int>"
        kinds = ["Int32" if k == "!!0" else k for k in kinds]
        if result == "!!0":
            result = "Int32"
    if result not in RETURN:
        return
    if owner == "Convert":
        if "Char" in (*kinds, result) and ({"Single", "Double", "Boolean", "Decimal"} & {result, *kinds}):
            return
        if result == "Char" and "Object" in kinds:
            return
    if owner == "Char" and name in ("ToLower", "ToUpper") and len(kinds) == 1:
        return
    if name.startswith("op_") and owner in cases.PRIMITIVES:
        # C# generates primitive comparison opcodes, without a call.
        return
    if owner == "Decimal" and name.startswith("op_"):
        # C# decimal conversions also use constructors and named helpers.
        if name in ("op_Implicit", "op_Explicit", "op_UnaryPlus"):
            return
    if owner == "UInt128" and name == "op_CheckedUnaryNegation":
        return
    instance = mode in ("20", "28") and name != ".ctor"
    receiver = cast(owner, "x") if instance else "System." + owner
    args = []
    for i, k in enumerate(kinds):
        v = "3" if instance or i else "x"
        if name == "op_CheckedSubtraction" and i:
            v = "1"
        if k in ARITHMETIC or k == "Text.Rune":
            if name in ("Acos", "AcosPi", "Asin", "AsinPi", "Atanh"):
                v = "x / 10.0"
            if owner == "Convert" and i == 1 and k == "Int32" and kinds[0] == "String":
                v = "10"
            if kinds == ["Char", "Char"] and (name == "ConvertToUtf32" or name == ".ctor"):
                v = "0xD800 + x" if not i else "0xDC00"
            if i and kinds[0] == "String":
                if owner in ("Char", "Text.Rune"):
                    v = "0"
            args.append(cast(k, v))
        elif k == "Object" and (owner == "Convert" or name in ("CompareTo", "Equals")):
            inner = cast(owner, "3") if instance else "x"
            args.append(f"((object){inner})")
        elif k == "MidpointRounding":
            args.append("System.MidpointRounding.ToEven")
        elif k == "IFormatProvider":
            args.append(INVARIANT)
        elif k == "Globalization.CultureInfo":
            args.append(INVARIANT)
        elif k == "Globalization.NumberStyles":
            args.append("System.Globalization.NumberStyles.Integer")
        elif k == "String":
            if result == "Boolean" and owner != "Char":
                args.append('(x == 1 ? "true" : "false")')
            else:
                args.append('(x == 1 ? "1" : "2")')
        elif k == "Byte[]" and owner == "BitConverter":
            args.append("new byte[20] { (byte)x, " + "0, " * 18 + "0 }")
        else:
            return
    code = ", ".join(args)
    if name == ".ctor":
        expr = f"new System.{owner}({code})"
    elif mode in ("08", "28"):
        expr = f"{receiver}.{name}"
    elif name.startswith("op_"):
        expr = operator(name, args, result)
    else:
        expr = f"{receiver}.{name}({code})"
    if expr:
        return result, expr


def numeric(row):
    if (row["scope"] != "public" or row["kind"] not in ("property", "constructor", "method")
            or not row["assembly_identity"].startswith("System.Runtime,")
            or not row["type"].startswith("System.")):
        return
    owner = row["type"][7:]
    if owner not in OWNER:
        return
    sig = re.sub(r"(?:class|valuetype) \[System\.Runtime\]System\.", "", row["signature"])
    match = DECL.fullmatch(sig)
    if not match:
        return
    mode, arity, required, params, result = match.groups()
    kinds = params.split(",") if params else []
    if len(kinds) != int(required) or (arity == "1") != (mode == "10"):
        return
    chosen = select(owner, mode, row["name"], kinds, result)
    if chosen:
        result, expr = chosen
        values = [1, 2] if re.search(r"\bx\b", expr) else [0]
        for part, code in words(result, expr, row["name"]):
            yield part, code, values
