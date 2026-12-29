"""Check Priority.dll on Windows and Node, preserving raw platform differences."""

import argparse
import csv
import importlib.util
import json
from pathlib import Path
import shutil
import struct
import subprocess

from check_pair import check, require
from priority_framework import framework_files, prepare_framework, verify_framework
from priority_timers import (local_events, local_methods, report_counts, site_rows, timer_events,
                             timer_methods, web_flags, web_stdout)
from wasm import COMPAT, Toolchain, digest, run

# Reentrant interpreter frames exceed the Emscripten default 64 KiB stack.
# Keep the same checked native stack on both Web clients.
PRIORITY_STACK = ("-sSTACK_SIZE=1048576", "-sSTACK_OVERFLOW_CHECK=2")
SOURCE = COMPAT / "priority"
PLATFORM = "StringCases::PlatformLines"
BUILDER = "BuilderCases::AppendParts"
WIDTH_GROUPS = (
    {"NativeIntegerCases::SignedBigMul", "NativeIntegerCases::UnsignedBigMul"},
    {"BinaryCases::IntPtrRoundTrip", "BinaryCases::UIntPtrRoundTrip", "BinaryCases::ReverseNative"},
)
X86_HOST = "2f8d3c9d82b4a987d3ea0e1449d4069064cffbfaff164708ece86c3b7e1d99ec"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
WINDOWS_OPTIONS = "ProcessStart25Cases::WindowsOptions"
CLOCK = "DomainValueCases::ProcessClock"


def prepare(source, folder):
    spec = importlib.util.spec_from_file_location("priority_reference", source / "verify.py")
    driver = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(driver)
    folder.mkdir()
    return driver.prepare(folder)


def references(out, priority):
    original, adjusted = out / "original", out / "lf"
    count = prepare(SOURCE, original)
    for name in ("Priority.dll", "cases.tsv"):
        if priority:
            require(digest(original / name) == digest(priority / name), "prior " + name)
        shutil.copyfile(original / name, out / name)

    # Compile a second, isolated Microsoft reference. Neither NovaCLR client
    # receives its assembly. Both always load the original Priority.dll.
    copy = out / "lf-source"
    prepare_lf_source(copy)
    require(prepare(copy, adjusted) == count, "LF method count")
    shutil.copyfile(adjusted / "cases.tsv", out / "lf.tsv")
    return count


def prepare_lf_source(copy):
    (copy / "oracle").mkdir(parents=True)
    for file in [*SOURCE.glob("*.cs"), SOURCE / "Priority.csproj", SOURCE / "verify.py",
                 SOURCE / "oracle/Oracle.csproj", SOURCE / "oracle/Program.cs"]:
        shutil.copyfile(file, copy / file.relative_to(SOURCE))
    strings = copy / "Strings.cs"
    raw = strings.read_bytes()
    target = b"Lines(x).ReplaceLineEndings()"
    require(raw.count(target) == 1, "reference expression")
    strings.write_bytes(raw.replace(target, b'Lines(x).ReplaceLineEndings("\\n")'))
    builder = copy / "Builders.cs"
    if builder.exists():
        raw = builder.read_bytes()
        target = b".AppendLine(Input(x)).AppendLine()"
        require(raw.count(target) == 1, "builder reference expression")
        explicit = b".Append(Input(x)).Append('\\n').Append('\\n')"
        builder.write_bytes(raw.replace(target, explicit))
    exceptions = copy / "SpecialExceptions.cs"
    if exceptions.exists():
        # These fixture messages contain no user-supplied CRLF. Only the
        # framework's object name / actual value separator is platform-specific.
        raw = exceptions.read_bytes()
        for owner, sites in ((b"error", 6), (b"first", 1), (b"second", 1)):
            expression = owner + b".Message"
            target = b"Hash(" + expression + b")"
            require(raw.count(target) == sites, "exception message reference sites")
            raw = raw.replace(target, b"Hash(" + expression + b'.Replace("\\r\\n", "\\n"))')
        exceptions.write_bytes(raw)
    additional = copy / "ExceptionMore.cs"
    if additional.exists():
        raw = additional.read_bytes()
        for expression, sites in ((b"error.StackTrace", 2), (b"next.StackTrace", 1),
                                  (b"second.Message", 1)):
            target = b"Hash(" + expression + b")"
            require(raw.count(target) == sites, "exception stack or message reference expression")
            raw = raw.replace(target, b"Hash(" + expression + b'.Replace("\\r\\n", "\\n"))')
        additional.write_bytes(raw)
    deep = copy / "ExceptionDeep.cs"
    if deep.exists():
        raw = deep.read_bytes()
        for owner in (b"outer", b"image", b"aggregate", b"caught"):
            expression = owner + b".ToString()"
            target = b"Hash(" + expression + b")"
            require(raw.count(target) == 1, "formatted exception reference expression")
            raw = raw.replace(target, b"Hash(" + expression + b'.Replace("\\r\\n", "\\n"))')
        deep.write_bytes(raw)
    detail = copy / "Exceptions21.cs"
    if detail.exists():
        # Normalize only Line's two formatted exception strings in the reference.
        raw = detail.read_bytes()
        pair = b"Hash(error.ToString()) ^ Hash(simple.ToString())"
        explicit = (b'Hash(error.ToString().Replace("\\r\\n", "\\n")) ^ '
                    b'Hash(simple.ToString().Replace("\\r\\n", "\\n"))')
        require(raw.count(pair) == 1, "formatted Line reference expression")
        detail.write_bytes(raw.replace(pair, explicit))
    interpolation = copy / "Interpolation.cs"
    if interpolation.exists():
        raw = interpolation.read_bytes()
        for argument in (b'$"({x})"', b'null, $"={x:B}"'):
            target = b"b.AppendLine(" + argument + b");"
            require(raw.count(target) == 1, "interpolated newline reference expression")
            raw = raw.replace(target, b"b.Append(" + argument + b").Append('\\n');")
        interpolation.write_bytes(raw)
    culture = copy / "Exception25.cs"
    if culture.exists():
        # CultureNotFoundException appends an invalid identifier on a new
        # line. These fixed messages contain no user-supplied line endings.
        raw = culture.read_bytes()
        for method, owners in ((b"CultureId", (b"e",)), (b"CultureName", (b"e",)),
                               (b"CultureInner", (b"a", b"b"))):
            signature = b"public static int " + method + b"(int x)"
            require(raw.count(signature) == 1, "culture reference method")
            start = raw.index(signature)
            end = raw.index(b"public static int ", start + len(signature))
            body = raw[start:end]
            for owner in owners:
                expression = owner + b".Message"
                target = b"Hash(" + expression + b")"
                require(body.count(target) == 1, "culture reference message")
                body = body.replace(target, b"Hash(" + expression + b'.Replace("\\r\\n", "\\n"))')
            raw = raw[:start] + body + raw[end:]
        culture.write_bytes(raw)
    reflection = copy / "Exception28.cs"
    if reflection.exists():
        # ReflectionTypeLoadException appends the non-null loader errors
        # using Environment.NewLine. No fixture message contains a CRLF.
        raw = reflection.read_bytes()
        for method, sites in ((b"ReflectionChildren", ((b"error.Message", 2), (b"error.ToString()", 1))),
                              (b"ReflectionCatch", ((b"e.Message", 1),))):
            signature = b"public static int " + method + b"(int x)"
            require(raw.count(signature) == 1, "loader reference method")
            start = raw.index(signature)
            end = raw.index(b"public static int ", start + len(signature))
            body = raw[start:end]
            for expression, count in sites:
                target = b"Hash(" + expression + b")"
                require(body.count(target) == count, "loader reference expression")
                body = body.replace(target, b"Hash(" + expression + b'.Replace("\\r\\n", "\\n"))')
            raw = raw[:start] + body + raw[end:]
        reflection.write_bytes(raw)

    # These two fixtures contain no input line breaks. Only formatting
    # inserts line separators, so normalize only the serialized text here.
    for file, target, expression in (
            ("JsonNodes32.cs", b'Hash(o.ToString(), Hash(o["a"].ToString(), x))', b"o.ToString()"),
            ("XmlWrite32.cs", b"return x ^ Digest(s.ToString());", b"s.ToString()")):
        path = copy / file
        if path.exists():
            raw = path.read_bytes()
            require(raw.count(target) == 1 and target.count(expression) == 1, file + " formatting reference")
            explicit = target.replace(expression, expression + b'.Replace("\\r\\n", "\\n")')
            path.write_bytes(raw.replace(target, explicit))
    document = copy / "XmlDom32.cs"
    if document.exists():
        raw = document.read_bytes()
        target = b"return h ^ x ^ Hash(doc.InnerText) ^ Hash(n.OuterXml);"
        require(raw.count(target) == 1, "editable navigator reference")
        explicit = target.replace(b"n.OuterXml", b'n.OuterXml.Replace("\\r\\n", "\\n")')
        document.write_bytes(raw.replace(target, explicit))
    navigation = copy / "XmlNavigation32.cs"
    if navigation.exists():
        # Only the root's formatted fragments can contain separators here.
        raw = navigation.read_bytes()
        target = b"int h = Hash(n.InnerXml) ^ Hash(n.OuterXml);"
        require(raw.count(target) == 1, "navigator formatting reference")
        explicit = target.replace(b"Xml)", b'Xml.Replace("\\r\\n", "\\n"))')
        navigation.write_bytes(raw.replace(target, explicit))


def reference_x86(out, count, host):
    # Execute the SAME Microsoft reference assemblies and fixtures on x86.
    # Keep the Windows and explicit LF cases distinct under both bit widths.
    require(digest(host) == X86_HOST, "expected Microsoft .NET 10.0.14 win-x86 host")
    for source, table in (("original", "x86"), ("lf", "x86-lf")):
        work = out / table
        work.mkdir()
        binary = out / source / "bin/Oracle/release"
        fixture = binary / "Priority.dll"
        previous = digest(out / source / "Priority.dll")
        require(previous == digest(fixture), "x86 fixture")
        lines = run(work, None, host, "--fx-version", "10.0.14", binary / "Oracle.dll")
        require(lines.decode().split() == ["10.0.14", str(count)] and digest(fixture) == previous,
                "x86 reference")
        shutil.copyfile(work / "cases.tsv", out / (table + ".tsv"))


def exception_newlines():
    # Determine which inputs expose a separator from the fixture's constructor
    # arguments and throw conditions, independently of either client.
    predicates = {
        "ActualValue": lambda x: True,
        "EmptyActual": lambda x: x >= 0,
        "Disposed": lambda x: x not in (0, 1),
        "DisposedObject": lambda x: x > 0,
        "DisposedType": lambda x: x != 0,
        "NullParameterName": lambda x: x < 0,
        "ThrowNegative": lambda x: x < 0,
        "ThrowNegativeOrZero": lambda x: x <= 0,
        "ThrowZero": lambda x: x == 0,
        "ThrowEqual": lambda x: x == 0,
        "ThrowNotEqual": lambda x: x != 0,
        "ThrowGreaterThan": lambda x: x > 0,
        "ThrowGreaterThanOrEqual": lambda x: x >= 0,
        "ThrowLessThan": lambda x: x < 0,
        "ThrowLessThanOrEqual": lambda x: x <= 0,
    }
    return {"SpecialExceptionCases::" + key: {x for x in INPUTS if predicate(x)}
            for key, predicate in predicates.items()}


def check_copies(out, x86):
    require(digest(out / "Priority.dll") == digest(out / "original/Priority.dll"), "original DLL")
    for table in ("original", "lf", "x86", "x86-lf") if x86 else ("original", "lf"):
        client = "cases.tsv" if table == "original" else table + ".tsv"
        require(digest(out / client) == digest(out / table / "cases.tsv"), "reference copy " + client)


def line_hash(x, separator):
    """Rebuild Line from the two fixed messages and the invariant Int64 line number."""
    def fold(text):
        value = 17
        for char in text:
            value = (value * 31 + ord(char)) & 0xffffffff
        return value

    message = "Microsoft.VisualBasic.FileIO.MalformedLineException: line"
    tail = " Line Number:" + str(x << 32)
    # Only the inherited Exception.ToString inserts separators around the cause.
    nested = separator.join((message, " ---> System.Exception: cause",
                             "   --- End of inner exception stack trace ---"))
    result = fold(nested + tail) ^ fold(message + tail)
    return (result + 2**31) % 2**32 - 2**31


def signed_native(x, bits):
    """Fold Wide25Cases.SignedNative independently for a native pointer width."""
    # The input is sign-extended to the native width before conversion to
    # nuint. Negative inputs overflow both checked casts in the fixture.
    unsigned = x % (1 << bits)
    as_signed = 5 * unsigned if unsigned < (1 << (bits - 1)) else 7
    as_unsigned = 11 * x if x >= 0 else 13
    folded = x + unsigned + 3 * x + as_signed + as_unsigned + (unsigned >> 32)
    return (folded + 2**31) % 2**32 - 2**31


def nfloat_hash(x, bits):
    """Rebuild the NFloat26 hash fixture using the target IEEE representation."""
    if x == 0:
        # All NaN payloads hash to the exponent mask.
        return 0x7ff00000 if bits == 64 else 0x7f800000
    if x == 1:
        return 0  # Negative zero hashes to the same value as positive zero.
    value = abs(x) % 13
    if x < 0:
        value = -value
    raw = struct.pack("<d" if bits == 64 else "<f", value)
    words = struct.unpack("<ii" if bits == 64 else "<i", raw)
    return words[0] ^ words[1] if bits == 64 else words[0]


def native_format_score(x, bits):
    # .NET NFloat stores IEEE-754 binary32 on wasm32 and binary64 on x64.
    # The fixture folds invariant "e3" and "N0", with a three-digit exponent.
    value = struct.unpack("<f", struct.pack("<f", x))[0] if bits == 32 else float(x)
    mantissa, exponent = format(value, ".3e").split("e")

    def digits(text):
        h = len(text)
        for c in text:
            h = (h * 37 + ord(c)) & 0xffffffff
        return h

    result = digits(f"{mantissa}e{int(exponent):+04d}") ^ digits(format(value, ",.0f"))
    return result if result < 2**31 else result - 2**32


def formatted_output(x, separator, kind):
    def checksum(text, value=19):
        for char in text:
            value = (value * 31 + ord(char)) & 0xffffffff
        return value

    if kind == "document":
        # XmlDocument writes compact markup before deletion. The navigator
        # subsequently serializes the edited tree with two-space indents.
        children = ("<start>D</start>", "<head>A</head>", "<a>x&amp;y</a>",
                    "<tail>B</tail>", "<end>C</end>")
        opening = '<r id="abc">'
        before = opening + "".join(children[:-1]) + "<b />" + children[-1] + "</r>"
        after = separator.join([opening, *("  " + line for line in children), "</r>"])
        value = x ^ checksum(before, 23) ^ checksum("DAx&yBC", 23) ^ checksum(after, 23)
        return (value + 2**31) % 2**32 - 2**31
    if kind == "navigation":
        # The child is serialized with its inherited namespace only when
        # detached from the root. InnerXml writes its children as siblings.
        fragment = '<q:v q:k="a&amp;b" xmlns:q="urn:q">1&lt;2</q:v>'
        child = checksum(fragment)
        inner = checksum(separator.join((fragment, '<next />')))
        outer = checksum(separator.join(('<r xmlns:q="urn:q">', '  <q:v q:k="a&amp;b">1&lt;2</q:v>',
                                         '  <next />', '</r>')))
        value = ((inner ^ outer) * 17 + child) ^ child ^ checksum("a&b") ^ checksum('q:k="a&b"') ^ x
        return (value + 2**31) % 2**32 - 2**31
    require(kind in ("legacy", "json"), "formatting type")
    xml = kind == "legacy"
    # Reconstruct the two indented documents independently, including the
    # default JSON escape policy and the legacy writer's single quote.
    if xml:
        rows = ("<legacy id='x&apos;y'>", "   <name>example</name>", "</legacy>")
        seed = 43
    else:
        rows = ("{", '  "a": "x",', '  "b": [', "    1,", "    {",
                r'      "s": "\u003C\u03C0\u003E"', "    }", "  ]", "}")
        seed = x * 31 + ord("x")
    for char in separator.join(rows):
        seed = (seed * 31 + ord(char)) & 0xffffffff
    value = seed ^ x if xml else seed
    return (value + 2**31) % 2**32 - 2**31


def native_vector_shift(x, bits, signed):
    """Fold the lane-zero shifts using the concrete CLI element widths."""
    shift = (x & 3) + 1
    result = 0
    for width in (8, 16, 32, 64, bits):
        modulus = 1 << width
        unsigned = x % modulus
        high = modulus >> 1

        def lane(value):
            return (value + high) % modulus - high if signed else value % modulus

        terms = [lane(unsigned << shift), unsigned >> shift]
        if signed:
            terms.append(lane(unsigned) >> shift)
        for term in terms:
            result = (result * 31 + term) % (1 << 32)
    return result if result < 2**31 else result - 2**32


def native_generic_size(x, bits):
    # Pack=2 places the int at offset 2, then a short at offset 6.
    # The explicit overlap occupies 16 bytes. Both references use one pointer.
    packed = 2 + 4 + 2
    size = 3 * packed + 7 * 16 + (11 + 1) * (bits // 8)
    return (x + size + 2**31) % 2**32 - 2**31


def native_lengths(x, bits):
    # Managed char occupies two bytes and bool one, independent of interop layout.
    size = 4 + 4 * 2 + 17 * 2 + 8 + 8 + 1 + bits // 8
    return (x + size + 2**31) % 2**32 - 2**31


def native_field_mix(x, bits):
    # NativeFields stores a shifted Int64 in an nint field. Reloading it as
    # an Int64 sign-extends from pointer width before the arithmetic shift.
    high = 1 << (bits - 1)
    signed = ((x << 17) + high) % (1 << bits) - high
    mixed = 31 * (signed >> 17) + x
    return (mixed + 2**31) % 2**32 - 2**31


def native_alias_mix(x, bits):
    # VARDESC.DESCUNION overlays Int32 at offset zero of an IntPtr. The
    # high word survives only on x64. A 32-bit load sign-extends instead.
    low = ~x
    high = 5 if bits == 64 else low >> 31
    return (31 * high + low + 2**31) % 2**32 - 2**31


def checked_c_long_mix(x, bits):
    # Both Windows references have 32-bit C long. The original nint/nuint
    # conversions truncate first on x86, before checked construction.
    modulus = 1 << bits
    first = (x * 3 + modulus // 2) % modulus - modulus // 2
    second = ((x % 2**32) * 5) % modulus
    if not -(2**31) <= first < 2**31:
        first = 31
    if second >= 2**32:
        second = 61
    return (first + second + 2**31) % 2**32 - 2**31


def expected(out, count, x86=False):
    def read(name):
        rows = {}
        for line in (out / name).read_text(encoding="utf-8").splitlines():
            owner, method, *cells = line.split("\t")
            entry = owner + "::" + method
            require(entry not in rows and len(cells) == len(INPUTS), "case " + entry)
            rows[entry] = list(map(int, cells))
        require(len(rows) == count and PLATFORM in rows, "entry set")
        return rows

    win, lf = read("cases.tsv"), read("lf.tsv")
    exception_inputs = exception_newlines()
    special = dict(exception_inputs)
    special["ExceptionMoreCases::Remote"] = {x for x in INPUTS if x != 0}
    # BadImageFormatException only adds a line for a nonempty filename.
    special["ExceptionDeepCases::Image"] = {x for x in INPUTS if x < 0}
    # TryRead uses a one-byte source on negative inputs, too short on both
    # architectures. The full read succeeds only for the other three inputs.
    for name in ("TryIntPtr", "TryUIntPtr"):
        special["BinaryMoreCases::" + name] = {x for x in INPUTS if x >= 0}

    def deltas(left, right, entries):
        require(list(left) == list(right), "method order")
        require({k for k in left if left[k] != right[k]} == entries, "unexpected reference difference")
        errors = []
        for entry in left:
            if entry not in entries:
                continue
            for value, a, b in zip(INPUTS, left[entry], right[entry]):
                require((a != b) == (value in special.get(entry, INPUTS)), "wrong platform input " + entry)
                if a != b:
                    errors.append(f"{entry} input={value} expected={a} actual={b} status=0")
        return errors

    width = set().union(*WIDTH_GROUPS)
    if any(k.startswith("BinaryMoreCases::") for k in win):
        width.update("BinaryMoreCases::" + name for name in
                     ("TryIntPtr", "TryUIntPtr", "ReverseIntPtr", "ReverseUIntPtr"))
    helpers = any(k.startswith("RuntimeHelperCases::") for k in win)
    if helpers:
        width.update(("RuntimeHelperCases::Size", "RuntimeHelperCases::StackAndLayout"))
    unsigned_division = "Math21Cases::DivNuint"
    if any(k.startswith("Math21Cases::") for k in win):
        width.add(unsigned_division)
        special[unsigned_division] = {x for x in INPUTS if x < 0}
    wide_native = "Wide25Cases::SignedNative"
    if any(k.startswith("Wide25Cases::") for k in win):
        width.add(wide_native)
        special[wide_native] = {x for x in INPUTS if x < 0}
    native_hash = "NFloat26Cases::Hash"
    if any(k.startswith("NFloat26Cases::") for k in win):
        width.add(native_hash)
        special[native_hash] = {x for x in INPUTS if x != 1}
    native_format = "Math31Cases::Native"
    if any(k.startswith("Math31Cases::") for k in win):
        width.add(native_format)
        special[native_format] = {x for x in INPUTS
                                  if native_format_score(x, 32) != native_format_score(x, 64)}
    projections = {}
    if any(k.startswith("Vector32Cases::") for k in win):
        projections["Vector32Cases::ShiftSigned"] = lambda x, bits: native_vector_shift(x, bits, True)
        projections["Vector32Cases::ShiftUnsigned"] = lambda x, bits: native_vector_shift(x, bits, False)
    if any(k.startswith("Native32Cases::") for k in win):
        projections["Native32Cases::GenericSize"] = native_generic_size
        projections["Native32Cases::Lengths"] = native_lengths
    if any(k.startswith("Layouts32Cases::") for k in win):
        projections["Layouts32Cases::NativeFields"] = native_field_mix
    if any(k.startswith("ComInfo32Cases::") for k in win):
        projections["ComInfo32Cases::AliasedStorage"] = native_alias_mix
        projections["ComInfo32Cases::CheckedConversion"] = checked_c_long_mix
    for entry, project in projections.items():
        width.add(entry)
        special[entry] = {x for x in INPUTS if project(x, 32) != project(x, 64)}
    newlines = {PLATFORM, BUILDER}.intersection(win)
    formatted = {}
    if any(k.startswith("JsonNodes32Cases::") for k in win):
        formatted["JsonNodes32Cases::Formatting"] = "json"
    if any(k.startswith("XmlWrite32Cases::") for k in win):
        formatted["XmlWrite32Cases::Legacy"] = "legacy"
    if any(k.startswith("XmlNavigation32Cases::") for k in win):
        formatted["XmlNavigation32Cases::Serialize"] = "navigation"
    if any(k.startswith("XmlDom32Cases::") for k in win):
        formatted["XmlDom32Cases::Writable"] = "document"
    newlines.update(formatted)
    if any(k.startswith("Exception28Cases::") for k in win):
        # Each path has at least one loader error, even after the array edit.
        newlines.update(("Exception28Cases::ReflectionChildren", "Exception28Cases::ReflectionCatch"))
    if any(k.startswith("Exception25Cases::") for k in win):
        newlines.update("Exception25Cases::" + name for name in
                        ("CultureId", "CultureName", "CultureInner"))
        # A null invalid culture name suppresses the extra message line,
        # whereas the empty string and every numeric ID produce a line.
        special["Exception25Cases::CultureName"] = {x for x in INPUTS if x != 0}
    if any(k.startswith("SpecialExceptionCases::") for k in win):
        newlines.update(exception_inputs)
    if any(k.startswith("ExceptionMoreCases::") for k in win):
        newlines.update("ExceptionMoreCases::" + name for name in
                        ("Remote", "Unmatched", "RethrowFrames", "DispatchFrames"))
    if any(k.startswith("InterpolationCases::") for k in win):
        newlines.add("InterpolationCases::Builder")
    if any(k.startswith("ExceptionDeepCases::") for k in win):
        newlines.update("ExceptionDeepCases::" + name for name in
                        ("Format", "Image", "Aggregate", "Target"))
    if any(k.startswith("ExceptionDetailCases::") for k in win):
        line = "ExceptionDetailCases::Line"
        newlines.add(line)
        for table, separator in ((win, "\r\n"), (lf, "\n")):
            require(table.get(line) == [line_hash(x, separator) for x in INPUTS],
                    "inner exception and line number reference")
    if width.intersection(win) or BUILDER in win:
        require(x86 and width.issubset(win) and BUILDER in win,
                "new fixtures require --dotnet-x86 and complete width and newline groups")
    else:
        # The original SDK8b fixture predates the width-sensitive probes.
        width.clear()
    lf_errors = deltas(win, lf, newlines)
    errors = lf_errors
    if x86:
        narrow, target = read("x86.tsv"), read("x86-lf.tsv")
        for entry, kind in formatted.items():
            for table, separator in ((win, "\r\n"), (lf, "\n"), (narrow, "\r\n"), (target, "\n")):
                require(table.get(entry) == [formatted_output(x, separator, kind) for x in INPUTS],
                        "indented formatting reference for " + entry)
        for entry, project in projections.items():
            for table, bits in ((win, 64), (lf, 64), (narrow, 32), (target, 32)):
                require(table.get(entry) == [project(x, bits) for x in INPUTS],
                        "native-width reference for " + entry)
        if native_format in width:
            for table, bits in ((win, 64), (lf, 64), (narrow, 32), (target, 32)):
                require(table.get(native_format) == [native_format_score(x, bits) for x in INPUTS],
                        "NFloat decimal formatting for pointer width")
        if native_hash in width:
            for table, bits in ((win, 64), (lf, 64), (narrow, 32), (target, 32)):
                require(table.get(native_hash) == [nfloat_hash(x, bits) for x in INPUTS],
                        "NFloat hash for pointer width")
        if any(k.startswith("ProcessStart25Cases::") for k in win):
            # The Windows fixture starts with the default values and sets
            # "example", an empty string and three flags from low input bits.
            values = [(x + 7 + sum(weight for bit, weight in ((1, 11), (2, 13), (4, 17))
                                   if x & bit) + 2**31) % 2**32 - 2**31 for x in INPUTS]
            for table in (win, lf, narrow, target):
                require(table.get(WINDOWS_OPTIONS) == values, "Windows-only options reference")
        if wide_native in width:
            for table, bits in ((win, 64), (lf, 64), (narrow, 32), (target, 32)):
                require(table.get(wide_native) == [signed_native(x, bits) for x in INPUTS],
                        "Int128 checked native conversions for pointer width")
        if unsigned_division in width:
            # The signed input is sign-extended before conversion to nuint.
            # The fixture folds the quotient and remainder into an unchecked i32.
            def div_rem(value, bits):
                quotient, remainder = divmod(value % (1 << bits), 7)
                return (31 * quotient + remainder + 2**31) % 2**32 - 2**31

            for table, bits in ((win, 64), (lf, 64), (narrow, 32), (target, 32)):
                require(table.get(unsigned_division) == [div_rem(x, bits) for x in INPUTS],
                        "native unsigned DivRem for pointer width")
        if helpers:
            # HelperPayload is a class reference. The string data starts
            # after a method-table pointer and the int32 length field.
            for table, pointer in ((win, 8), (lf, 8), (narrow, 4), (target, 4)):
                require(table.get("RuntimeHelperCases::Size") == [x ^ 4 ^ (pointer << 8) for x in INPUTS],
                        "reference size for pointer width")
                require(table.get("RuntimeHelperCases::StackAndLayout") == [x ^ (pointer + 4) for x in INPUTS],
                        "string data offset for pointer width")
        require(deltas(win, narrow, width) == deltas(lf, target, width), "width effect changed under LF")
        require(deltas(narrow, target, newlines) == lf_errors, "newline effect changed on x86")
        errors = deltas(win, target, width | newlines)
    total = f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0"
    return [f"PASS {entry} {len(INPUTS)}" for entry in win] + [total], errors, lf_errors


def platform_diagnostics(pair, lines, errors, browser=False, observed=()):
    """Predict all stderr lines in call order, including sticky ABI diagnostics."""
    order = {line.split()[1]: index for index, line in enumerate(lines[:-1])}
    boundaries = {}
    if browser:
        boundaries[CLOCK] = "process CPU time unavailable"
    if WINDOWS_OPTIONS in order:
        boundaries[WINDOWS_OPTIONS] = "unbound external method"
    zones = local_methods(order)
    timers = timer_methods(order)
    if not (boundaries or zones or timers):
        return list(errors)
    sites = site_rows(set(boundaries) | timers) if boundaries or timers else []
    with (pair / "cases.tsv").open(encoding="utf-8") as stream:
        values = {"::".join(row[:2]): row[2:] for row in csv.reader(stream, delimiter="\t")}
    require(not any(item.split()[0] in boundaries for item in errors), "overlapping platform error")
    require(not any(item.split()[0] in zones | timers for item in errors), "overlapping web projection")
    events = [(item, None) for item in errors]
    events.extend(local_events(zones, values, INPUTS))
    events.extend(timer_events(timers, values, INPUTS, sites, observed))
    for method, cause in boundaries.items():
        matches = [row for row in sites if row[:3] == [method, "IL_0007", "6F"]]
        require(len(matches) == 1 and matches[0][4] == method, method + " call site")
        require(method in order and len(values.get(method, [])) == len(INPUTS), method + " inputs")
        location = f"  invoke: 0x{matches[0][5]} IL_0007: {cause} [Priority.dll!{method.replace('::', '.')}]"
        for x, value in zip(INPUTS, values[method]):
            events.append((f"{method} input={x} expected={value} actual=-2147483648 status=5", location))
    result = []
    previous = None
    for item, location in sorted(events, key=lambda e: order[e[0].split()[0]]):
        result.append(item)
        # The client also queries the last failure after a status-0 value
        # mismatch. A later unsupported call replaces that saved diagnostic.
        if location:
            previous = location
        if previous:
            result.append(previous)
    return result


def build_clients(tools, install, wasm, out, inputs, embedded=()):
    """Build the Windows and Node C11 clients against the specified installation."""
    shutil.copyfile(SOURCE / "consumer.c", out / "client.c")
    hashes = {f: digest(out / f) for f in (*inputs, "client.c")}
    run(out, tools.env, "cl", "/nologo", "/TC", "/std:c11", "/MD", "/W4", "/WX", "/utf-8",
        "/I" + str(install / "include"), "client.c", "/Feclient.exe", "/link", "/machine:x64",
        install / "lib/novaclr.lib")
    run(out, tools.env, *tools.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O1",
        *web_flags(out), "-I", wasm / "include", "-c", "client.c", "-o", "client.o")
    embed = []
    for name in (*inputs, *embedded):
        embed.extend(["--embed-file", name + "@/" + name])
    run(out, tools.env, *tools.cxx, "-O1", "-fexceptions", "-sENVIRONMENT=node", *PRIORITY_STACK,
        "-sALLOW_MEMORY_GROWTH", "client.o", wasm / "lib/libnovaclr.a", *embed, "-o", "client.js")
    return hashes


def replay_pair(tools, install, wasm, out, inputs, lines, errors, target, lf_errors=None, framework=None):
    """Run both hosts, also requiring the precise diagnostics for the foreign reference."""
    narrow = verify_framework(out, framework) if framework else ()
    wide = framework_files("win-x64") if narrow else ()
    hashes = build_clients(tools, install, wasm, out, inputs, narrow)

    def replay(name, command, cases, stdout, stderr, code):
        dependencies = wide if name == "windows" else narrow
        load = [arg for path in dependencies for arg in ("--load", path)]
        result = subprocess.run([*command, *load, inputs[0], cases], cwd=out, env=tools.env,
                                capture_output=True, timeout=600)
        for ext, data in ((".txt", result.stdout), (".err", result.stderr)):
            file = out / (name + ext)
            file.write_bytes(data)
            hashes[file.name] = digest(file)
        if stdout is None:
            stderr = platform_diagnostics(out, lines, stderr, observed=result.stderr.decode().splitlines())
            stdout = web_stdout(lines, stderr, INPUTS)
        require(result.returncode == code and result.stdout.decode().splitlines() == stdout
                and result.stderr.decode().splitlines() == stderr, name + " output or status")

    node = [tools.node, "client.js"]
    replay("windows", [out / "client.exe"], "cases.tsv", lines, [], 0)

    def mismatch(name, cases, diagnostics):
        replay(name, node, cases, None, diagnostics, 1)

    mismatch("wasm", "cases.tsv", errors)
    if lf_errors:
        mismatch("wasm-x86", "x86.tsv", lf_errors)
    target_name = "wasm-lf" if target.endswith("lf.tsv") else "wasm-x86"
    if platform_diagnostics(out, lines, []):
        mismatch(target_name, target, [])
    else:
        replay(target_name, node, target, lines, [], 0)
    require(all(digest(out / k) == v for k, v in hashes.items()), "changed input or output")
    for name in ("client.exe", "client.js", "client.wasm"):
        hashes[name] = digest(out / name)
    return hashes


def compare(tools, install, wasm, pin, out, priority, x86, x64_root=None):
    check(wasm, install, pin)
    out.mkdir(parents=True)
    framework = {}
    if x64_root is not None:
        require(x86 is not None, "supply --dotnet-x86 for Wasm32 IL")
        framework["framework_sha256"] = prepare_framework(out, x64_root, x86.parent)
    count = references(out, priority)
    if x86:
        reference_x86(out, count, x86)
    check_copies(out, bool(x86))
    lines, errors, lf_errors = expected(out, count, bool(x86))
    inputs = ("Priority.dll", "cases.tsv", "lf.tsv")
    if x86:
        inputs += ("x86.tsv", "x86-lf.tsv")
    hashes = replay_pair(tools, install, wasm, out, inputs, lines, errors,
                         "x86-lf.tsv" if x86 else "lf.tsv", lf_errors if x86 else None, framework)
    check_copies(out, bool(x86))
    check(wasm, install, pin)
    hashes["lf/Priority.dll"] = digest(out / "lf/Priority.dll")
    report = {"paired_summary_sha256": pin, "methods": count, "rows": count * len(INPUTS),
              "windows_vs_windows": "matched", "wasm_vs_windows_differences": errors,
              "wasm_vs_explicit_lf": "matched", "sha256": hashes}
    report.update(framework)
    verify_framework(out, report)
    if x86:
        report.update(x86_host_sha256=X86_HOST, wasm_vs_x86_differences=lf_errors,
                      target_reference="Microsoft .NET 10.0.14 Windows x86 with explicit LF")
    unsupported = platform_diagnostics(out, lines, [])
    if unsupported:
        report.update(wasm_vs_explicit_lf="partial", complete_match=False,
                      unsupported_windows_options_rows_per_run=len(INPUTS), release_approval=None)
        if web_flags(out):
            counts = [report_counts((out / (name + ".err")).read_text().splitlines())
                      for name in ("wasm", "wasm-x86", "wasm-lf")]
            target = (out / "wasm-lf.err").read_text().splitlines()
            matched = report["rows"] - counts[-1]["unsupported"] - counts[-1]["differences"]
            report.update(web_counts=counts, web_target_diagnostics=target, matched_x86_lf=matched)
        else:
            report.update(unsupported_windows_options_diagnostics=unsupported,
                          matched_x86_lf=(count - 1) * len(INPUTS))
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n",
                                      encoding="utf-8")
    print(lines[-1], "Windows matched, Wasm reference differences", len(errors),
          "Wasm explicit LF", report["wasm_vs_explicit_lf"],
          "Web rows by run", report.get("web_counts", report.get("unsupported_windows_options_rows_per_run", 0)))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("install", "wasm", "packs", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="Previously saved SHA-256 of wasm/summary.json")
    parser.add_argument("--priority", type=Path, help="Also compare with a prior priority/verify.py output")
    parser.add_argument("--dotnet-x86", type=Path, help="Trusted Microsoft .NET 10.0.14 win-x86 dotnet.exe")
    args = parser.parse_args()
    compare(Toolchain(args.packs.resolve()), args.install.resolve(), args.wasm.resolve(),
            args.sha256.lower(), args.out.resolve(), args.priority,
            args.dotnet_x86.resolve(strict=True) if args.dotnet_x86 else None,
            args.packs.resolve().parent if args.dotnet_x86 else None)
