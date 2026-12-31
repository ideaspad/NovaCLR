"""Side-effect-free System.Runtime expressions over two deterministic inputs.

Parameter spellings follow the pinned members.csv signature, minus the
System.Runtime qualification. A selected expression is a candidate only:
the caller must independently find the requested declaration in compiled IL.
"""
import re


IDENTITY = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
ORDINAL = "global::System.StringComparison.Ordinal"
TEXT = '(x == 0 ? "Band" : "ananas")'
WORDS = 'new string[] { "ab", x == 0 ? "c" : "def", "!" }'
NUMBERS = "new int[] { -2, 0, 2, x + 4 }"
ARRAY = f"((global::System.Array){NUMBERS})"
PART = f"new global::System.ArraySegment<int>({NUMBERS}, x, 4 - x)"
MAYBE = "(x == 0 ? default(int?) : new int?(x))"
INDEX = "new global::System.Index(1 + x, x != 0)"
RANGE = "new global::System.Range(new global::System.Index(x), global::System.Index.FromEnd(1))"


def strings():
    s = TEXT
    o = ORDINAL
    values = {
        "Length()": f"{s}.Length",
        "Chars(Int32)": f"{s}[x]",
        ".ctor(Char,Int32)": "new string('a', x + 1).Length",
        ".ctor(Char[])": "new string(new char[] { 'b', (char)(97 + x) })[1]",
        ".ctor(Char[],Int32,Int32)": "new string(new char[] { 'a', 'b', 'c' }, x, 2)[0]",
        "IsNullOrEmpty(String)": 'string.IsNullOrEmpty(x == 0 ? null : "x")',
        "IsNullOrWhiteSpace(String)": r'string.IsNullOrWhiteSpace(x == 0 ? " \t" : " x")',
        "CompareOrdinal(String,String)": f'string.CompareOrdinal({s}, "Band")',
        "CompareOrdinal(String,Int32,String,Int32,Int32)": f'string.CompareOrdinal({s}, 0, "Ban", 0, 3)',
        "Compare(String,String,StringComparison)": f'string.Compare({s}, "Band", {o})',
        "Compare(String,Int32,String,Int32,Int32,StringComparison)": f'string.Compare({s}, 0, "Ba", 0, 2, {o})',
        "Equals(String)": f'{s}.Equals("Band")',
        "Equals(String,String)": f'string.Equals({s}, "Band")',
        "Equals(String,StringComparison)": f'{s}.Equals("Band", {o})',
        "Equals(String,String,StringComparison)": f'string.Equals({s}, "Band", {o})',
        "op_Equality(String,String)": f'{s} == "Band"',
        "op_Inequality(String,String)": f'{s} != "Band"',
        "Contains(String)": f'{s}.Contains("na")',
        "Insert(Int32,String)": f'{s}.Insert(x, "xy")[0]',
        "Remove(Int32)": f"{s}.Remove(x + 1).Length",
        "Remove(Int32,Int32)": f"{s}.Remove(x, 1).Length",
        "Replace(Char,Char)": f"{s}.Replace('a', 'z')[0]",
        "Replace(String,String)": f'{s}.Replace("an", "#").Length',
        "Replace(String,String,StringComparison)": f'{s}.Replace("an", "#", {o}).Length',
        "ReplaceLineEndings(String)": r'(x == 0 ? "a\r\nb" : "a\nb\nc").ReplaceLineEndings("|").Length',
        "Substring(Int32)": f"{s}.Substring(1).Length",
        "Substring(Int32,Int32)": f"{s}.Substring(x, 2)[0]",
        "ToCharArray()": f"{s}.ToCharArray()[0]",
        "ToCharArray(Int32,Int32)": f"{s}.ToCharArray(x, 2)[0]",
        "ToUpperInvariant()": f"{s}.ToUpperInvariant()[0]",
        "ToLowerInvariant()": f"{s}.ToLowerInvariant()[0]",
        "Concat(String[])": f"string.Concat({WORDS}).Length",
        "Concat(Object[])": f"string.Concat((object[]){WORDS}).Length",
    }
    for op, needle in (("Contains", "s"), ("StartsWith", "B"), ("EndsWith", "s")):
        values[f"{op}(Char)"] = f"{s}.{op}('{needle}')"
        values[f"{op}(String,StringComparison)"] = f'{s}.{op}("{needle}", {o})'
    values["Contains(Char,StringComparison)"] = f"{s}.Contains('B', {o})"
    for op, start in (("IndexOf", "0"), ("LastIndexOf", "3")):
        for types, args in (("", ""), (",Int32", f", {start}"), (",Int32,Int32", f", {start}, 4")):
            values[f"{op}(Char{types})"] = f"{s}.{op}('B'{args})"
            values[f"{op}(String{types},StringComparison)"] = f'{s}.{op}("Ba"{args}, {o})'
            values[f"{op}Any(Char[]{types})"] = f"{s}.{op}Any(new char[] {{ 'B', 'd' }}{args})"
    for op, end in (("PadLeft", "0"), ("PadRight", "5")):
        values[f"{op}(Int32)"] = f"{s}.{op}(6)[{end}]"
        values[f"{op}(Int32,Char)"] = f"{s}.{op}(6, '-')[{end}]"
    for op in ("Trim", "TrimStart", "TrimEnd"):
        for kind, arg in (("", ""), ("Char", "' '"), ("Char[]", "new char[] { ' ', '-' }")):
            values[f"{op}({kind})"] = f'(x == 0 ? " a " : "-four-").{op}({arg}).Length'
    for n in (2, 3, 4):
        args = ", ".join([s] + ['"!"'] * (n - 1))
        values[f"Concat({','.join(['String'] * n)})"] = f"string.Concat({args}).Length"
    for kind, delimiter in (("String", '"-"'), ("Char", "'-'")):
        values[f"Join({kind},String[])"] = f"string.Join({delimiter}, {WORDS}).Length"
        values[f"Join({kind},String[],Int32,Int32)"] = f"string.Join({delimiter}, {WORDS}, 0, 2).Length"
        for suffix, count in (("", ""), (",Int32", ", 2")):
            values[f"Split({kind}{suffix},StringSplitOptions)"] = (
                f'(x == 0 ? "abc" : "a-b-c").Split({delimiter}{count}, global::System.StringSplitOptions.None).Length')
    return values


def arrays():
    values = {
        "Length()": f"((global::System.Array)new int[x + 1]).Length",
        "LongLength()": "((global::System.Array)new int[x + 1]).LongLength",
        "Rank()": f"{ARRAY}.Rank",
        "IsFixedSize()": f"{ARRAY}.IsFixedSize",
        "IsReadOnly()": f"{ARRAY}.IsReadOnly",
        "IsSynchronized()": f"{ARRAY}.IsSynchronized",
        "GetLength(Int32)": "((global::System.Array)new int[1 + x]).GetLength(0)",
        "GetLongLength(Int32)": "((global::System.Array)new int[1 + x]).GetLongLength(0)",
        "GetLowerBound(Int32)": f"{ARRAY}.GetLowerBound(0)",
        "GetUpperBound(Int32)": "((global::System.Array)new int[2 + x]).GetUpperBound(0)",
        "GetValue(Int32)": f"(int){ARRAY}.GetValue(x)",
        "GetValue(Int64)": f"(int){ARRAY}.GetValue((long)x)",
        "GetValue(Int32[])": f"(int){ARRAY}.GetValue(new int[] {{ x }})",
        "GetValue(Int64[])": f"(int){ARRAY}.GetValue(new long[] {{ x }})",
        "Clone()": f"((int[]){ARRAY}.Clone())[x]",
        "Empty()": "global::System.Array.Empty<int>().Length",
        "AsReadOnly(!!0[])": f"global::System.Array.AsReadOnly<int>({NUMBERS})[x]",
    }
    for op, start in (("IndexOf", 0), ("LastIndexOf", 3)):
        for kind, target, source in (("Array,Object", op, ARRAY), ("!!0[],!!0", op + "<int>", NUMBERS)):
            for suffix, args in (("", ""), (",Int32", f", {start}"), (",Int32,Int32", f", {start}, 4")):
                values[f"{op}({kind}{suffix})"] = f"global::System.Array.{target}({source}, x{args})"
    for generic, types, source in (("", "Array", ARRAY), ("<int>", "!!0[]", NUMBERS)):
        needle = "!!0" if generic else "Object"
        for extra, args in (("", ""), (",Int32,Int32", ", 0, 4")):
            values[f"BinarySearch({types}{extra},{needle})"] = (
                f"global::System.Array.BinarySearch{generic}({source}{args}, x)")
    return values


def tuples():
    result = {}
    for kind in ("Tuple", "ValueTuple"):
        owner = "global::System." + kind
        factories = result[kind] = {}
        for n in range(1, 9):
            fields = ", ".join(["x"] + [f"x + {i}" for i in range(1, n)])
            parameters = ",".join(f"!!{i}" for i in range(n))
            last = f"Item{n}" if n < 8 else "Rest.Item1"
            factories[f"Create({parameters})"] = f"{owner}.Create({fields}).{last}"
            types = ["int"] * n
            args = [f"x + {i}" for i in range(n)]
            if n == 8:
                types[-1] = f"{owner}<int>"
                args[-1] = f"new {types[-1]}(x + 7)"
            ctor = f"new {owner}<{', '.join(types)}>"
            value = f"{ctor}({', '.join(args)})"
            other = value.replace("x + ", "0 + ")
            parameters = ",".join(f"!{i}" for i in range(n))
            cases = result[f"{kind}`{n}"] = {f".ctor({parameters})": f"{value}.{last}"}
            if kind == "Tuple":
                for i in range(1, min(n, 7) + 1):
                    cases[f"Item{i}()"] = f"{value}.Item{i}"
                if n == 8:
                    cases["Rest()"] = f"{value}.Rest.Item1"
            else:
                for op in ("CompareTo", "Equals"):
                    cases[f"{op}(ValueTuple`{n}<{parameters}>)"] = f"{value}.{op}({other})"
    return result


def calendar_properties():
    # Only fixed instants, explicit offsets and the Gregorian constructors.
    # Avoid local zone lookups, current time, floating point and formatting.
    date = "Year Month Day DayOfWeek DayOfYear"
    time = "Hour Minute Second Millisecond Microsecond Nanosecond"
    ticks = "(x == 0 ? 123456789012L : 234567890123L)"
    instant = "(x == 0 ? 637134336001234567L : 637502999998765432L)"
    controls = {
        "DateOnly": ("new global::System.DateOnly(2020 + x, 1 + x, 5 + x)", date + " DayNumber"),
        "DateTime": (f"new global::System.DateTime({instant})", date + " " + time),
        "DateTimeOffset": (f"new global::System.DateTimeOffset({instant}, new global::System.TimeSpan(x * 36000000000L))",
                           date + " " + time + " TotalOffsetMinutes"),
        "TimeOnly": (f"new global::System.TimeOnly({ticks})", time),
        "TimeSpan": (f"new global::System.TimeSpan({ticks} * 10 + x)",
                     "Days Hours Minutes Seconds Milliseconds Microseconds Nanoseconds"),
        "Version": ("new global::System.Version(1 + x, 2 + x, 3 + x, 0x70003 + 0x10001 * x)",
                    "Major Minor Build Revision MajorRevision MinorRevision"),
    }
    result = {}
    for owner, (value, names) in controls.items():
        cases = result[owner] = {name + "()": f"{value}.{name}" for name in names.split()}
        initial = re.sub(r"\bx\b", "0", value)
        for op in ("CompareTo", "Equals"):
            cases[f"{op}({owner})"] = f"{value}.{op}({initial})"
    result["DateOnly"].update({
        ".ctor(Int32,Int32,Int32)": "new global::System.DateOnly(2020 + x, 2, 28).Year",
        "FromDayNumber(Int32)": "global::System.DateOnly.FromDayNumber(30 + x).Day",
        "AddDays(Int32)": "new global::System.DateOnly(2020, 2, 28).AddDays(1 + x).Day",
        "AddMonths(Int32)": "new global::System.DateOnly(2020, 1, 31).AddMonths(1 + x).Day",
        "AddYears(Int32)": "new global::System.DateOnly(2020, 2, 29).AddYears(x).Day",
    })
    result["DateTime"].update({
        "DaysInMonth(Int32,Int32)": "global::System.DateTime.DaysInMonth(2020 + x, 2)",
        "IsLeapYear(Int32)": "global::System.DateTime.IsLeapYear(2020 + x)",
    })
    result["TimeSpan"].update({
        "FromTicks(Int64)": "global::System.TimeSpan.FromTicks(x + 1L).Nanoseconds",
        "Negate()": "new global::System.TimeSpan(x, 2, 3).Negate().Hours",
        "Duration()": "new global::System.TimeSpan(-x, 0, 0).Duration().Hours",
    })
    return result


CASES = {
    "String": strings(),
    "Array": arrays(),
    "Buffer": {
        "ByteLength(Array)": "global::System.Buffer.ByteLength(new int[x + 1])",
        "GetByte(Array,Int32)": "global::System.Buffer.GetByte(new byte[] { 127, 255 }, x)",
    },
    "Text.StringBuilder": {
        ".ctor(String)": f"new global::System.Text.StringBuilder({TEXT}).Length",
        ".ctor(Int32)": "new global::System.Text.StringBuilder(x + 3).Capacity",
        ".ctor(Int32,Int32)": "new global::System.Text.StringBuilder(2, x + 5).MaxCapacity",
        "Capacity()": "new global::System.Text.StringBuilder(x + 3).Capacity",
        "Chars(Int32)": f"new global::System.Text.StringBuilder({TEXT})[x]",
        "Length()": f"new global::System.Text.StringBuilder({TEXT}).Length",
        "MaxCapacity()": "new global::System.Text.StringBuilder(2, x + 5).MaxCapacity",
    },
    "ArraySegment`1": {
        ".ctor(!0[])": f"new global::System.ArraySegment<int>({NUMBERS})[x]",
        ".ctor(!0[],Int32,Int32)": f"{PART}.Count",
        "Array()": f"{PART}.Array[x]",
        "Count()": f"{PART}.Count",
        "Offset()": f"{PART}.Offset",
        "Item(Int32)": f"{PART}[x]",
        "Slice(Int32)": f"{PART}.Slice(1).Count",
        "Slice(Int32,Int32)": f"{PART}.Slice(x, 2)[0]",
        "ToArray()": f"{PART}.ToArray()[0]",
    },
    "Index": {
        ".ctor(Int32,Boolean)": f"{INDEX}.GetOffset(5)",
        "IsFromEnd()": f"{INDEX}.IsFromEnd",
        "Value()": f"{INDEX}.Value",
        "FromEnd(Int32)": "global::System.Index.FromEnd(x).GetOffset(4)",
        "FromStart(Int32)": "global::System.Index.FromStart(x).Value",
        "GetOffset(Int32)": f"{INDEX}.GetOffset(5)",
        "Equals(Index)": f"{INDEX}.Equals(new global::System.Index(1))",
    },
    "Range": {
        ".ctor(Index,Index)": f"{RANGE}.Start.Value",
        "Start()": f"{RANGE}.Start.Value",
        "End()": "new global::System.Range(0, x).End.Value",
        "StartAt(Index)": "global::System.Range.StartAt(x).Start.Value",
        "EndAt(Index)": "global::System.Range.EndAt(x).End.Value",
        "All()": "global::System.Range.All.GetOffsetAndLength(4 + x).Item2",
        "GetOffsetAndLength(Int32)": f"{RANGE}.GetOffsetAndLength(5).Item2",
        "Equals(Range)": f"{RANGE}.Equals(new global::System.Range(0, ^1))",
    },
    "Nullable`1": {
        ".ctor(!0)": "new int?(x).GetValueOrDefault()",
        "Value()": "new int?(x).Value",
        "HasValue()": f"{MAYBE}.HasValue",
        "GetValueOrDefault()": f"{MAYBE}.GetValueOrDefault()",
        "GetValueOrDefault(!0)": f"{MAYBE}.GetValueOrDefault(7)",
    },
    "Nullable": {
        "Compare(Nullable`1<!!0>,Nullable`1<!!0>)": f"global::System.Nullable.Compare<int>({MAYBE}, 1)",
        "Equals(Nullable`1<!!0>,Nullable`1<!!0>)": f"global::System.Nullable.Equals<int>({MAYBE}, 1)",
    },
    "Collections.Generic.KeyValuePair": {
        "Create(!!0,!!1)": "global::System.Collections.Generic.KeyValuePair.Create(x, 3 + x).Value",
    },
    "Collections.Generic.KeyValuePair`2": {
        ".ctor(!0,!1)": "new global::System.Collections.Generic.KeyValuePair<int, int>(x, 3 + x).Key",
        "Key()": "new global::System.Collections.Generic.KeyValuePair<int, int>(x, 3 + x).Key",
        "Value()": "new global::System.Collections.Generic.KeyValuePair<int, int>(x, 3 + x).Value",
    },
    **tuples(),
    **calendar_properties(),
}


def select(row):
    """Return a closed int expression and distinct safe operands, or no case."""
    if (row["scope"] != "public" or row["kind"] not in ("constructor", "property", "method")
            or row["assembly_identity"] != IDENTITY or not row["type"].startswith("System.")):
        return None
    owner = row["type"][7:]
    if owner not in CASES:
        return None
    params, result = row["signature"].split("->", 1)
    params = re.sub(r"(?:class|valuetype) \[System\.Runtime\]System\.", "", params[params.index("("):])
    expression = CASES[owner].get(row["name"] + params)
    if expression is None:
        return None
    if result == "Boolean":
        expression = f"({expression} ? 1 : 0)"
    return f"unchecked((int)({expression}))", [0, 1]
