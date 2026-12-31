"""Public, deterministic instance signatures. No wall clock, locale or local time."""

import numeric

RUNTIME = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
STRUCTS = {"DateOnly", "TimeOnly", "DateTime", "DateTimeKind", "TimeSpan", "TypeCode", "Guid", "ValueTuple"}
S = "global::System."


def full(kind):
    return "valuetype [System.Runtime]System." + kind if kind in STRUCTS else kind


def probes():
    entries = {}

    def add(owner, name, params, result, expression, storage="Int32", prop=False):
        args = params.split(",") if params else []
        signature = (f"cc={'28' if prop else '20'} arity=0 required={len(args)} "
                     f"({','.join(map(full, args))})->{full(result)}")
        kind = "property" if prop else "constructor" if name == ".ctor" else "method"
        key = RUNTIME, "System." + owner, kind, name, signature
        if key in entries:
            raise ValueError("duplicate value declaration")
        if result == "Boolean":
            expression = f"({expression} ? 1 : 0)"
        if result == "Double":
            expression = f"{S}BitConverter.DoubleToInt64Bits({expression})"
        entries[key] = (expression, result in ("Int64", "Double") or storage == "Int64")

    utc = S + "DateTimeKind.Utc"
    instant = "(x == 0 ? 637134336001234567L : 637502999998765432L)"
    ticks = "(x == 0 ? 863990000001L : 123456789012L)"
    dt = f"new {S}DateTime({instant}, {utc})"
    time = f"new {S}TimeOnly({ticks})"
    day = f"new {S}DateOnly(2020 + x, 2, 28)"
    span = f"new {S}TimeSpan(x == 0 ? -123456789123L : 323456789123L)"
    delta = f"new {S}TimeSpan(123456789L)"
    guid = (f"new {S}Guid(42 + x, (short)2, (short)(0x4000 + x * 4096), "
            "(byte)(128 + x * 64), 4, 5, 6, 7, 8, 9, 10)")
    empty = f"default({S}ValueTuple)"
    for owner, value in (("DateTime", dt), ("TimeOnly", time), ("TimeSpan", span), ("DateOnly", day),
                         ("Guid", guid), ("ValueTuple", empty)):
        other = value.replace("x", "0") if owner != "Guid" else guid.replace("42 + x", "42")
        if owner != "ValueTuple":
            add(owner, "CompareTo", "Object", "Int32", f"{value}.CompareTo((object){other})")
        if owner == "DateTime":
            add(owner, "Equals", "Object", "Boolean", f"{value}.Equals((object){other})")
            add(owner, "GetHashCode", "", "Int32", f"{value}.GetHashCode()")
        if owner in ("Guid", "ValueTuple"):
            add(owner, "CompareTo", owner, "Int32", f"{value}.CompareTo({other})")
            add(owner, "Equals", owner, "Boolean", f"{value}.Equals({other})")
    # Nullable<T>'s direct members already belong to the extra sample.
    # A constrained call to Object is not a direct reference to its override.
    def constructor(owner, types, args):
        add(owner, ".ctor", types, "Void", f"new {S}{owner}({args}).Ticks", "Int64")

    for owner, value in (("TimeOnly", ticks), ("TimeSpan", instant), ("DateTime", instant)):
        constructor(owner, "Int64", value)
    for owner, fields, lengths in (
            ("TimeOnly", ["23 - x", "59", "12", "456", "789"], (2, 3, 4, 5)),
            ("TimeSpan", ["1 + x", "2", "3", "4", "567", "890"], (3, 4, 5, 6)),
            ("DateTime", ["2020 + x", "2", "28", "23", "59", "12", "456", "789"], (3, 6, 7, 8))):
        for n in lengths:
            types, args = ",".join(["Int32"] * n), ", ".join(fields[:n])
            constructor(owner, types, args)
            if owner == "DateTime" and n >= 6:
                constructor(owner, types + ",DateTimeKind", args + ", " + utc)
    constructor("DateTime", "Int64,DateTimeKind", f"{instant}, {utc}")
    constructor("DateTime", "DateOnly,TimeOnly", f"{day}, {time}")
    constructor("DateTime", "DateOnly,TimeOnly,DateTimeKind", f"{day}, {time}, {utc}")
    for signed in (True, False):
        types = ["Int32", "Int16", "Int16"] if signed else ["UInt32", "UInt16", "UInt16"]
        args = ["(42 + x)", "2", "(0x4000 + x * 4096)"]
        values = [f"({S}{kind}){value}" for kind, value in zip(types, args)]
        add("Guid", ".ctor", ",".join(types + ["Byte"] * 8), "Void",
            f"new {S}Guid({', '.join(values)}, 128, 1, 2, 3, 4, 5, 6, 7).Version")
    add("Guid", ".ctor", "Byte[]", "Void",
        f"new {S}Guid(new byte[] {{ 0,0,0,0,0,0,0,(byte)(64 + 16*x),0,0,0,0,0,0,0,0 }}).Version")
    add("Guid", ".ctor", "Int32,Int16,Int16,Byte[]", "Void",
        f"new {S}Guid(42, 2, (short)(0x4000 + x * 4096), new byte[8]).Version")

    def ticks_call(owner, value, name, params, args, result):
        add(owner, name, params, result, f"{value}.{name}({args}).Ticks", "Int64")

    for owner, value in (("DateTime", dt), ("TimeOnly", time), ("TimeSpan", span)):
        add(owner, "Ticks", "", "Int64", value + ".Ticks", prop=True)
        ticks_call(owner, value, "Add", "TimeSpan", delta, owner)
        if owner != "TimeOnly":
            ticks_call(owner, value, "Subtract", "TimeSpan", delta, owner)
    for name in ("Hours", "Minutes", "Seconds", "Milliseconds", "Microseconds", "Nanoseconds", "Days"):
        add("TimeSpan", "Total" + name, "", "Double", span + ".Total" + name, prop=True)
        if name != "Nanoseconds":
            ticks_call("DateTime", dt, "Add" + name, "Double", "1.25", "DateTime")
        if name in ("Hours", "Minutes"):
            ticks_call("TimeOnly", time, "Add" + name, "Double", "1.25", "TimeOnly")
    for name in ("Multiply", "Divide"):
        ticks_call("TimeSpan", span, name, "Double", "2.0", "TimeSpan")
    add("TimeSpan", "Divide", "TimeSpan", "Double", f"{span}.Divide({delta})")
    add("TimeOnly", "IsBetween", "TimeOnly,TimeOnly", "Boolean",
        f"{time}.IsBetween(new {S}TimeOnly(23, 0), new {S}TimeOnly(2, 0))")
    ticks_call("TimeOnly", time, "ToTimeSpan", "", "", "TimeSpan")
    ticks_call("DateOnly", day, "ToDateTime", "TimeOnly", time, "DateTime")
    ticks_call("DateOnly", day, "ToDateTime", "TimeOnly,DateTimeKind", f"{time}, {utc}", "DateTime")
    ticks_call("DateTime", dt, "Subtract", "DateTime", f"new {S}DateTime(637134336000000000L)", "TimeSpan")
    for op in ("AddMonths", "AddYears"):
        ticks_call("DateTime", dt, op, "Int32", "1", "DateTime")
    ticks_call("DateTime", dt, "AddTicks", "Int64", "-43L", "DateTime")
    for prop, kind in (("Date", "DateTime"), ("TimeOfDay", "TimeSpan")):
        add("DateTime", prop, "", kind, f"{dt}.{prop}.Ticks", "Int64", prop=True)
    add("DateTime", "Kind", "", "DateTimeKind", dt + ".Kind", prop=True)
    add("DateTime", "GetTypeCode", "", "TypeCode", dt + ".GetTypeCode()")
    for name in ("ToBinary", "ToFileTimeUtc", "ToFileTime", "ToOADate"):
        add("DateTime", name, "", "Double" if name == "ToOADate" else "Int64", f"{dt}.{name}()")
    for prop in ("Version", "Variant"):
        add("Guid", prop, "", "Int32", f"{guid}.{prop}", prop=True)
    add("Guid", "ToByteArray", "", "Byte[]", guid + ".ToByteArray()[0]")
    add("Guid", "ToByteArray", "Boolean", "Byte[]", guid + ".ToByteArray(true)[3]")
    return entries


ENTRIES = probes()


def select(row):
    if row["scope"] != "public" or list(numeric.numeric(row)):
        return
    key = tuple(row[k] for k in ("assembly_identity", "type", "kind", "name", "signature"))
    if key not in ENTRIES:
        return
    expression, wide = ENTRIES[key]
    yield "lo", f"unchecked((int)({expression}))", [0, 1]
    if wide:
        yield "hi", f"unchecked((int)((ulong)({expression}) >> 32))", [0, 1]
