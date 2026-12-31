"""Third, disjoint core BCL surface sample (atomics, spans, binary, type, structs, collections, vectors).

Excludes every declaration already covered by primitive/extra, numeric, and values.
Avoids wall clock, local time zone, process-randomized hashes, raw pointers, and
hardware-width-dependent SIMD Vector<T>. Every wrapper must resolve to exactly one
direct call/callvirt/newobj site in compiled IL.
"""
import re

import numeric
import receivers

EXTRA_REFS = (
    "System.Collections.dll",
    "System.Threading.dll",
    "System.Memory.dll",
    "System.Numerics.Vectors.dll",
)
EXTRA_FX = (
    "System.Threading.dll",
    "System.Memory.dll",
    "System.Numerics.Vectors.dll",
)

S = "global::System."
INV = S + "Globalization.CultureInfo.InvariantCulture"
WIDE = {"Int64", "UInt64", "IntPtr", "UIntPtr", "Double"}
SIG_RE = re.compile(r"cc=(00|08|10|20|28|30) arity=(\d+) required=(\d+) \(([^()]*)\)->(.+)")

PRIMS = {
    "Boolean", "Byte", "SByte", "Char", "Int16", "UInt16",
    "Int32", "UInt32", "Int64", "UInt64", "IntPtr", "UIntPtr",
    "Single", "Double",
}
CS_TYPE = {
    "Boolean": "bool", "Byte": "byte", "SByte": "sbyte", "Char": "char",
    "Int16": "short", "UInt16": "ushort", "Int32": "int", "UInt32": "uint",
    "Int64": "long", "UInt64": "ulong", "IntPtr": "nint", "UIntPtr": "nuint",
    "Single": "float", "Double": "double", "Decimal": "decimal", "String": "string",
    "Object": "object", "Half": f"{S}Half", "Int128": f"{S}Int128", "UInt128": f"{S}UInt128",
}


def strip_asms(sig):
    return re.sub(r"(?:class|valuetype) \[[^\]]+\]", "", sig)


def split_params(params):
    if not params:
        return []
    out, depth, start = [], 0, 0
    for i, ch in enumerate(params):
        if ch == "<":
            depth += 1
        elif ch == ">":
            depth -= 1
        elif ch == "," and depth == 0:
            out.append(params[start:i])
            start = i + 1
    out.append(params[start:])
    return out


def parse_sig(sig):
    clean = strip_asms(sig)
    m = SIG_RE.fullmatch(clean)
    if not m:
        return None
    mode, arity, req, params, ret = m.groups()
    kinds = split_params(params)
    if len(kinds) != int(req):
        return None
    return mode, int(arity), kinds, ret


def lit(kind, v="x"):
    kind = kind.removeprefix("System.")
    if kind == "Boolean":
        return f"(({v} & 1) != 0)"
    if kind == "Half":
        return f"((global::System.Half)(float)({v}))"
    if kind == "Decimal":
        return f"((decimal)({v}))"
    if kind in ("Int128", "UInt128"):
        return f"(({S}{kind})({v}))"
    if kind == "Object":
        return f"((object)({v}))"
    if kind == "String":
        return f'({v} == 0 ? "a" : "bc")'
    return f"(({CS_TYPE[kind]})({v}))"


def project_expr(ret, expr):
    ret = ret.removeprefix("System.")
    if ret == "Boolean":
        return f"({expr} ? 1 : 0)", False
    if ret == "Half":
        return f"{S}BitConverter.HalfToInt16Bits({expr})", False
    if ret == "Single":
        return f"{S}BitConverter.SingleToInt32Bits({expr})", False
    if ret == "Double":
        return f"{S}BitConverter.DoubleToInt64Bits({expr})", True
    return expr, ret in WIDE


def emit_value(ret, expr, prefix="", values=None):
    ret_clean = ret.removeprefix("System.")
    if values is None:
        values = [0, 1] if re.search(r"\bx\b", prefix + expr) else [0]
    if ret_clean in ("Int128", "UInt128"):
        body_pref = f"{prefix} var _v = (global::System.UInt128)({expr});".strip()
        for n in range(4):
            yield f"bits{n}", f"{{ {body_pref} return unchecked((int)(_v >> {32 * n})); }}", values
        return
    if ret_clean == "Decimal":
        body_pref = f"{prefix} var _bits = {S}Decimal.GetBits({expr});".strip()
        for n in range(4):
            yield f"bits{n}", f"{{ {body_pref} return _bits[{n}]; }}", values
        return
    proj, wide = project_expr(ret, expr)
    if prefix:
        yield "lo", f"{{ {prefix} return unchecked((int)({proj})); }}", values
        if wide:
            yield "hi", f"{{ {prefix} return unchecked((int)((ulong)({proj}) >> 32)); }}", values
    else:
        yield "lo", f"unchecked((int)({proj}))", values
        if wide:
            yield "hi", f"unchecked((int)((ulong)({proj}) >> 32))", values


def mix_rv(t):
    if t == "Single":
        return "Int32", f"unchecked({S}BitConverter.SingleToInt32Bits(r) * 31 + {S}BitConverter.SingleToInt32Bits(v))"
    if t == "Double":
        return "Int64", f"unchecked({S}BitConverter.DoubleToInt64Bits(r) * 31L + {S}BitConverter.DoubleToInt64Bits(v))"
    if t in WIDE:
        return "Int64", "unchecked((long)(ulong)r * 31L + (long)(ulong)v)"
    return "Int32", "unchecked((int)r * 31 + (int)v)"


# ---------------------------------------------------------------------------
# F1: System.Threading.Interlocked & System.Threading.Volatile
# ---------------------------------------------------------------------------
def f_threading(owner, kind, name, parsed):
    if kind != "method":
        return
    owner = owner.removeprefix("Threading.")
    mode, arity, kinds, ret = parsed
    T = S + "Threading." + owner
    if owner == "Interlocked":
        if name in ("MemoryBarrier", "MemoryBarrierProcessWide") and not kinds:
            yield from emit_value("Int32", "x + 1", f"{T}.{name}();", [0, 1])
            return
        if name in ("Add", "And", "Or") and len(kinds) == 2 and kinds[0].endswith("&"):
            t = kinds[0][:-1]
            c = CS_TYPE[t]
            out_t, expr = mix_rv(t)
            yield from emit_value(out_t, expr,
                                  f"{c} v = ({c})10; var r = {T}.{name}(ref v, {lit(t, 'x + 3')});", [0, 1])
            return
        if name in ("Increment", "Decrement", "Read") and len(kinds) == 1 and kinds[0].endswith("&"):
            t = kinds[0][:-1]
            c = CS_TYPE[t]
            if name == "Read":
                yield from emit_value(ret, "r", f"{c} v = {lit(t, 'x + 10')}; var r = {T}.{name}(ref v);", [0, 1])
            else:
                out_t, expr = mix_rv(t)
                yield from emit_value(out_t, expr, f"{c} v = {lit(t, 'x + 10')}; var r = {T}.{name}(ref v);", [0, 1])
            return
        if name == "Exchange":
            if mode == "10" and arity == 1:
                yield from emit_value("Int32", "r ? 1 : (v ? 2 : 0)",
                                      f"bool v = false; bool r = {T}.Exchange<bool>(ref v, x != 0);", [0, 1])
                return
            if len(kinds) == 2 and kinds[0].endswith("&"):
                t = kinds[0][:-1]
                if t == "Object":
                    yield from emit_value("Int32", "((string)r).Length + ((string)v).Length * 10",
                                          f'object v = "a"; var r = {T}.Exchange(ref v, x == 0 ? "bb" : "ccc");', [0, 1])
                elif t in PRIMS:
                    c = CS_TYPE[t]
                    out_t, expr = mix_rv(t)
                    yield from emit_value(out_t, expr,
                                          f"{c} v = {lit(t, 'x + 5')}; var r = {T}.Exchange(ref v, {lit(t, 'x + 9')});", [0, 1])
            return
        if name == "CompareExchange":
            if mode == "10" and arity == 1:
                yield from emit_value("Int32", "r.Length + v.Length * 10",
                                      f'string a = "a", b = "bb"; string v = a; var r = {T}.CompareExchange<string>(ref v, b, x == 0 ? a : b);', [0, 1])
                return
            if len(kinds) == 3 and kinds[0].endswith("&"):
                t = kinds[0][:-1]
                if t == "Object":
                    yield from emit_value("Int32", "((string)r).Length + ((string)v).Length * 10",
                                          f'object a = "a", b = "bb"; object v = a; var r = {T}.CompareExchange(ref v, b, x == 0 ? a : b);', [0, 1])
                elif t in PRIMS:
                    c = CS_TYPE[t]
                    out_t, expr = mix_rv(t)
                    yield from emit_value(out_t, expr,
                                          f"{c} v = {lit(t, '1')}; var r = {T}.CompareExchange(ref v, {lit(t, '7')}, {lit(t, 'x')});", [0, 1])
            return
    elif owner == "Volatile":
        if name in ("ReadBarrier", "WriteBarrier") and not kinds:
            yield from emit_value("Int32", "x + 1", f"{T}.{name}();", [0, 1])
            return
        if name == "Read":
            if mode == "10" and arity == 1:
                yield from emit_value("Int32", "r.Length", f'string v = x == 0 ? "a" : "bc"; string r = {T}.Read<string>(ref v);', [0, 1])
                return
            if len(kinds) == 1 and kinds[0].endswith("&"):
                t = kinds[0][:-1]
                c = CS_TYPE[t]
                yield from emit_value(ret, "r", f"{c} v = {lit(t, 'x + 5')}; var r = {T}.Read(ref v);", [0, 1])
            return
        if name == "Write":
            if mode == "10" and arity == 1:
                yield from emit_value("Int32", "v.Length", f'string v = ""; {T}.Write<string>(ref v, x == 0 ? "a" : "bc");', [0, 1])
                return
            if len(kinds) == 2 and kinds[0].endswith("&"):
                t = kinds[0][:-1]
                c = CS_TYPE[t]
                yield from emit_value(t, "v", f"{c} v = default; {T}.Write(ref v, {lit(t, 'x + 9')});", [0, 1])
            return


# ---------------------------------------------------------------------------
# F2: BinaryPrimitives, BitConverter, Buffer
# ---------------------------------------------------------------------------
BIN_TYPES = {
    "Byte": "Byte", "SByte": "SByte", "Char": "Char", "Boolean": "Boolean",
    "Int16": "Int16", "UInt16": "UInt16", "Int32": "Int32", "UInt32": "UInt32",
    "Int64": "Int64", "UInt64": "UInt64", "IntPtr": "IntPtr", "UIntPtr": "UIntPtr",
    "Half": "Half", "Single": "Single", "Double": "Double",
    "Int128": "Int128", "UInt128": "UInt128",
}


def f_binary(owner, kind, name, parsed):
    if kind != "method":
        return
    mode, arity, kinds, ret = parsed
    if owner == "Buffers.Binary.BinaryPrimitives":
        BP = S + "Buffers.Binary.BinaryPrimitives"
        if name == "ReverseEndianness":
            if len(kinds) == 1:
                t = kinds[0].removeprefix("System.")
                yield from emit_value(t, f"{BP}.ReverseEndianness({lit(t, 'x + 17')})", values=[0, 1])
                return
            if len(kinds) == 2:
                m = re.fullmatch(r"System\.ReadOnlySpan`1<(?:System\.)?(\w+)>", kinds[0])
                if m:
                    t = m.group(1)
                    c = CS_TYPE[t]
                    pref = (f"var src = new {c}[] {{ {lit(t, 'x + 1')}, {lit(t, 'x + 2')} }}; "
                            f"var dst = new {c}[2]; "
                            f"{BP}.ReverseEndianness((global::System.ReadOnlySpan<{c}>)src, (global::System.Span<{c}>)dst);")
                    yield from emit_value(t, "dst[0]", pref, [0, 1])
                return
        m = re.fullmatch(r"(Try)?(Read|Write)(\w+)(BigEndian|LittleEndian)", name)
        if m:
            is_try, action, tname, _ = m.groups()
            if tname not in BIN_TYPES:
                return
            c = CS_TYPE[tname]
            buf = "new byte[] { (byte)(x + 1), 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 }"
            if action == "Read" and not is_try:
                yield from emit_value(tname, f"{BP}.{name}(new {S}ReadOnlySpan<byte>({buf}))", values=[0, 1])
            elif action == "Read" and is_try:
                pref = f"{c} v; bool ok = {BP}.{name}(new {S}ReadOnlySpan<byte>({buf}), out v);"
                yield from emit_value(tname, f"(ok ? v : default({c}))", pref, [0, 1])
            elif action == "Write" and not is_try:
                pref = f"var b = new byte[16]; {BP}.{name}(new {S}Span<byte>(b), {lit(tname, 'x + 5')});"
                yield from emit_value("Int32", "b[0] + b[1] * 256", pref, [0, 1])
            elif action == "Write" and is_try:
                pref = f"var b = new byte[16]; bool ok = {BP}.{name}(new {S}Span<byte>(b), {lit(tname, 'x + 5')});"
                yield from emit_value("Int32", "(ok ? b[0] + b[1] * 256 : -1)", pref, [0, 1])
            return
    elif owner == "BitConverter":
        BC = S + "BitConverter"
        if name == "GetBytes" and len(kinds) == 1:
            t = kinds[0].removeprefix("System.")
            if t in BIN_TYPES:
                yield from emit_value("Int32", f"{BC}.GetBytes({lit(t, 'x + 5')})[0]", values=[0, 1])
            return
        if name.startswith("To") and name != "ToString" and kinds == ["System.ReadOnlySpan`1<Byte>"]:
            t = ret.removeprefix("System.")
            if t in BIN_TYPES:
                buf = "new byte[] { (byte)(x + 1), 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 }"
                yield from emit_value(t, f"{BC}.{name}(new {S}ReadOnlySpan<byte>({buf}))", values=[0, 1])
            return
        if name == "TryWriteBytes" and len(kinds) == 2 and kinds[0] == "System.Span`1<Byte>":
            t = kinds[1].removeprefix("System.")
            if t in BIN_TYPES:
                pref = f"var b = new byte[16]; bool ok = {BC}.TryWriteBytes(new {S}Span<byte>(b), {lit(t, 'x + 5')});"
                yield from emit_value("Int32", "(ok ? b[0] + b[1] * 256 : -1)", pref, [0, 1])
            return
        if name == "ToString" and kinds and kinds[0] == "Byte[]":
            args = {
                1: "new byte[] { (byte)(x + 1), 0xAB }",
                2: "new byte[] { 0, (byte)(x + 1), 0xAB }, 1",
                3: "new byte[] { 0, (byte)(x + 1), 0xAB }, 1, 2",
            }[len(kinds)]
            yield from emit_value("Int32", f"{BC}.ToString({args}).Length", values=[0, 1])
            return
    elif owner == "Buffer":
        if name == "BlockCopy" and len(kinds) == 5:
            pref = f"var s = new int[] {{ 7, x + 11 }}; var d = new int[2]; {S}Buffer.BlockCopy(s, 0, d, 0, 8);"
            yield from emit_value("Int32", "d[1]", pref, [0, 1])
        elif name == "SetByte" and len(kinds) == 3:
            pref = f"var b = new byte[4]; {S}Buffer.SetByte(b, 1, (byte)(x + 42));"
            yield from emit_value("Int32", "b[1]", pref, [0, 1])


# ---------------------------------------------------------------------------
# F3: Span<T>, ReadOnlySpan<T>, Memory<T>, ReadOnlyMemory<T>, MemoryMarshal, MemoryExtensions
# ---------------------------------------------------------------------------
def f_spans(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    arr = "new int[] { 10, 20, 30, x + 40 }"
    if owner in ("Span`1", "ReadOnlySpan`1"):
        ro = owner == "ReadOnlySpan`1"
        st = f"{S}{'ReadOnlySpan' if ro else 'Span'}<int>"
        mk = f"(({st}){arr})"
        if kind == "constructor":
            if kinds == ["!0&"]:
                yield from emit_value("Int32", "sp.Length", f"int v = x + 5; var sp = new {st}(ref v);", [0, 1])
            elif kinds == ["!0[]"]:
                yield from emit_value("Int32", f"new {st}({arr}).Length", values=[0, 1])
            elif kinds == ["!0[]", "Int32", "Int32"]:
                yield from emit_value("Int32", f"new {st}({arr}, x, 2).Length", values=[0, 1])
            return
        if kind == "property":
            if name == "Empty":
                yield from emit_value("Int32", f"{st}.Empty.Length", values=[0])
            elif name == "IsEmpty":
                yield from emit_value("Boolean", f"{mk}.IsEmpty", values=[0, 1])
            elif name == "Length":
                yield from emit_value("Int32", f"{mk}.Length", values=[0, 1])
            elif name == "Item":
                yield from emit_value("Int32", f"{mk}[x]", values=[0, 1])
            return
        if name == "Clear" and not kinds:
            yield from emit_value("Int32", "a[3]", f"var a = {arr}; (({st})a).Clear();", [0, 1])
        elif name == "Fill" and kinds == ["!0"]:
            yield from emit_value("Int32", "a[2]", f"var a = new int[4]; (({st})a).Fill(x + 7);", [0, 1])
        elif name == "CopyTo":
            yield from emit_value("Int32", "b[3]", f"var b = new int[4]; {mk}.CopyTo(({S}Span<int>)b);", [0, 1])
        elif name == "TryCopyTo":
            yield from emit_value("Int32", "(ok ? b[3] : -1)", f"var b = new int[4]; bool ok = {mk}.TryCopyTo(({S}Span<int>)b);", [0, 1])
        elif name == "Slice" and len(kinds) == 1:
            yield from emit_value("Int32", f"{mk}.Slice(x + 1).Length", values=[0, 1])
        elif name == "Slice" and len(kinds) == 2:
            yield from emit_value("Int32", f"{mk}.Slice(x, 2).Length", values=[0, 1])
        elif name == "ToArray":
            yield from emit_value("Int32", f"{mk}.ToArray()[3]", values=[0, 1])
        elif name == "GetEnumerator":
            yield from emit_value("Int32", "(e.MoveNext() ? e.Current : -1)", f"var e = {mk}.GetEnumerator();", [0, 1])
        elif name == "GetPinnableReference":
            yield from emit_value("Int32", "r", f"var sp = {mk}; ref readonly int r = ref sp.GetPinnableReference();", [0, 1])
        elif name == "op_Equality":
            yield from emit_value("Boolean", f"(var_a == var_b)",
                                  f"var a = {arr}; {st} var_a = a; {st} var_b = x == 0 ? var_a : default;", [0, 1])
        elif name == "op_Inequality":
            yield from emit_value("Boolean", f"(var_a != var_b)",
                                  f"var a = {arr}; {st} var_a = a; {st} var_b = x == 0 ? var_a : default;", [0, 1])
        elif name == "op_Implicit":
            if kinds == ["!0[]"]:
                yield from emit_value("Int32", "sp.Length", f"{st} sp = {arr};", [0, 1])
            elif kinds == ["System.ArraySegment`1<!0>"]:
                yield from emit_value("Int32", "sp.Length", f"{st} sp = new {S}ArraySegment<int>({arr}, x, 2);", [0, 1])
            elif kinds == ["System.Span`1<!0>"]:
                yield from emit_value("Int32", "ro.Length",
                                      f"{S}Span<int> sp = new {S}Span<int>({arr}); {S}ReadOnlySpan<int> ro = sp;", [0, 1])
        elif name == "CastUp" and ro:
            yield from emit_value("Int32", f"{S}ReadOnlySpan<object>.CastUp<string>(new {S}ReadOnlySpan<string>(new string[] {{ \"a\", x == 0 ? \"b\" : \"c\" }})).Length", values=[0, 1])
        return

    if owner in ("Memory`1", "ReadOnlyMemory`1"):
        ro = owner == "ReadOnlyMemory`1"
        mt = f"{S}{'ReadOnlyMemory' if ro else 'Memory'}<int>"
        mk = f"new {mt}({arr})"
        if kind == "constructor":
            if kinds == ["!0[]"]:
                yield from emit_value("Int32", f"new {mt}({arr}).Length", values=[0, 1])
            elif kinds == ["!0[]", "Int32", "Int32"]:
                yield from emit_value("Int32", f"new {mt}({arr}, x, 2).Length", values=[0, 1])
            return
        if kind == "property":
            if name == "Empty":
                yield from emit_value("Int32", f"{mt}.Empty.Length", values=[0])
            elif name == "IsEmpty":
                yield from emit_value("Boolean", f"{mk}.IsEmpty", values=[0, 1])
            elif name == "Length":
                yield from emit_value("Int32", f"{mk}.Length", values=[0, 1])
            elif name == "Span":
                yield from emit_value("Int32", f"{mk}.Span.Length", values=[0, 1])
            return
        if name == "CopyTo":
            yield from emit_value("Int32", "b[3]", f"var b = new int[4]; {mk}.CopyTo(new {S}Memory<int>(b));", [0, 1])
        elif name == "TryCopyTo":
            yield from emit_value("Int32", "(ok ? b[3] : -1)", f"var b = new int[4]; bool ok = {mk}.TryCopyTo(new {S}Memory<int>(b));", [0, 1])
        elif name == "Equals" and len(kinds) == 1 and kinds[0] != "Object":
            yield from emit_value("Boolean", "m.Equals(x == 0 ? m : default)", f"var m = {mk};", [0, 1])
        elif name == "Slice" and len(kinds) == 1:
            yield from emit_value("Int32", f"{mk}.Slice(x + 1).Length", values=[0, 1])
        elif name == "Slice" and len(kinds) == 2:
            yield from emit_value("Int32", f"{mk}.Slice(x, 2).Length", values=[0, 1])
        elif name == "ToArray":
            yield from emit_value("Int32", f"{mk}.ToArray()[3]", values=[0, 1])
        elif name == "op_Implicit":
            if kinds == ["!0[]"]:
                yield from emit_value("Int32", "m.Length", f"{mt} m = {arr};", [0, 1])
            elif kinds == ["System.ArraySegment`1<!0>"]:
                yield from emit_value("Int32", "m.Length", f"{mt} m = new {S}ArraySegment<int>({arr}, x, 2);", [0, 1])
            elif kinds == ["System.Memory`1<!0>"]:
                yield from emit_value("Int32", "rm.Length",
                                      f"{S}Memory<int> m = new {S}Memory<int>({arr}); {S}ReadOnlyMemory<int> rm = m;", [0, 1])
        return

    if owner == "Runtime.InteropServices.MemoryMarshal":
        if kind != "method":
            return
        MM = S + "Runtime.InteropServices.MemoryMarshal"
        if name == "AsBytes":
            if kinds == ["System.Span`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.AsBytes<int>(new {S}Span<int>({arr}))[0]", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.AsBytes<int>(new {S}ReadOnlySpan<int>({arr}))[0]", values=[0, 1])
        elif name == "AsMemory":
            yield from emit_value("Int32", f"{MM}.AsMemory<int>(new {S}ReadOnlyMemory<int>({arr})).Length", values=[0, 1])
        elif name == "AsRef":
            if kinds == ["System.Span`1<Byte>"]:
                yield from emit_value("Int32", f"{MM}.AsRef<int>(new {S}Span<byte>(new byte[] {{ (byte)(x + 1), 0, 0, 0 }}))", values=[0, 1])
            elif kinds == ["modreq(System.Runtime.InteropServices.InAttribute) System.ReadOnlySpan`1<Byte>"] or kinds == ["System.ReadOnlySpan`1<Byte>"]:
                yield from emit_value("Int32", f"{MM}.AsRef<int>(new {S}ReadOnlySpan<byte>(new byte[] {{ (byte)(x + 1), 0, 0, 0 }}))", values=[0, 1])
        elif name == "Cast":
            if kinds == ["System.Span`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.Cast<int, short>(new {S}Span<int>({arr})).Length", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.Cast<int, short>(new {S}ReadOnlySpan<int>({arr})).Length", values=[0, 1])
        elif name == "CreateSpan":
            yield from emit_value("Int32", "sp.Length", f"int v = x + 3; var sp = {MM}.CreateSpan<int>(ref v, 1);", [0, 1])
        elif name == "CreateReadOnlySpan":
            yield from emit_value("Int32", "sp.Length", f"int v = x + 3; var sp = {MM}.CreateReadOnlySpan<int>(ref v, 1);", [0, 1])
        elif name == "GetArrayDataReference":
            if mode == "10":
                yield from emit_value("Int32", f"{MM}.GetArrayDataReference<int>({arr})", values=[0, 1])
            else:
                yield from emit_value("Int32", f"{MM}.GetArrayDataReference((global::System.Array){arr})", values=[0, 1])
        elif name == "GetReference":
            if kinds == ["System.Span`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.GetReference<int>(new {S}Span<int>({arr}))", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<!!0>"]:
                yield from emit_value("Int32", f"{MM}.GetReference<int>(new {S}ReadOnlySpan<int>({arr}))", values=[0, 1])
        elif name == "Read":
            yield from emit_value("Int32", f"{MM}.Read<int>(new {S}ReadOnlySpan<byte>(new byte[] {{ (byte)(x + 1), 2, 0, 0 }}))", values=[0, 1])
        elif name == "TryRead":
            yield from emit_value("Int32", "(ok ? v : -1)",
                                  f"bool ok = {MM}.TryRead<int>(new {S}ReadOnlySpan<byte>(new byte[] {{ (byte)(x + 1), 2, 0, 0 }}), out int v);", [0, 1])
        elif name == "TryWrite":
            yield from emit_value("Int32", "(ok ? b[0] : -1)",
                                  f"var b = new byte[4]; int v = x + 7; bool ok = {MM}.TryWrite<int>(new {S}Span<byte>(b), in v);", [0, 1])
        elif name == "Write":
            yield from emit_value("Int32", "b[0]",
                                  f"var b = new byte[4]; int v = x + 7; {MM}.Write<int>(new {S}Span<byte>(b), in v);", [0, 1])
        elif name == "TryGetArray":
            yield from emit_value("Int32", "(ok ? seg.Count : -1)",
                                  f"bool ok = {MM}.TryGetArray<int>(new {S}ReadOnlyMemory<int>({arr}), out var seg);", [0, 1])
        elif name == "TryGetString":
            yield from emit_value("Int32", "(ok ? len : -1)",
                                  f'bool ok = {MM}.TryGetString({S}MemoryExtensions.AsMemory(x == 0 ? "ab" : "cde"), out _, out _, out int len);', [0, 1])
        return

    if owner == "MemoryExtensions":
        if kind != "method":
            return
        ME = S + "MemoryExtensions"
        if any(bad in p for p in kinds for bad in ("SearchValues", "CompositeFormat", "InterpolatedStringHandler")):
            return
        if name in ("TryWrite", "Split", "SplitAny"):
            return
        # Map parameter list cleanly for generic <int> or non-generic Char/String methods
        sp_i = f"new {S}Span<int>(a)"
        ros_i = f"new {S}ReadOnlySpan<int>(a)"
        ros_i2 = f"new {S}ReadOnlySpan<int>(new int[] {{ 10, 20 }})"
        sp_c = f"new {S}Span<char>(ca)"
        ros_c = f"new {S}ReadOnlySpan<char>(ca)"
        ros_c2 = f"new {S}ReadOnlySpan<char>(new char[] {{ ' ', 'a' }})"
        mem_i = f"new {S}Memory<int>(a)"
        rom_i = f"new {S}ReadOnlyMemory<int>(a)"
        mem_c = f"new {S}Memory<char>(ca)"
        rom_c = f"new {S}ReadOnlyMemory<char>(ca)"
        eq_i = f"{S}Collections.Generic.EqualityComparer<int>.Default"
        cmp_i = f"{S}Collections.Generic.Comparer<int>.Default"
        sc_ord = f"{S}StringComparison.Ordinal"
        seg_i = f"new {S}ArraySegment<int>(a)"
        idx = f"new {S}Index(x)"
        rng = f"new {S}Range(x, 3)"
        st_str = '(x == 0 ? "Band" : "ananas")'

        if name in ("AsSpan", "AsMemory"):
            pref = f"var a = {arr}; "
            arg_list = []
            for i, p in enumerate(kinds):
                if p == "String":
                    arg_list.append(st_str)
                elif p == "!!0[]":
                    arg_list.append("a")
                elif p == "System.ArraySegment`1<!!0>":
                    arg_list.append(seg_i)
                elif p == "Int32":
                    arg_list.append("x" if i == 1 else "2")
                elif p == "System.Index":
                    arg_list.append(idx)
                elif p == "System.Range":
                    arg_list.append(rng)
                else:
                    return
            targs = "<int>" if mode == "10" else ""
            yield from emit_value("Int32", f"{ME}.{name}{targs}({', '.join(arg_list)}).Length", pref, [0, 1])
            return

        if name == "CopyTo" and len(kinds) == 2:
            if kinds == ["!!0[]", "System.Span`1<!!0>"]:
                yield from emit_value("Int32", "b[3]", f"var a = {arr}; var b = new int[4]; {ME}.CopyTo<int>(a, new {S}Span<int>(b));", [0, 1])
            elif kinds == ["!!0[]", "System.Memory`1<!!0>"]:
                yield from emit_value("Int32", "b[3]", f"var a = {arr}; var b = new int[4]; {ME}.CopyTo<int>(a, new {S}Memory<int>(b));", [0, 1])
            return

        if name == "Reverse" and kinds == ["System.Span`1<!!0>"]:
            yield from emit_value("Int32", "a[0]", f"var a = {arr}; {ME}.Reverse<int>(new {S}Span<int>(a));", [0, 1])
            return

        if name == "IsWhiteSpace" and kinds == ["System.ReadOnlySpan`1<Char>"]:
            yield from emit_value("Boolean", f'{ME}.IsWhiteSpace(new {S}ReadOnlySpan<char>(x == 0 ? new char[] {{ \' \', \'\\t\' }} : new char[] {{ \'a\' }}))', values=[0, 1])
            return

        if name in ("EnumerateLines", "EnumerateRunes") and len(kinds) == 1:
            if not kinds[0].startswith("System.ReadOnlySpan"):
                return
            pref = "var ca = x == 0 ? new char[] { 'a', '\\n', 'b' } : new char[] { 'c' };"
            yield from emit_value("Boolean", f"{ME}.{name}({ros_c}).MoveNext()", pref, [0, 1])
            return

        if name in ("ToLower", "ToUpper", "ToLowerInvariant", "ToUpperInvariant"):
            pref = "var ca = x == 0 ? new char[] { 'A', 'b' } : new char[] { 'C', 'd' }; var dst = new char[2];"
            extra = f", {INV}" if len(kinds) == 3 else ""
            yield from emit_value("Int32", f"{ME}.{name}({ros_c}, new {S}Span<char>(dst){extra})", pref, [0, 1])
            return

        if name in ("Trim", "TrimStart", "TrimEnd"):
            pref = f"var a = new int[] {{ 1, 2, x + 1, 1 }}; var ca = new char[] {{ ' ', 'a', (char)('b' + x), ' ' }};"
            if mode == "00":
                first = {"System.Memory`1<Char>": mem_c, "System.ReadOnlyMemory`1<Char>": rom_c,
                         "System.Span`1<Char>": sp_c, "System.ReadOnlySpan`1<Char>": ros_c}.get(kinds[0])
                if not first:
                    return
                if len(kinds) == 1:
                    yield from emit_value("Int32", f"{ME}.{name}({first}).Length", pref, [0, 1])
                elif kinds[1] == "Char":
                    yield from emit_value("Int32", f"{ME}.{name}({first}, ' ').Length", pref, [0, 1])
                elif kinds[1] == "System.ReadOnlySpan`1<Char>":
                    yield from emit_value("Int32", f"{ME}.{name}({first}, {ros_c2}).Length", pref, [0, 1])
                return
            if mode == "10" and len(kinds) == 2:
                first = {"System.Memory`1<!!0>": mem_i, "System.ReadOnlyMemory`1<!!0>": rom_i,
                         "System.Span`1<!!0>": sp_i, "System.ReadOnlySpan`1<!!0>": ros_i}.get(kinds[0])
                if not first:
                    return
                second = "1" if kinds[1] == "!!0" else f"new {S}ReadOnlySpan<int>(new int[] {{ 1 }})"
                yield from emit_value("Int32", f"{ME}.{name}<int>({first}, {second}).Length", pref, [0, 1])
            return

        if name == "Overlaps":
            if not kinds[0].startswith("System.ReadOnlySpan"):
                return
            pref = f"var a = {arr};"
            second = f"new {S}ReadOnlySpan<int>(a, x, 2)"
            if len(kinds) == 2:
                yield from emit_value("Boolean", f"{ME}.Overlaps<int>({ros_i}, {second})", pref, [0, 1])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "(ok ? off : -1)", f"{pref} bool ok = {ME}.Overlaps<int>({ros_i}, {second}, out int off);", [0, 1])
            return

        if name == "Replace" and mode == "10":
            pref = f"var a = new int[] {{ 1, 2, x + 1, 1 }}; var dst = new int[4];"
            if kinds == ["System.Span`1<!!0>", "!!0", "!!0"]:
                yield from emit_value("Int32", "a[0]", f"{pref} {ME}.Replace<int>({sp_i}, 1, 9);", [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<!!0>", "System.Span`1<!!0>", "!!0", "!!0"]:
                yield from emit_value("Int32", "dst[0]", f"{pref} {ME}.Replace<int>({ros_i}, new {S}Span<int>(dst), 1, 9);", [0, 1])
            elif kinds == ["System.Span`1<!!0>", "!!0", "!!0", "System.Collections.Generic.IEqualityComparer`1<!!0>"]:
                yield from emit_value("Int32", "a[0]", f"{pref} {ME}.Replace<int>({sp_i}, 1, 9, {eq_i});", [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<!!0>", "System.Span`1<!!0>", "!!0", "!!0", "System.Collections.Generic.IEqualityComparer`1<!!0>"]:
                yield from emit_value("Int32", "dst[0]", f"{pref} {ME}.Replace<int>({ros_i}, new {S}Span<int>(dst), 1, 9, {eq_i});", [0, 1])
            return

        if name == "Sort" and mode == "10":
            pref = f"var a = new int[] {{ 3, x, 1, 2 }}; var b = new int[] {{ 30, 10, 20, 40 }};"
            if kinds == ["System.Span`1<!!0>"]:
                yield from emit_value("Int32", "a[0]", f"{pref} {ME}.Sort<int>({sp_i});", [0, 1])
            elif kinds == ["System.Span`1<!!0>", "System.Span`1<!!1>"]:
                yield from emit_value("Int32", "b[0]", f"{pref} {ME}.Sort<int, int>({sp_i}, new {S}Span<int>(b));", [0, 1])
            elif kinds == ["System.Span`1<!!0>", "!!1"]:
                yield from emit_value("Int32", "a[0]", f"{pref} {ME}.Sort<int, {S}Collections.Generic.IComparer<int>>({sp_i}, {cmp_i});", [0, 1])
            elif kinds == ["System.Span`1<!!0>", "System.Span`1<!!1>", "!!2"]:
                yield from emit_value("Int32", "b[0]", f"{pref} {ME}.Sort<int, int, {S}Collections.Generic.IComparer<int>>({sp_i}, new {S}Span<int>(b), {cmp_i});", [0, 1])
            return

        if name == "BinarySearch" and mode == "10":
            if not kinds[0].startswith("System.ReadOnlySpan"):
                return
            pref = "var a = new int[] { 0, 1, 2, 3 };"
            if arity == 1 and len(kinds) == 2:
                yield from emit_value("Int32", f"{ME}.BinarySearch<int>({ros_i}, ({S}IComparable<int>)(x + 1))", pref, [0, 1])
            elif arity == 2 and len(kinds) == 2:
                yield from emit_value("Int32", f"{ME}.BinarySearch<int, int>({ros_i}, x + 1)", pref, [0, 1])
            elif arity == 2 and len(kinds) == 3:
                yield from emit_value("Int32", f"{ME}.BinarySearch<int, {S}Collections.Generic.IComparer<int>>({ros_i}, x + 1, {cmp_i})", pref, [0, 1])
            return

        if name in ("CompareTo", "Equals", "Contains", "StartsWith", "EndsWith", "IndexOf", "LastIndexOf") and mode == "00":
            if kinds == ["System.ReadOnlySpan`1<Char>", "System.ReadOnlySpan`1<Char>", "System.StringComparison"]:
                pref = "var ca = x == 0 ? new char[] { 'a', 'b', 'c' } : new char[] { 'b', 'c', 'a' };"
                yield from emit_value(ret, f"{ME}.{name}({ros_c}, new {S}ReadOnlySpan<char>(new char[] {{ 'a', 'b' }}), {sc_ord})", pref, [0, 1])
            return

        # General generic search/compare/sequence methods on Span<int>/ReadOnlySpan<int>
        if mode == "10" and arity == 1 and name in (
            "CommonPrefixLength", "Contains", "ContainsAny", "ContainsAnyExcept",
            "ContainsAnyInRange", "ContainsAnyExceptInRange", "Count", "CountAny",
            "EndsWith", "IndexOf", "IndexOfAny", "IndexOfAnyExcept",
            "IndexOfAnyInRange", "IndexOfAnyExceptInRange", "LastIndexOf",
            "LastIndexOfAny", "LastIndexOfAnyExcept", "LastIndexOfAnyInRange",
            "LastIndexOfAnyExceptInRange", "SequenceCompareTo", "SequenceEqual", "StartsWith",
        ):
            pref = f"var a = new int[] {{ 10, 20, x + 20, 40 }};"
            if kinds[0] != "System.ReadOnlySpan`1<!!0>":
                return
            args = []
            for i, p in enumerate(kinds):
                if i == 0 and p == "System.ReadOnlySpan`1<!!0>":
                    args.append(ros_i)
                elif p == "System.ReadOnlySpan`1<!!0>":
                    args.append(ros_i2)
                elif p == "!!0":
                    args.append(["10", "20", "30", "40"][min(i - 1, 3)])
                elif p == "System.Collections.Generic.IEqualityComparer`1<!!0>":
                    args.append(eq_i)
                elif p == "System.Collections.Generic.IComparer`1<!!0>":
                    args.append(cmp_i)
                else:
                    return
            yield from emit_value(ret, f"{ME}.{name}<int>({', '.join(args)})", pref, [0, 1])


# ---------------------------------------------------------------------------
# F4: System.Type, RuntimeHelpers, safe Unsafe
# ---------------------------------------------------------------------------
TYPE_BOOL_PROPS = {
    "ContainsGenericParameters", "HasElementType", "IsAbstract", "IsAnsiClass",
    "IsArray", "IsAutoClass", "IsAutoLayout", "IsByRef", "IsByRefLike",
    "IsCOMObject", "IsClass", "IsConstructedGenericType", "IsContextful",
    "IsEnum", "IsExplicitLayout", "IsFunctionPointer", "IsGenericMethodParameter",
    "IsGenericParameter", "IsGenericType", "IsGenericTypeDefinition",
    "IsGenericTypeParameter", "IsImport", "IsInterface", "IsLayoutSequential",
    "IsMarshalByRef", "IsNested", "IsNestedAssembly", "IsNestedFamANDAssem",
    "IsNestedFamORAssem", "IsNestedFamily", "IsNestedPrivate", "IsNestedPublic",
    "IsNotPublic", "IsPointer", "IsPrimitive", "IsPublic", "IsSZArray",
    "IsSealed", "IsSignatureType", "IsSpecialName", "IsTypeDefinition",
    "IsUnicodeClass", "IsUnmanagedFunctionPointer", "IsValueType",
    "IsVariableBoundArray", "IsVisible",
}


def f_type_runtime(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    if owner == "Type":
        t01 = "(x == 0 ? typeof(int) : typeof(string))"
        if kind == "property":
            if name in TYPE_BOOL_PROPS:
                sel = "(x == 0 ? typeof(int[]) : typeof(System.DayOfWeek))" if name in ("IsArray", "IsSZArray", "HasElementType", "IsEnum") else t01
                yield from emit_value("Boolean", f"{sel}.{name}", values=[0, 1])
            elif name == "Namespace":
                yield from emit_value("Int32", f"{t01}.Namespace.Length", values=[0, 1])
            elif name == "FullName":
                yield from emit_value("Int32", f"{t01}.FullName.Length", values=[0, 1])
            elif name == "Attributes":
                yield from emit_value("Int32", f"(int){t01}.Attributes", values=[0, 1])
            elif name == "BaseType":
                yield from emit_value("Boolean", f"({t01}.BaseType == typeof({S}ValueType))", values=[0, 1])
            elif name == "UnderlyingSystemType":
                yield from emit_value("Boolean", f"({t01}.UnderlyingSystemType == typeof(int))", values=[0, 1])
            elif name == "GenericTypeArguments":
                yield from emit_value("Int32", f"(x == 0 ? typeof({S}Collections.Generic.List<int>) : typeof(int)).GenericTypeArguments.Length", values=[0, 1])
            elif name == "TypeHandle":
                yield from emit_value("Boolean", f"{t01}.TypeHandle.Equals(default({S}RuntimeTypeHandle))", values=[0, 1])
            return
        if kind == "method":
            if name == "GetTypeCode" and kinds == ["System.Type"]:
                yield from emit_value("Int32", f"(int){S}Type.GetTypeCode({t01})", values=[0, 1])
            elif name == "GetTypeHandle" and kinds == ["Object"]:
                yield from emit_value("Boolean", f'{S}Type.GetTypeHandle(x == 0 ? (object)1 : "a").Equals(typeof(int).TypeHandle)', values=[0, 1])
            elif name == "GetArrayRank" and not kinds:
                yield from emit_value("Int32", "(x == 0 ? typeof(int[]) : typeof(int[,])).GetArrayRank()", values=[0, 1])
            elif name == "GetElementType" and not kinds:
                yield from emit_value("Boolean", "(x == 0 ? typeof(int[]) : typeof(string[])).GetElementType() == typeof(int)", values=[0, 1])
            elif name == "GetEnumUnderlyingType" and not kinds:
                yield from emit_value("Boolean", f"(x == 0 ? typeof({S}DayOfWeek) : typeof({S}StringComparison)).GetEnumUnderlyingType() == typeof(int)", values=[0, 1])
            elif name == "GetEnumNames" and not kinds:
                yield from emit_value("Int32", f"(x == 0 ? typeof({S}DayOfWeek) : typeof({S}StringComparison)).GetEnumNames().Length", values=[0, 1])
            elif name == "GetEnumName" and kinds == ["Object"]:
                yield from emit_value("Int32", f"typeof({S}DayOfWeek).GetEnumName((object)x).Length", values=[0, 1])
            elif name == "IsEnumDefined" and kinds == ["Object"]:
                yield from emit_value("Boolean", f"typeof({S}DayOfWeek).IsEnumDefined((object)x)", values=[0, 1])
            elif name == "IsAssignableFrom" and kinds == ["System.Type"]:
                yield from emit_value("Boolean", f"typeof(object).IsAssignableFrom({t01})", values=[0, 1])
            elif name == "IsAssignableTo" and kinds == ["System.Type"]:
                yield from emit_value("Boolean", f"{t01}.IsAssignableTo(typeof({S}ValueType))", values=[0, 1])
            elif name == "IsInstanceOfType" and kinds == ["Object"]:
                yield from emit_value("Boolean", f'typeof(int).IsInstanceOfType(x == 0 ? (object)1 : "a")', values=[0, 1])
            elif name == "IsSubclassOf" and kinds == ["System.Type"]:
                yield from emit_value("Boolean", f"{t01}.IsSubclassOf(typeof({S}ValueType))", values=[0, 1])
            elif name == "IsEquivalentTo" and kinds == ["System.Type"]:
                yield from emit_value("Boolean", f"{t01}.IsEquivalentTo(typeof(int))", values=[0, 1])
            elif name == "Equals" and kinds == ["System.Type"]:
                yield from emit_value("Boolean", f"{t01}.Equals(typeof(int))", values=[0, 1])
            elif name == "op_Equality":
                yield from emit_value("Boolean", f"({t01} == typeof(int))", values=[0, 1])
            elif name == "op_Inequality":
                yield from emit_value("Boolean", f"({t01} != typeof(int))", values=[0, 1])
            elif name == "GetGenericArguments" and not kinds:
                yield from emit_value("Int32", f"(x == 0 ? typeof({S}Collections.Generic.List<int>) : typeof(int)).GetGenericArguments().Length", values=[0, 1])
            elif name == "GetGenericTypeDefinition" and not kinds:
                yield from emit_value("Boolean", f"typeof({S}Collections.Generic.List<int>).GetGenericTypeDefinition() == typeof({S}Collections.Generic.List<>)", values=[0])
            elif name == "GetInterfaces" and not kinds:
                yield from emit_value("Int32", f"{t01}.GetInterfaces().Length", values=[0, 1])
            elif name == "MakeArrayType" and not kinds:
                yield from emit_value("Boolean", f"{t01}.MakeArrayType() == typeof(int[])", values=[0, 1])
            elif name == "MakeArrayType" and kinds == ["Int32"]:
                yield from emit_value("Boolean", f"typeof(int).MakeArrayType(x + 1).IsArray", values=[0, 1])
            elif name == "MakeByRefType" and not kinds:
                yield from emit_value("Boolean", f"{t01}.MakeByRefType().IsByRef", values=[0, 1])
            elif name == "MakePointerType" and not kinds:
                yield from emit_value("Boolean", f"{t01}.MakePointerType().IsPointer", values=[0, 1])
            elif name == "MakeGenericType" and kinds == ["System.Type[]"]:
                yield from emit_value("Boolean", f"typeof({S}Nullable<>).MakeGenericType(new {S}Type[] {{ typeof(int) }}) == typeof(int?)", values=[0])
        return

    if owner == "Runtime.CompilerServices.RuntimeHelpers":
        RH = S + "Runtime.CompilerServices.RuntimeHelpers"
        if kind == "method":
            if name == "IsReferenceOrContainsReferences":
                yield from emit_value("Boolean", f"{RH}.IsReferenceOrContainsReferences<int>()", values=[0])
            elif name == "GetSubArray":
                yield from emit_value("Int32", f"{RH}.GetSubArray<int>(new int[] {{ 10, 20, 30, 40 }}, new {S}Range(x, 3))[0]", values=[0, 1])
            elif name == "Equals" and kinds == ["Object", "Object"]:
                yield from emit_value("Boolean", f'{RH}.Equals((object)1, (object)(x + 1))', values=[0, 1])
            elif name == "GetObjectValue" and kinds == ["Object"]:
                yield from emit_value("Int32", f"(int){RH}.GetObjectValue((object)(x + 5))", values=[0, 1])
            elif name == "SizeOf" and kinds == ["System.RuntimeTypeHandle"]:
                yield from emit_value("Int32", f"{RH}.SizeOf((x == 0 ? typeof(int) : typeof(long)).TypeHandle)", values=[0, 1])
            elif name == "GetUninitializedObject":
                yield from emit_value("Boolean", f"{RH}.GetUninitializedObject(typeof({S}Version)) != null", values=[0])
            elif name == "TryEnsureSufficientExecutionStack":
                yield from emit_value("Boolean", f"{RH}.TryEnsureSufficientExecutionStack()", values=[0])
            elif name == "EnsureSufficientExecutionStack":
                yield from emit_value("Int32", "x + 1", f"{RH}.EnsureSufficientExecutionStack();", [0, 1])
        return

    if owner == "Runtime.CompilerServices.Unsafe":
        if kind != "method":
            return
        U = S + "Runtime.CompilerServices.Unsafe"
        if name == "SizeOf" and not kinds:
            yield from emit_value("Int32", f"{U}.SizeOf<long>()", values=[0])
        elif name == "BitCast":
            yield from emit_value("Int32", f"{U}.BitCast<uint, int>((uint)(x + 5))", values=[0, 1])
        elif name == "SkipInit":
            yield from emit_value("Int32", "v", f"{U}.SkipInit<int>(out int v); v = x + 3;", [0, 1])
        elif name == "NullRef":
            yield from emit_value("Boolean", f"{U}.IsNullRef<int>(ref {U}.NullRef<int>())", values=[0])
        elif name == "IsNullRef":
            yield from emit_value("Boolean", f"{U}.IsNullRef<int>(ref v)", "int v = x;", [0, 1])
        elif name == "AreSame":
            yield from emit_value("Boolean", f"{U}.AreSame<int>(ref a[0], ref a[x])", "var a = new int[] { 1, 2 };", [0, 1])
        elif name == "As" and arity == 1 and kinds == ["Object"]:
            yield from emit_value("Int32", f'{U}.As<string>((object)(x == 0 ? "a" : "bb")).Length', values=[0, 1])
        elif name == "As" and arity == 2 and kinds == ["!!0&"]:
            yield from emit_value("UInt32", f"{U}.As<int, uint>(ref v)", "int v = x + 7;", [0, 1])
        elif name == "AsRef" and kinds == ["!!0&"]:
            yield from emit_value("Int32", f"{U}.AsRef<int>(in v)", "int v = x + 7;", [0, 1])
        elif name == "ByteOffset":
            yield from emit_value("IntPtr", f"{U}.ByteOffset<int>(ref a[0], ref a[x])", "var a = new int[] { 1, 2 };", [0, 1])
        elif name in ("IsAddressGreaterThan", "IsAddressGreaterThanOrEqualTo", "IsAddressLessThan", "IsAddressLessThanOrEqualTo"):
            yield from emit_value("Boolean", f"{U}.{name}<int>(ref a[x], ref a[1])", "var a = new int[] { 1, 2 };", [0, 1])
        elif name == "ReadUnaligned" and kinds == ["Byte&"]:
            yield from emit_value("Int32", f"{U}.ReadUnaligned<int>(ref b[0])", "var b = new byte[] { (byte)(x + 1), 2, 0, 0 };", [0, 1])
        elif name == "WriteUnaligned" and kinds == ["Byte&", "!!0"]:
            yield from emit_value("Int32", "b[0]", f"var b = new byte[4]; {U}.WriteUnaligned<int>(ref b[0], x + 9);", [0, 1])
        elif name in ("CopyBlock", "CopyBlockUnaligned") and kinds == ["Byte&", "Byte&", "UInt32"]:
            yield from emit_value("Int32", "d[0]", f"var s = new byte[] {{ (byte)(x + 9) }}; var d = new byte[1]; {U}.{name}(ref d[0], ref s[0], 1u);", [0, 1])
        elif name in ("InitBlock", "InitBlockUnaligned") and kinds == ["Byte&", "Byte", "UInt32"]:
            yield from emit_value("Int32", "d[0]", f"var d = new byte[1]; {U}.{name}(ref d[0], (byte)(x + 7), 1u);", [0, 1])
        elif name == "Unbox":
            yield from emit_value("Int32", f"{U}.Unbox<int>((object)(x + 4))", values=[0, 1])


# ---------------------------------------------------------------------------
# F5: TupleExtensions, TimeSpan, Guid, DateOnly, TimeOnly, DateTimeOffset, Version, Index/Range/ValueTuple
# ---------------------------------------------------------------------------
def build_tuple_expr(n, is_val, start="x"):
    cls = f"{S}{'ValueTuple' if is_val else 'Tuple'}"
    if n <= 7:
        args = ", ".join(f"{start} + {i}" for i in range(n))
        ts = ", ".join(["int"] * n)
        return f"new {cls}<{ts}>({args})"
    head = ", ".join(f"{start} + {i}" for i in range(7))
    rest = build_tuple_expr(n - 7, is_val, f"({start} + 7)")
    rest_t = tuple_type_name(n - 7, is_val)
    ts = ", ".join(["int"] * 7 + [rest_t])
    return f"new {cls}<{ts}>({head}, {rest})"


def tuple_type_name(n, is_val):
    cls = f"{S}{'ValueTuple' if is_val else 'Tuple'}"
    if n <= 7:
        return f"{cls}<{', '.join(['int'] * n)}>"
    return f"{cls}<{', '.join(['int'] * 7 + [tuple_type_name(n - 7, is_val)])}>"


def f_structs(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    if owner == "TupleExtensions":
        if kind != "method":
            return
        TE = S + "TupleExtensions"
        if name == "ToValueTuple" and arity >= 1:
            t_expr = build_tuple_expr(arity, False)
            tail = f"Item{arity}" if arity <= 7 else "Rest.Item1"
            yield from emit_value("Int32", f"{TE}.ToValueTuple({t_expr}).{tail}", values=[0, 1])
        elif name == "ToTuple" and arity >= 1:
            vt_expr = build_tuple_expr(arity, True)
            tail = f"Item{arity}" if arity <= 7 else "Rest.Item1"
            yield from emit_value("Int32", f"{TE}.ToTuple({vt_expr}).{tail}", values=[0, 1])
        elif name == "Deconstruct" and arity >= 1:
            t_expr = build_tuple_expr(arity, False)
            outs = ", ".join(f"out int v{i}" for i in range(arity))
            yield from emit_value("Int32", f"v0 + v{arity - 1}", f"{TE}.Deconstruct({t_expr}, {outs});", [0, 1])
        return

    if owner == "Index":
        if kind == "property" and name in ("Start", "End"):
            yield from emit_value("Int32", f"{S}Index.{name}.GetOffset(5)", values=[0])
        elif kind == "method" and name == "op_Implicit":
            yield from emit_value("Int32", "idx.Value", f"{S}Index idx = x + 1;", [0, 1])
        return

    if owner == "ValueTuple":
        if kind == "method" and name == "Create" and not kinds:
            yield from emit_value("Int32", f"{S}ValueTuple.Create().CompareTo(default({S}ValueTuple))", values=[0])
        return

    if owner == "TimeSpan":
        TS = S + "TimeSpan"
        a = f"new {TS}(x + 1, 2, 3)"
        b = f"new {TS}(1, 2, 3)"
        if name == "Compare" and len(kinds) == 2:
            yield from emit_value("Int32", f"{TS}.Compare({a}, {b})", values=[0, 1])
        elif name == "Equals" and mode == "00" and len(kinds) == 2:
            yield from emit_value("Boolean", f"{TS}.Equals({a}, {b})", values=[0, 1])
        elif name.startswith("From") and mode == "00":
            args = ", ".join(lit(k, "x + 1" if i == 0 else "1") for i, k in enumerate(kinds))
            yield from emit_value("Int64", f"{TS}.{name}({args}).Ticks", values=[0, 1])
        elif name == "op_UnaryNegation":
            yield from emit_value("Int64", f"(-{a}).Ticks", values=[0, 1])
        elif name == "op_UnaryPlus":
            yield from emit_value("Int64", f"(+{a}).Ticks", values=[0, 1])
        elif name == "op_Addition":
            yield from emit_value("Int64", f"({a} + {b}).Ticks", values=[0, 1])
        elif name == "op_Subtraction":
            yield from emit_value("Int64", f"({a} - {b}).Ticks", values=[0, 1])
        elif name == "op_Multiply":
            expr = f"(2.0 * {a}).Ticks" if kinds[0] == "Double" else f"({a} * 2.0).Ticks"
            yield from emit_value("Int64", expr, values=[0, 1])
        elif name == "op_Division":
            if kinds[1] == "Double":
                yield from emit_value("Int64", f"({a} / 2.0).Ticks", values=[0, 1])
            else:
                yield from emit_value("Double", f"({a} / {b})", values=[0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({a} {op} {b})", values=[0, 1])
        elif name == "Parse" and kinds == ["String", "System.IFormatProvider"]:
            yield from emit_value("Int64", f'{TS}.Parse(x == 0 ? "01:02:03" : "02:03:04", {INV}).Ticks', values=[0, 1])
        elif name == "TryParse" and kinds == ["String", "System.IFormatProvider", "System.TimeSpan&"]:
            yield from emit_value("Int64", "(ok ? ts.Ticks : -1L)",
                                  f'bool ok = {TS}.TryParse(x == 0 ? "01:02:03" : "02:03:04", {INV}, out var ts);', [0, 1])
        return

    if owner == "Guid":
        G = S + "Guid"
        g1 = f"new {G}(x + 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)"
        g2 = f"new {G}(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11)"
        gs = '(x == 0 ? "01020304-0506-0708-090a-0b0c0d0e0f10" : "11020304-0506-0708-090a-0b0c0d0e0f10")'
        gb = "new byte[] { (byte)(x + 1), 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 }"
        if kind == "property" and name == "AllBitsSet":
            yield from emit_value("Int32", f"{G}.AllBitsSet.Variant", values=[0])
        elif kind == "constructor":
            if kinds == ["String"]:
                yield from emit_value("Int32", f"new {G}({gs}).Version", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Byte>"]:
                yield from emit_value("Int32", f"new {G}(new {S}ReadOnlySpan<byte>({gb})).Version", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Byte>", "Boolean"]:
                yield from emit_value("Int32", f"new {G}(new {S}ReadOnlySpan<byte>({gb}), true).Version", values=[0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({g1} {op} {g2})", values=[0, 1])
        elif name == "TryWriteBytes":
            if len(kinds) == 1:
                yield from emit_value("Int32", "(ok ? b[0] : -1)",
                                      f"var b = new byte[16]; bool ok = {g1}.TryWriteBytes(new {S}Span<byte>(b));", [0, 1])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "(ok ? w + b[0] : -1)",
                                      f"var b = new byte[16]; bool ok = {g1}.TryWriteBytes(new {S}Span<byte>(b), true, out int w);", [0, 1])
        elif name == "Parse":
            if kinds == ["String"]:
                yield from emit_value("Int32", f"{G}.Parse({gs}).Version", values=[0, 1])
            elif kinds == ["String", "System.IFormatProvider"]:
                yield from emit_value("Int32", f"{G}.Parse({gs}, {INV}).Version", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>"]:
                yield from emit_value("Int32", f"{G}.Parse({S}MemoryExtensions.AsSpan({gs})).Version", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.IFormatProvider"]:
                yield from emit_value("Int32", f"{G}.Parse({S}MemoryExtensions.AsSpan({gs}), {INV}).Version", values=[0, 1])
        elif name == "ParseExact":
            if kinds == ["String", "String"]:
                yield from emit_value("Int32", f'{G}.ParseExact({gs}, "D").Version', values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.ReadOnlySpan`1<Char>"]:
                yield from emit_value("Int32", f'{G}.ParseExact({S}MemoryExtensions.AsSpan({gs}), {S}MemoryExtensions.AsSpan("D")).Version', values=[0, 1])
        elif name == "TryParse":
            if kinds == ["String", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f"bool ok = {G}.TryParse({gs}, out var g);", [0, 1])
            elif kinds == ["String", "System.IFormatProvider", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f"bool ok = {G}.TryParse({gs}, {INV}, out var g);", [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f"bool ok = {G}.TryParse({S}MemoryExtensions.AsSpan({gs}), out var g);", [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.IFormatProvider", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f"bool ok = {G}.TryParse({S}MemoryExtensions.AsSpan({gs}), {INV}, out var g);", [0, 1])
        elif name == "TryParseExact":
            if kinds == ["String", "String", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f'bool ok = {G}.TryParseExact({gs}, "D", out var g);', [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.ReadOnlySpan`1<Char>", "System.Guid&"]:
                yield from emit_value("Int32", "(ok ? g.Version : -1)", f'bool ok = {G}.TryParseExact({S}MemoryExtensions.AsSpan({gs}), {S}MemoryExtensions.AsSpan("D"), out var g);', [0, 1])
        return

    if owner == "DateOnly":
        D = S + "DateOnly"
        d1 = f"new {D}(2020 + x, 2, 28)"
        d2 = f"new {D}(2020, 2, 28)"
        if kind == "property" and name in ("MinValue", "MaxValue"):
            yield from emit_value("Int32", f"{D}.{name}.DayNumber", values=[0])
        elif name == "Deconstruct":
            yield from emit_value("Int32", "y + m + d", f"{d1}.Deconstruct(out int y, out int m, out int d);", [0, 1])
        elif name == "FromDateTime":
            yield from emit_value("Int32", f"{D}.FromDateTime(new {S}DateTime(2020 + x, 3, 15, 0, 0, 0, {S}DateTimeKind.Utc)).DayNumber", values=[0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({d1} {op} {d2})", values=[0, 1])
        elif name == "TryParse" and kinds == ["String", "System.IFormatProvider", "System.DateOnly&"]:
            yield from emit_value("Int32", "(ok ? v.DayNumber : -1)",
                                  f'bool ok = {D}.TryParse(x == 0 ? "2020-02-28" : "2021-03-01", {INV}, out var v);', [0, 1])
        return

    if owner == "TimeOnly":
        TO = S + "TimeOnly"
        t1 = f"new {TO}(10 + x, 20, 30)"
        t2 = f"new {TO}(10, 20, 30)"
        if kind == "property" and name in ("MinValue", "MaxValue"):
            yield from emit_value("Int64", f"{TO}.{name}.Ticks", values=[0])
        elif name == "FromDateTime":
            yield from emit_value("Int64", f"{TO}.FromDateTime(new {S}DateTime(2020, 1, 1, 10 + x, 20, 30, {S}DateTimeKind.Utc)).Ticks", values=[0, 1])
        elif name == "FromTimeSpan":
            yield from emit_value("Int64", f"{TO}.FromTimeSpan(new {S}TimeSpan(10 + x, 20, 30)).Ticks", values=[0, 1])
        elif name == "Add" and len(kinds) == 2:
            yield from emit_value("Int32", "r.Hour + wd * 100", f"var r = {t1}.Add(new {S}TimeSpan(20, 0, 0), out int wd);", [0, 1])
        elif name == "AddHours" and len(kinds) == 2:
            yield from emit_value("Int32", "r.Hour + wd * 100", f"var r = {t1}.AddHours(20.0, out int wd);", [0, 1])
        elif name == "AddMinutes" and len(kinds) == 2:
            yield from emit_value("Int32", "r.Minute + wd * 100", f"var r = {t1}.AddMinutes(90.0, out int wd);", [0, 1])
        elif name == "Deconstruct":
            outs = ", ".join(f"out int v{i}" for i in range(len(kinds)))
            yield from emit_value("Int32", " + ".join(f"v{i}" for i in range(len(kinds))), f"{t1}.Deconstruct({outs});", [0, 1])
        elif name == "op_Subtraction":
            yield from emit_value("Int64", f"({t1} - {t2}).Ticks", values=[0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({t1} {op} {t2})", values=[0, 1])
        return

    if owner == "DateTimeOffset":
        DTO = S + "DateTimeOffset"
        ts0 = f"{S}TimeSpan.Zero"
        ts1 = f"new {S}TimeSpan(x, 0, 0)"
        inst = "(x == 0 ? 637134336001234567L : 637502999998765432L)"
        d1 = f"new {DTO}({inst}, {ts1})"
        d2 = f"new {DTO}(637134336001234567L, {ts0})"
        if kind == "constructor":
            if kinds == ["Int64", "System.TimeSpan"]:
                yield from emit_value("Int64", f"new {DTO}({inst}, {ts1}).UtcTicks", values=[0, 1])
            elif kinds == ["System.DateTime", "System.TimeSpan"]:
                yield from emit_value("Int64", f"new {DTO}(new {S}DateTime({inst}, {S}DateTimeKind.Unspecified), {ts1}).UtcTicks", values=[0, 1])
            elif kinds == ["System.DateOnly", "System.TimeOnly", "System.TimeSpan"]:
                yield from emit_value("Int64", f"new {DTO}(new {S}DateOnly(2020 + x, 2, 28), new {S}TimeOnly(10, 20), {ts0}).UtcTicks", values=[0, 1])
            elif len(kinds) in (7, 8, 9) and kinds[-1] == "System.TimeSpan" and all(k == "Int32" for k in kinds[:-1]):
                flds = ["2020 + x", "2", "28", "10", "20", "30", "123", "456"][:len(kinds) - 1]
                yield from emit_value("Int64", f"new {DTO}({', '.join(flds)}, {ts0}).UtcTicks", values=[0, 1])
            return
        if kind == "property":
            if name in ("Ticks", "UtcTicks"):
                yield from emit_value("Int64", f"{d1}.{name}", values=[0, 1])
            elif name in ("Date", "DateTime", "UtcDateTime"):
                yield from emit_value("Int64", f"{d1}.{name}.Ticks", values=[0, 1])
            elif name in ("Offset", "TimeOfDay"):
                yield from emit_value("Int64", f"{d1}.{name}.Ticks", values=[0, 1])
            return
        if name in ("AddDays", "AddHours", "AddMinutes", "AddSeconds", "AddMilliseconds", "AddMicroseconds"):
            yield from emit_value("Int64", f"{d1}.{name}(1.25).UtcTicks", values=[0, 1])
        elif name in ("AddMonths", "AddYears"):
            yield from emit_value("Int64", f"{d1}.{name}(1).UtcTicks", values=[0, 1])
        elif name == "AddTicks":
            yield from emit_value("Int64", f"{d1}.AddTicks(123L).UtcTicks", values=[0, 1])
        elif name == "Add":
            yield from emit_value("Int64", f"{d1}.Add(new {S}TimeSpan(1, 0, 0)).UtcTicks", values=[0, 1])
        elif name == "Subtract":
            if kinds == ["System.TimeSpan"]:
                yield from emit_value("Int64", f"{d1}.Subtract(new {S}TimeSpan(1, 0, 0)).UtcTicks", values=[0, 1])
            elif kinds == ["System.DateTimeOffset"]:
                yield from emit_value("Int64", f"{d1}.Subtract({d2}).Ticks", values=[0, 1])
        elif name == "Compare":
            yield from emit_value("Int32", f"{DTO}.Compare({d1}, {d2})", values=[0, 1])
        elif name == "Equals" and mode == "00":
            yield from emit_value("Boolean", f"{DTO}.Equals({d1}, {d2})", values=[0, 1])
        elif name == "EqualsExact":
            yield from emit_value("Boolean", f"{d1}.EqualsExact({d2})", values=[0, 1])
        elif name == "Deconstruct":
            yield from emit_value("Int32", "d.Day + t.Hour + o.Hours",
                                  f"{d1}.Deconstruct(out var d, out var t, out var o);", [0, 1])
        elif name == "FromUnixTimeSeconds":
            yield from emit_value("Int64", f"{DTO}.FromUnixTimeSeconds(1700000000L + x).UtcTicks", values=[0, 1])
        elif name == "FromUnixTimeMilliseconds":
            yield from emit_value("Int64", f"{DTO}.FromUnixTimeMilliseconds(1700000000000L + x).UtcTicks", values=[0, 1])
        elif name == "ToUnixTimeSeconds":
            yield from emit_value("Int64", f"{d1}.ToUnixTimeSeconds()", values=[0, 1])
        elif name == "ToUnixTimeMilliseconds":
            yield from emit_value("Int64", f"{d1}.ToUnixTimeMilliseconds()", values=[0, 1])
        elif name == "ToOffset":
            yield from emit_value("Int64", f"{d1}.ToOffset(new {S}TimeSpan(2, 0, 0)).Ticks", values=[0, 1])
        elif name == "ToUniversalTime":
            yield from emit_value("Int64", f"{d1}.ToUniversalTime().Ticks", values=[0, 1])
        elif name == "op_Addition":
            yield from emit_value("Int64", f"({d1} + new {S}TimeSpan(1, 0, 0)).UtcTicks", values=[0, 1])
        elif name == "op_Subtraction":
            if kinds[1] == "System.TimeSpan":
                yield from emit_value("Int64", f"({d1} - new {S}TimeSpan(1, 0, 0)).UtcTicks", values=[0, 1])
            else:
                yield from emit_value("Int64", f"({d1} - {d2}).Ticks", values=[0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({d1} {op} {d2})", values=[0, 1])
        return

    if owner == "Version":
        V = S + "Version"
        v1 = f"new {V}(1 + x, 2, 3, 4)"
        v2 = f"new {V}(1, 2, 3, 4)"
        vs = '(x == 0 ? "1.2.3" : "2.3.4")'
        if kind == "constructor":
            if not kinds:
                yield from emit_value("Int32", f"new {V}().Major", values=[0])
            elif kinds == ["String"]:
                yield from emit_value("Int32", f"new {V}({vs}).Major", values=[0, 1])
            elif all(k == "Int32" for k in kinds):
                args = ", ".join(["1 + x", "2", "3", "4"][:len(kinds)])
                yield from emit_value("Int32", f"new {V}({args}).Major", values=[0, 1])
            return
        if name == "Clone":
            yield from emit_value("Int32", f"(({V}){v1}.Clone()).Major", values=[0, 1])
        elif name == "CompareTo" and kinds == ["Object"]:
            yield from emit_value("Int32", f"{v1}.CompareTo((object){v2})", values=[0, 1])
        elif name == "Parse":
            if kinds == ["String"]:
                yield from emit_value("Int32", f"{V}.Parse({vs}).Minor", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>"]:
                yield from emit_value("Int32", f"{V}.Parse({S}MemoryExtensions.AsSpan({vs})).Minor", values=[0, 1])
        elif name == "TryParse":
            if kinds == ["String", "System.Version&"]:
                yield from emit_value("Int32", "(ok ? r.Minor : -1)", f"bool ok = {V}.TryParse({vs}, out var r);", [0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>", "System.Version&"]:
                yield from emit_value("Int32", "(ok ? r.Minor : -1)", f"bool ok = {V}.TryParse({S}MemoryExtensions.AsSpan({vs}), out var r);", [0, 1])
        elif name in ("op_Equality", "op_Inequality", "op_LessThan", "op_LessThanOrEqual", "op_GreaterThan", "op_GreaterThanOrEqual"):
            op = {"op_Equality": "==", "op_Inequality": "!=", "op_LessThan": "<",
                  "op_LessThanOrEqual": "<=", "op_GreaterThan": ">", "op_GreaterThanOrEqual": ">="}[name]
            yield from emit_value("Boolean", f"({v1} {op} {v2})", values=[0, 1])


# ---------------------------------------------------------------------------
# F6: Math/MathF remainder, Text.Ascii, Array, ArraySegment<T>, StringBuilder
# ---------------------------------------------------------------------------
def f_misc_runtime(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    if owner in ("Math", "MathF"):
        M = S + owner
        if name == "DivRem":
            if len(kinds) == 2:
                t = kinds[0]
                yield from emit_value(t, "r.Quotient + r.Remainder",
                                      f"var r = {M}.DivRem({lit(t, 'x + 17')}, {lit(t, '5')});", [0, 1])
            elif len(kinds) == 3:
                t = kinds[0]
                c = CS_TYPE[t]
                yield from emit_value(t, "q + rem",
                                      f"var q = {M}.DivRem({lit(t, 'x + 17')}, {lit(t, '5')}, out {c} rem);", [0, 1])
        elif name == "BigMul" and len(kinds) == 3:
            t = kinds[0]
            c = CS_TYPE[t]
            yield from emit_value(t, "hi ^ lo",
                                  f"var hi = {M}.BigMul({lit(t, 'x + 1000000')}, {lit(t, '999999')}, out {c} lo);", [0, 1])
        elif name == "SinCos":
            t = kinds[0]
            yield from emit_value(t, "r.Sin", f"var r = {M}.SinCos({lit(t, 'x + 1')});", [0, 1])
        elif name == "Round" and len(kinds) == 3:
            t = kinds[0]
            yield from emit_value(t, f"{M}.Round({lit(t, 'x + 1')} / {lit(t, '2')}, 1, {S}MidpointRounding.ToEven)", values=[0, 1])
        elif name == "Clamp" and kinds == ["System.Decimal", "System.Decimal", "System.Decimal"]:
            yield from emit_value("Decimal", f"{M}.Clamp((decimal)(x + 5), 2m, 31m)", values=[0, 1])
        return

    if owner == "Text.Ascii":
        A = S + "Text.Ascii"
        sb = "new byte[] { 65, (byte)(66 + x), 32 }"
        sc = "new char[] { 'A', (char)('B' + x), ' ' }"
        rb = f"new {S}ReadOnlySpan<byte>({sb})"
        rc = f"new {S}ReadOnlySpan<char>({sc})"
        if name == "IsValid":
            if kinds == ["Byte"]:
                yield from emit_value("Boolean", f"{A}.IsValid((byte)(65 + x * 100))", values=[0, 1])
            elif kinds == ["Char"]:
                yield from emit_value("Boolean", f"{A}.IsValid((char)(65 + x * 200))", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Byte>"]:
                yield from emit_value("Boolean", f"{A}.IsValid({rb})", values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>"]:
                yield from emit_value("Boolean", f"{A}.IsValid({rc})", values=[0, 1])
        elif name in ("Equals", "EqualsIgnoreCase") and len(kinds) == 2:
            a1 = rb if "<Byte>" in kinds[0] else rc
            a2 = f"new {S}ReadOnlySpan<byte>(new byte[] {{ 65, 66, 32 }})" if "<Byte>" in kinds[1] else f"new {S}ReadOnlySpan<char>(new char[] {{ 'a', 'b', ' ' }})"
            yield from emit_value("Boolean", f"{A}.{name}({a1}, {a2})", values=[0, 1])
        elif name in ("Trim", "TrimStart", "TrimEnd") and len(kinds) == 1:
            a1 = rb if "<Byte>" in kinds[0] else rc
            yield from emit_value("Int32", f"{A}.{name}({a1}).End.Value", values=[0, 1])
        elif name in ("FromUtf16", "ToUtf16", "ToLower", "ToUpper") and len(kinds) == 3:
            a1 = rb if "<Byte>" in kinds[0] else rc
            dst_t = "byte" if "<Byte>" in kinds[1] else "char"
            yield from emit_value("Int32", "(int)st + w * 10",
                                  f"var dst = new {dst_t}[4]; var st = {A}.{name}({a1}, new {S}Span<{dst_t}>(dst), out int w);", [0, 1])
        elif name in ("ToLowerInPlace", "ToUpperInPlace") and len(kinds) == 2:
            is_b = "<Byte>" in kinds[0]
            pref = f"var buf = {sb if is_b else sc};"
            sp = f"new {S}Span<{'byte' if is_b else 'char'}>(buf)"
            yield from emit_value("Int32", "(int)st + w * 10 + buf[0]",
                                  f"{pref} var st = {A}.{name}({sp}, out int w);", [0, 1])
        return

    if owner == "Array":
        AR = S + "Array"
        arr = "new int[] { 3, x + 1, 2, 0 }"
        if kind == "property" and name == "MaxLength":
            yield from emit_value("Int32", f"{AR}.MaxLength", values=[0])
        elif name == "Fill":
            if len(kinds) == 2:
                yield from emit_value("Int32", "a[2]", f"var a = new int[4]; {AR}.Fill<int>(a, x + 9);", [0, 1])
            elif len(kinds) == 4:
                yield from emit_value("Int32", "a[2]", f"var a = new int[4]; {AR}.Fill<int>(a, x + 9, 1, 2);", [0, 1])
        elif name == "Clear":
            if len(kinds) == 1:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Clear((global::System.Array)a);", [0, 1])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Clear((global::System.Array)a, 1, 2);", [0, 1])
        elif name == "Copy":
            if kinds == ["System.Array", "System.Array", "Int32"]:
                yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; {AR}.Copy((global::System.Array)s, (global::System.Array)d, 4);", [0, 1])
            elif kinds == ["System.Array", "System.Array", "Int64"]:
                yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; {AR}.Copy((global::System.Array)s, (global::System.Array)d, 4L);", [0, 1])
            elif kinds == ["System.Array", "Int32", "System.Array", "Int32", "Int32"]:
                yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; {AR}.Copy((global::System.Array)s, 0, (global::System.Array)d, 0, 4);", [0, 1])
            elif kinds == ["System.Array", "Int64", "System.Array", "Int64", "Int64"]:
                yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; {AR}.Copy((global::System.Array)s, 0L, (global::System.Array)d, 0L, 4L);", [0, 1])
        elif name == "ConstrainedCopy":
            yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; {AR}.ConstrainedCopy((global::System.Array)s, 0, (global::System.Array)d, 0, 4);", [0, 1])
        elif name == "CopyTo":
            idx_lit = "0L" if kinds[1] == "Int64" else "0"
            yield from emit_value("Int32", "d[1]", f"var s = {arr}; var d = new int[4]; ((global::System.Array)s).CopyTo((global::System.Array)d, {idx_lit});", [0, 1])
        elif name == "Reverse":
            if kinds == ["System.Array"]:
                yield from emit_value("Int32", "a[0]", f"var a = {arr}; {AR}.Reverse((global::System.Array)a);", [0, 1])
            elif kinds == ["System.Array", "Int32", "Int32"]:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Reverse((global::System.Array)a, 1, 2);", [0, 1])
            elif kinds == ["!!0[]"]:
                yield from emit_value("Int32", "a[0]", f"var a = {arr}; {AR}.Reverse<int>(a);", [0, 1])
            elif kinds == ["!!0[]", "Int32", "Int32"]:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Reverse<int>(a, 1, 2);", [0, 1])
        elif name == "Resize":
            yield from emit_value("Int32", "a.Length", f"var a = new int[] {{ 1, 2 }}; {AR}.Resize<int>(ref a, x + 3);", [0, 1])
        elif name == "Sort":
            if kinds == ["System.Array"]:
                yield from emit_value("Int32", "a[0]", f"var a = {arr}; {AR}.Sort((global::System.Array)a);", [0, 1])
            elif kinds == ["System.Array", "Int32", "Int32"]:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Sort((global::System.Array)a, 0, 4);", [0, 1])
            elif kinds == ["!!0[]"]:
                yield from emit_value("Int32", "a[0]", f"var a = {arr}; {AR}.Sort<int>(a);", [0, 1])
            elif kinds == ["!!0[]", "Int32", "Int32"]:
                yield from emit_value("Int32", "a[1]", f"var a = {arr}; {AR}.Sort<int>(a, 0, 4);", [0, 1])
        elif name == "CreateInstance" and kinds == ["System.Type", "Int32"]:
            yield from emit_value("Int32", f"{AR}.CreateInstance(typeof(int), x + 2).Length", values=[0, 1])
        elif name == "SetValue" and kinds == ["Object", "Int32"]:
            yield from emit_value("Int32", "a[1]", f"var a = new int[3]; ((global::System.Array)a).SetValue((object)(x + 9), 1);", [0, 1])
        elif name == "SetValue" and kinds == ["Object", "Int64"]:
            yield from emit_value("Int32", "a[1]", f"var a = new int[3]; ((global::System.Array)a).SetValue((object)(x + 9), 1L);", [0, 1])
        return

    if owner == "ArraySegment`1":
        AS = S + "ArraySegment<int>"
        arr = "new int[] { 10, 20, 30, x + 40 }"
        seg = f"new {AS}({arr}, 0, 4)"
        if kind == "property" and name == "Empty":
            yield from emit_value("Int32", f"{AS}.Empty.Count", values=[0])
        elif name == "CopyTo":
            if kinds == ["!0[]"]:
                yield from emit_value("Int32", "b[3]", f"var b = new int[4]; {seg}.CopyTo(b);", [0, 1])
            elif kinds == ["!0[]", "Int32"]:
                yield from emit_value("Int32", "b[3]", f"var b = new int[4]; {seg}.CopyTo(b, 0);", [0, 1])
            elif kinds == ["System.ArraySegment`1<!0>"]:
                yield from emit_value("Int32", "b[3]", f"var b = new int[4]; {seg}.CopyTo(new {AS}(b));", [0, 1])
        elif name == "Equals" and kinds == ["System.ArraySegment`1<!0>"]:
            yield from emit_value("Boolean", "s.Equals(x == 0 ? s : default)", f"var s = {seg};", [0, 1])
        elif name == "GetEnumerator":
            yield from emit_value("Int32", "(e.MoveNext() ? e.Current : -1)", f"var e = {seg}.GetEnumerator();", [0, 1])
        elif name == "op_Implicit":
            yield from emit_value("Int32", "s.Count", f"{AS} s = {arr};", [0, 1])
        elif name == "op_Equality":
            yield from emit_value("Boolean", "(s == (x == 0 ? s : default))", f"var s = {seg};", [0, 1])
        elif name == "op_Inequality":
            yield from emit_value("Boolean", "(s != (x == 0 ? s : default))", f"var s = {seg};", [0, 1])
        return

    if owner == "Text.StringBuilder":
        SB = S + "Text.StringBuilder"
        sb = f'new {SB}("abc")'
        if kind == "constructor":
            if not kinds:
                yield from emit_value("Int32", f"new {SB}().Length", values=[0])
            elif kinds == ["String", "Int32"]:
                yield from emit_value("Int32", f'new {SB}("ab", x + 8).Capacity', values=[0, 1])
            elif kinds == ["String", "Int32", "Int32", "Int32"]:
                yield from emit_value("Int32", f'new {SB}("abcd", x, 2, 8).Length', values=[0, 1])
            return
        if name == "Append":
            if len(kinds) == 1:
                p = kinds[0].removeprefix("System.")
                if p in PRIMS or p in ("Decimal", "String", "Object"):
                    yield from emit_value("Int32", f"{sb}.Append({lit(p, 'x + 1')}).Length", values=[0, 1])
                elif p == "Char[]":
                    yield from emit_value("Int32", f"{sb}.Append(new char[] {{ 'd', (char)('e' + x) }}).Length", values=[0, 1])
                elif p == "ReadOnlySpan`1<Char>":
                    yield from emit_value("Int32", f"{sb}.Append(new {S}ReadOnlySpan<char>(new char[] {{ 'd', (char)('e' + x) }})).Length", values=[0, 1])
                elif p == "ReadOnlyMemory`1<Char>":
                    yield from emit_value("Int32", f"{sb}.Append(new {S}ReadOnlyMemory<char>(new char[] {{ 'd', (char)('e' + x) }})).Length", values=[0, 1])
                elif p == "Text.StringBuilder":
                    yield from emit_value("Int32", f'{sb}.Append(new {SB}(x == 0 ? "x" : "yz")).Length', values=[0, 1])
            elif kinds == ["Char", "Int32"]:
                yield from emit_value("Int32", f"{sb}.Append('z', x + 2).Length", values=[0, 1])
            elif kinds == ["String", "Int32", "Int32"]:
                yield from emit_value("Int32", f'{sb}.Append("wxyz", x, 2).Length', values=[0, 1])
            elif kinds == ["Char[]", "Int32", "Int32"]:
                yield from emit_value("Int32", f"{sb}.Append(new char[] {{ 'w', 'x', 'y' }}, x, 2).Length", values=[0, 1])
        elif name == "AppendLine":
            if not kinds:
                yield from emit_value("Int32", f"{sb}.AppendLine().Length", values=[0])
            elif kinds == ["String"]:
                yield from emit_value("Int32", f'{sb}.AppendLine(x == 0 ? "a" : "bc").Length', values=[0, 1])
        elif name == "Clear":
            yield from emit_value("Int32", f"{sb}.Clear().Length", values=[0])
        elif name == "EnsureCapacity":
            yield from emit_value("Int32", f"{sb}.EnsureCapacity(x + 32)", values=[0, 1])
        elif name == "Remove":
            yield from emit_value("Int32", f"{sb}.Remove(x, 1).Length", values=[0, 1])
        elif name == "Equals":
            if kinds == ["System.Text.StringBuilder"]:
                yield from emit_value("Boolean", f'{sb}.Equals(new {SB}(x == 0 ? "abc" : "abd"))', values=[0, 1])
            elif kinds == ["System.ReadOnlySpan`1<Char>"]:
                yield from emit_value("Boolean", f"{sb}.Equals(new {S}ReadOnlySpan<char>(x == 0 ? new char[] {{ 'a', 'b', 'c' }} : new char[] {{ 'x' }}))", values=[0, 1])
        elif name == "Replace":
            if kinds == ["Char", "Char"]:
                yield from emit_value("Int32", f"{sb}.Replace('a', (char)('x' + x))[0]", values=[0, 1])
            elif kinds == ["String", "String"]:
                yield from emit_value("Int32", f'{sb}.Replace("b", x == 0 ? "bb" : "bbb").Length', values=[0, 1])
            elif kinds == ["Char", "Char", "Int32", "Int32"]:
                yield from emit_value("Int32", f"{sb}.Replace('a', (char)('x' + x), 0, 2)[0]", values=[0, 1])
            elif kinds == ["String", "String", "Int32", "Int32"]:
                yield from emit_value("Int32", f'{sb}.Replace("b", x == 0 ? "bb" : "bbb", 0, 3).Length', values=[0, 1])
        elif name == "CopyTo":
            if kinds == ["Int32", "Char[]", "Int32", "Int32"]:
                yield from emit_value("Int32", "dst[0]", f"var dst = new char[3]; {sb}.CopyTo(x, dst, 0, 2);", [0, 1])
            elif kinds == ["Int32", "System.Span`1<Char>", "Int32"]:
                yield from emit_value("Int32", "dst[0]", f"var dst = new char[3]; {sb}.CopyTo(x, new {S}Span<char>(dst), 2);", [0, 1])
        elif name == "ToString" and kinds == ["Int32", "Int32"]:
            yield from emit_value("Int32", f"{sb}.ToString(x, 2)[0]", values=[0, 1])


# ---------------------------------------------------------------------------
# F7: System.Collections.Generic (Comparer, EqualityComparer, List, Queue, Stack)
# ---------------------------------------------------------------------------
def f_collections(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    G = S + "Collections.Generic."
    if owner == "Collections.Generic.Comparer`1":
        C = G + "Comparer<int>"
        if kind == "property" and name == "Default":
            yield from emit_value("Boolean", f"{C}.Default != null", values=[0])
        elif name == "Compare":
            yield from emit_value("Int32", f"{C}.Default.Compare(x, 1)", values=[0, 1])
        elif name == "Create":
            yield from emit_value("Int32", f"{C}.Create((a, b) => a - b).Compare(x, 1)", values=[0, 1])
        return

    if owner == "Collections.Generic.EqualityComparer`1":
        E = G + "EqualityComparer<int>"
        if kind == "property" and name == "Default":
            yield from emit_value("Boolean", f"{E}.Default != null", values=[0])
        elif name == "Equals":
            yield from emit_value("Boolean", f"{E}.Default.Equals(x, 1)", values=[0, 1])
        elif name == "GetHashCode":
            yield from emit_value("Int32", f"{E}.Default.GetHashCode(x + 7)", values=[0, 1])
        elif name == "Create":
            yield from emit_value("Boolean", f"{E}.Create((a, b) => a == b, a => a).Equals(x, 1)", values=[0, 1])
        return

    if owner == "Collections.Generic.List`1":
        L = G + "List<int>"
        mk = f"var l = new {L}(new int[] {{ 1, 2, 3, 4 }});"
        if kind == "constructor":
            if not kinds:
                yield from emit_value("Int32", f"new {L}().Count", values=[0])
            elif kinds == ["Int32"]:
                yield from emit_value("Int32", f"new {L}(x + 4).Capacity", values=[0, 1])
            elif len(kinds) == 1:
                yield from emit_value("Int32", f"new {L}(new int[] {{ 1, x + 2 }}).Count", values=[0, 1])
            return
        if kind == "property":
            if name == "Count":
                yield from emit_value("Int32", "l.Count", mk, [0])
            elif name == "Capacity":
                yield from emit_value("Int32", "l.Capacity", f"var l = new {L}(x + 4);", [0, 1])
            elif name == "Item":
                yield from emit_value("Int32", "l[x]", mk, [0, 1])
            return
        if name == "Add":
            yield from emit_value("Int32", "l.Count", f"var l = new {L}(4); l.Add(x);", [0, 1])
        elif name == "AddRange":
            yield from emit_value("Int32", "l.Count", f"var l = new {L}(4); l.AddRange(new int[] {{ 1, x }});", [0, 1])
        elif name == "AsReadOnly":
            yield from emit_value("Int32", "l.AsReadOnly().Count", mk, [0])
        elif name == "BinarySearch":
            if len(kinds) == 1:
                yield from emit_value("Int32", "l.BinarySearch(x + 2)", mk, [0, 1])
            elif len(kinds) == 2:
                yield from emit_value("Int32", f"l.BinarySearch(x + 2, ({G}IComparer<int>)null)", mk, [0, 1])
            elif len(kinds) == 4:
                yield from emit_value("Int32", f"l.BinarySearch(0, 4, x + 2, ({G}IComparer<int>)null)", mk, [0, 1])
        elif name == "Clear":
            yield from emit_value("Int32", "l.Count", f"{mk} l.Clear();", [0])
        elif name == "Contains":
            yield from emit_value("Boolean", "l.Contains(x + 1)", mk, [0, 1])
        elif name == "CopyTo":
            if len(kinds) == 1:
                yield from emit_value("Int32", "a[x]", f"{mk} var a = new int[4]; l.CopyTo(a);", [0, 1])
            elif len(kinds) == 2:
                yield from emit_value("Int32", "a[x]", f"{mk} var a = new int[4]; l.CopyTo(a, 0);", [0, 1])
            elif len(kinds) == 4:
                yield from emit_value("Int32", "a[0]", f"{mk} var a = new int[4]; l.CopyTo(x, a, 0, 2);", [0, 1])
        elif name == "EnsureCapacity":
            yield from emit_value("Int32", "l.EnsureCapacity(x + 8)", f"var l = new {L}(2);", [0, 1])
        elif name == "GetEnumerator":
            yield from emit_value("Int32", "(e.MoveNext() ? e.Current : -1)", f"{mk} var e = l.GetEnumerator();", [0])
        elif name == "GetRange":
            yield from emit_value("Int32", "l.GetRange(x, 2).Count", mk, [0, 1])
        elif name == "IndexOf":
            if len(kinds) == 1:
                yield from emit_value("Int32", "l.IndexOf(x + 2)", mk, [0, 1])
            elif len(kinds) == 2:
                yield from emit_value("Int32", "l.IndexOf(x + 2, 1)", mk, [0, 1])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "l.IndexOf(x + 2, 1, 3)", mk, [0, 1])
        elif name == "Insert":
            yield from emit_value("Int32", "l[x]", f"{mk} l.Insert(x, 99);", [0, 1])
        elif name == "InsertRange":
            yield from emit_value("Int32", "l.Count", f"{mk} l.InsertRange(x, new int[] {{ 9 }});", [0, 1])
        elif name == "LastIndexOf":
            if len(kinds) == 1:
                yield from emit_value("Int32", "l.LastIndexOf(x + 2)", mk, [0, 1])
            elif len(kinds) == 2:
                yield from emit_value("Int32", "l.LastIndexOf(x + 2, 3)", mk, [0, 1])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "l.LastIndexOf(x + 2, 3, 3)", mk, [0, 1])
        elif name == "Remove":
            yield from emit_value("Boolean", "l.Remove(x + 1)", mk, [0, 1])
        elif name == "RemoveAt":
            yield from emit_value("Int32", "l.Count", f"{mk} l.RemoveAt(x);", [0, 1])
        elif name == "RemoveRange":
            yield from emit_value("Int32", "l.Count", f"{mk} l.RemoveRange(x, 2);", [0, 1])
        elif name == "Reverse":
            if not kinds:
                yield from emit_value("Int32", "l[0]", f"{mk} l.Reverse();", [0])
            elif len(kinds) == 2:
                yield from emit_value("Int32", "l[1]", f"{mk} l.Reverse(x, 2);", [0, 1])
        elif name == "Slice":
            yield from emit_value("Int32", "l.Slice(x, 2).Count", mk, [0, 1])
        elif name == "Sort":
            if not kinds:
                yield from emit_value("Int32", "l[0]", f"{mk} l.Sort();", [0])
            elif kinds == ["System.Collections.Generic.IComparer`1<!0>"]:
                yield from emit_value("Int32", "l[0]", f"{mk} l.Sort(({G}IComparer<int>)null);", [0])
            elif len(kinds) == 3:
                yield from emit_value("Int32", "l[0]", f"{mk} l.Sort(x, 2, ({G}IComparer<int>)null);", [0, 1])
        elif name == "ToArray":
            yield from emit_value("Int32", "l.ToArray()[x]", mk, [0, 1])
        elif name == "TrimExcess":
            yield from emit_value("Int32", "l.Capacity", f"var l = new {L}(16); l.Add(x); l.TrimExcess();", [0, 1])
        return

    if owner in ("Collections.Generic.Queue`1", "Collections.Generic.Stack`1"):
        is_q = "Queue" in owner
        T = G + ("Queue<int>" if is_q else "Stack<int>")
        mk = f"var c = new {T}(new int[] {{ 1, x + 2, 3 }});"
        if kind == "constructor":
            if not kinds:
                yield from emit_value("Int32", f"new {T}().Count", values=[0])
            elif kinds == ["Int32"]:
                yield from emit_value("Int32", f"new {T}(x + 4).Capacity", values=[0, 1])
            else:
                yield from emit_value("Int32", f"new {T}(new int[] {{ 1, x + 2 }}).Count", values=[0, 1])
            return
        if kind == "property":
            if name in ("Count", "Capacity"):
                yield from emit_value("Int32", f"c.{name}", mk, [0, 1])
            return
        if name == "Clear":
            yield from emit_value("Int32", "c.Count", f"{mk} c.Clear();", [0, 1])
        elif name == "Contains":
            yield from emit_value("Boolean", "c.Contains(x + 1)", mk, [0, 1])
        elif name == "CopyTo":
            yield from emit_value("Int32", "a[0]", f"{mk} var a = new int[4]; c.CopyTo(a, 0);", [0, 1])
        elif name == "EnsureCapacity":
            yield from emit_value("Int32", "c.EnsureCapacity(x + 8)", mk, [0, 1])
        elif name == "GetEnumerator":
            yield from emit_value("Int32", "(e.MoveNext() ? e.Current : -1)", f"{mk} var e = c.GetEnumerator();", [0, 1])
        elif name in ("Peek", "Dequeue", "Pop"):
            yield from emit_value("Int32", f"c.{name}()", mk, [0, 1])
        elif name in ("Enqueue", "Push"):
            yield from emit_value("Int32", "c.Count", f"var c = new {T}(4); c.{name}(x + 5);", [0, 1])
        elif name == "ToArray":
            yield from emit_value("Int32", "c.ToArray()[0]", mk, [0, 1])
        elif name == "TrimExcess":
            if not kinds:
                yield from emit_value("Int32", "c.Capacity", f"var c = new {T}(16); c.TrimExcess();", [0])
            else:
                yield from emit_value("Int32", "c.Capacity", f"var c = new {T}(16); c.TrimExcess(x + 4);", [0, 1])
        elif name in ("TryPeek", "TryDequeue", "TryPop"):
            yield from emit_value("Int32", "(ok ? v : -1)", f"{mk} bool ok = c.{name}(out int v);", [0, 1])


# ---------------------------------------------------------------------------
# F8: Fixed-Width System.Numerics (Vector2/3/4, Matrix3x2/4x4, Quaternion, Plane)
# ---------------------------------------------------------------------------
VEC_OPS = {
    "Abs", "Add", "Clamp", "CopySign", "Cross", "Distance", "DistanceSquared",
    "Divide", "Dot", "EqualsAll", "EqualsAny", "FusedMultiplyAdd", "Length",
    "LengthSquared", "Lerp", "Max", "Min", "Multiply", "Negate", "Normalize",
    "Reflect", "SquareRoot", "Subtract", "Sum",
    "Conjugate", "Inverse", "Invert", "GetDeterminant", "Transpose",
    "DotCoordinate", "DotNormal", "CreateTranslation", "CreateScale",
    "op_Addition", "op_Subtraction", "op_Multiply", "op_Division",
    "op_UnaryNegation", "op_Equality", "op_Inequality",
}
VEC_PROPS = {"Zero", "One", "UnitX", "UnitY", "UnitZ", "UnitW", "Identity"}


def vec_val(t, tag="a"):
    N = S + "Numerics."
    if t == "Vector2":
        return f"new {N}Vector2(x + 1f, 2f)" if tag == "a" else f"new {N}Vector2(3f, 4f)"
    if t == "Vector3":
        return f"new {N}Vector3(x + 1f, 2f, 3f)" if tag == "a" else f"new {N}Vector3(4f, 5f, 6f)"
    if t == "Vector4":
        return f"new {N}Vector4(x + 1f, 2f, 3f, 4f)" if tag == "a" else f"new {N}Vector4(5f, 6f, 7f, 8f)"
    if t == "Quaternion":
        return f"new {N}Quaternion(x + 1f, 2f, 3f, 4f)" if tag == "a" else f"new {N}Quaternion(1f, 0f, 0f, 1f)"
    if t == "Plane":
        return f"new {N}Plane(1f, 0f, 0f, x + 2f)"
    if t == "Matrix3x2":
        return f"new {N}Matrix3x2(x + 1f, 2f, 3f, 4f, 5f, 6f)" if tag == "a" else f"{N}Matrix3x2.Identity"
    if t == "Matrix4x4":
        return f"new {N}Matrix4x4(x + 1f,0f,0f,0f, 0f,2f,0f,0f, 0f,0f,3f,0f, 0f,0f,0f,1f)" if tag == "a" else f"{N}Matrix4x4.Identity"
    return None


def vec_scalar_proj(t, expr):
    if t in ("Vector2", "Vector3", "Vector4", "Quaternion"):
        return f"({expr}).X"
    if t == "Plane":
        return f"({expr}).D"
    if t in ("Matrix3x2", "Matrix4x4"):
        return f"({expr}).M11"
    return None


def f_vectors(owner, kind, name, parsed):
    mode, arity, kinds, ret = parsed
    short = owner.removeprefix("Numerics.")
    N = S + "Numerics."
    T = N + short
    if kind == "property":
        if name in VEC_PROPS:
            p = vec_scalar_proj(short, f"{T}.{name}")
            if p:
                yield from emit_value("Single", p, values=[0])
        return
    if kind == "constructor":
        if all(k == "Single" for k in kinds) and len(kinds) in (1, 2, 3, 4, 6, 16):
            args = ", ".join(["x + 1f"] + [f"{i + 1}f" for i in range(1, len(kinds))])
            p = vec_scalar_proj(short, f"new {T}({args})")
            if p:
                yield from emit_value("Single", p, values=[0, 1])
        return
    if kind != "method" or (name not in VEC_OPS and not (name == "Equals" and mode == "20" and kinds == [f"System.Numerics.{short}"])):
        return
    clean_k = [k.removeprefix("System.Numerics.").removeprefix("System.") for k in kinds]
    clean_r = ret.removeprefix("System.Numerics.").removeprefix("System.")
    if any(k.endswith("&") or k.endswith("*") for k in clean_k):
        return
    if name == "Invert" and len(clean_k) == 2:
        return  # handled via out param if desired; skip for cleanliness

    if name.startswith("op_"):
        op_map = {
            "op_Addition": "+", "op_Subtraction": "-", "op_Multiply": "*",
            "op_Division": "/", "op_Equality": "==", "op_Inequality": "!=",
        }
        if name == "op_UnaryNegation" and clean_k == [short]:
            expr = f"(-{vec_val(short, 'a')})"
        elif name in op_map and len(clean_k) == 2:
            a1 = "2f" if clean_k[0] == "Single" else vec_val(clean_k[0], "a")
            a2 = "2f" if clean_k[1] == "Single" else vec_val(clean_k[1], "b")
            if not a1 or not a2:
                return
            expr = f"({a1} {op_map[name]} {a2})"
        else:
            return
    elif mode == "20":
        args = []
        for i, k in enumerate(clean_k):
            v = "2f" if k == "Single" else vec_val(k, "b")
            if not v:
                return
            args.append(v)
        expr = f"{vec_val(short, 'a')}.{name}({', '.join(args)})"
    else:
        args = []
        for i, k in enumerate(clean_k):
            if k == "Single":
                v = "0.5f" if name == "Lerp" else "2f"
            else:
                v = vec_val(k, "a" if i == 0 else "b")
            if not v:
                return
            args.append(v)
        expr = f"{T}.{name}({', '.join(args)})"

    if clean_r in ("Single", "Boolean"):
        yield from emit_value(clean_r, expr, values=[0, 1])
    else:
        p = vec_scalar_proj(clean_r, expr)
        if p:
            yield from emit_value("Single", p, values=[0, 1])


DISPATCH = {
    "System.Threading": f_threading,
    "System.Memory": lambda o, k, n, p: f_binary(o, k, n, p) if o.startswith("Buffers.") else f_spans(o, k, n, p),
    "System.Collections": f_collections,
    "System.Numerics.Vectors": f_vectors,
}

SR_ROUTING = {
    "BitConverter": f_binary,
    "Buffer": f_binary,
    "Span`1": f_spans,
    "ReadOnlySpan`1": f_spans,
    "Memory`1": f_spans,
    "ReadOnlyMemory`1": f_spans,
    "Runtime.InteropServices.MemoryMarshal": f_spans,
    "Type": f_type_runtime,
    "Runtime.CompilerServices.RuntimeHelpers": f_type_runtime,
    "Runtime.CompilerServices.Unsafe": f_type_runtime,
    "TupleExtensions": f_structs,
    "Index": f_structs,
    "ValueTuple": f_structs,
    "TimeSpan": f_structs,
    "Guid": f_structs,
    "DateOnly": f_structs,
    "TimeOnly": f_structs,
    "DateTimeOffset": f_structs,
    "Version": f_structs,
    "Math": f_misc_runtime,
    "MathF": f_misc_runtime,
    "Text.Ascii": f_misc_runtime,
    "Array": f_misc_runtime,
    "ArraySegment`1": f_misc_runtime,
    "Text.StringBuilder": f_misc_runtime,
}


def select(row):
    """Yield (part, expression_or_block, values) for disjoint core BCL declarations."""
    if row["scope"] != "public" or row["kind"] not in ("property", "constructor", "method"):
        return
    if not row["type"].startswith("System."):
        return
    if list(numeric.numeric(row)) or list(receivers.select(row)):
        return
    asm = row["assembly_identity"].split(",", 1)[0]
    owner = row["type"][7:]
    handler = SR_ROUTING.get(owner) if asm == "System.Runtime" else DISPATCH.get(asm)
    if handler is None:
        return
    parsed = parse_sig(row["signature"])
    if parsed is None:
        return
    yield from handler(owner, row["kind"], row["name"], parsed)
