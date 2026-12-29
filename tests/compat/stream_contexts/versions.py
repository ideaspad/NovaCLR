"""Compare version selection for private, unsigned stream loads in collectible contexts."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile

from verify import INPUTS, array, build, run

HERE = Path(__file__).resolve().parent
PAYLOAD = "StreamVersionPayload"
HIGH = "2.10.20.30"
LOW = "2.9.999.999"
# Bits 4..8 check the original definition, its resource and the context after every request.
SAME = 496 | 1
MISSING = 496 | 4 | 512  # One Resolving notification followed by FileNotFoundException.
CONFLICT = 496 | 8


def display(version, culture="neutral", token="null"):
    return f"{PAYLOAD}, Version={version}, Culture={culture}, PublicKeyToken={token}"


def scenarios():
    # Use observed outcomes, not the runtime's version parser or name comparer.
    requests = [
        ("Simple", True, PAYLOAD, SAME),
        ("Case", True, PAYLOAD.lower(), SAME),
        ("Exact", True, display(HIGH), SAME),
        ("Zero", True, display("0.0.0.0"), SAME),
        ("LowerMajor", True, display("1.65534.65534.65534"), SAME),
        ("LowerMinor", True, display(LOW), SAME),
        ("LowerBuild", True, display("2.10.19.65534"), SAME),
        ("LowerRevision", True, display("2.10.20.29"), SAME),
        ("HigherRevision", True, display("2.10.20.31"), MISSING),
        ("HigherBuild", True, display("2.10.21.0"), MISSING),
        ("HigherMinor", True, display("2.11.0.0"), MISSING),
        ("HigherMajor", True, display("3.0.0.0"), MISSING),
        ("Token", True, display(HIGH, token="0011223344556677"), SAME),
        ("LowerToken", True, display(LOW, token="7cec85d7bea7798e"), SAME),
        ("HigherToken", True, display("2.10.20.31", token="7cec85d7bea7798e"), MISSING),
        ("Culture", True, display(HIGH, culture="fr-FR"), MISSING),
        ("LowerCulture", True, display(LOW, culture="fr"), MISSING),
        ("OtherSimple", False, PAYLOAD, SAME),
        ("OtherExact", False, display(LOW), SAME),
        ("OtherLower", False, display("2.9.999.998"), SAME),
        ("OtherHigher", False, display(HIGH), MISSING),
    ]
    for route in ("ByContext", "ByText", "ByName"):
        for label, high, name, expected in requests:
            yield route + label, f'Probe({route}, "{name}", {str(high).lower()})', (expected,)
    yield "RepeatHigh", 'Probe(StreamHigh, "", true)', (SAME,)
    yield "RepeatLow", 'Probe(StreamLow, "", false)', (SAME,)
    yield "HighThenLow", 'Probe(StreamLow, "", true)', (CONFLICT,)
    yield "LowThenHigh", 'Probe(StreamHigh, "", false)', (CONFLICT,)


def limit_cases():
    # Pin both the normalized display name and the load outcome independently.
    # None means the text was rejected before any name could be published.
    cases = [
        ("MajorMax", "65534.0.0.0", "65534.0.0.0", MISSING),
        ("MinorMax", "2.65534.0.0", "2.65534.0.0", MISSING),
        ("BuildMax", "2.10.65534.0", "2.10.65534.0", MISSING),
        ("RevisionMax", "2.10.20.65534", "2.10.20.65534", MISSING),
        ("MajorSentinel", "65535.0.0.0", None, None),
        ("MinorSentinel", "2.65535.0.0", None, None),
        ("AllSentinels", "65535.65535.65535.65535", None, None),
        ("BuildSentinel", "2.10.65535.0", "2.10", SAME),
        ("BuildBeforeMax", "2.10.65535.65534", "2.10", SAME),
        ("RevisionSentinel", "2.10.20.65535", "2.10.20", SAME),
        ("BothSentinels", "2.10.65535.65535", "2.10", SAME),
        ("EarlierMinor", "2.9.65535.65535", "2.9", SAME),
        ("EarlierBuild", "2.10.19.65535", "2.10.19", SAME),
        ("LaterMinor", "2.11.65535.0", "2.11", MISSING),
        ("LaterBuild", "2.10.21.65535", "2.10.21", MISSING),
        ("MajorOverflow", "65536.0.0.0", None, None),
        ("MinorOverflow", "2.65536.0.0", None, None),
        ("BuildOverflow", "2.10.65536.0", None, None),
        ("RevisionOverflow", "2.10.20.65536", None, None),
        ("IgnoredOverflow", "2.10.65535.65536", None, None),
        ("BuildText", "2.10.x.0", None, None),
        ("RevisionText", "2.10.20.bad", None, None),
        ("TwoParts", "2.10", "2.10", SAME),
        ("ThreeParts", "2.10.20", "2.10.20", SAME),
        ("TwoPartsMissing", "2.11", "2.11", MISSING),
        ("ThreePartsMissing", "2.10.21", "2.10.21", MISSING),
    ]
    for route in ("ByContext", "ByText", "ByName"):
        for label, text, normalized, result in cases:
            full = display(normalized) if normalized else ""
            read = route != "ByText" and bool(full)
            missing = result == MISSING
            # No AssemblyName object is constructed by the caller of Assembly.Load(string).
            stage = 32 if route == "ByText" else 8
            outcome = 1 if result == SAME else 4 if missing else stage
            flags = outcome | (64 if read else 0) | (256 if missing else 128) | 512 | 1024
            call = f'Probe({route}, "{display(text)}", "{full}")'
            yield route + label, call, (flags, full if read else "-", full if missing else "-")


def name_cases():
    # The source spelling and the expected components were recorded separately.
    # A missing Culture component is null. An explicit neutral culture is "".
    def case(method, route, request, name, version, culture, token, flags):
        full = name or ""
        numbers = [-1] * 4
        if version:
            full += ", Version=" + version
            parts = [int(n) for n in version.split(".")]
            numbers[:len(parts)] = parts
        if culture is not None:
            full += ", Culture=" + (culture or "neutral")
        if token is not None:
            full += ", PublicKeyToken=" + token
        strings = (name, full, culture)
        args = ["null" if s is None else f'"{s}"' for s in strings]
        args.extend(map(str, numbers))
        expression = f'(Probe({route}, "{request}") | Check({", ".join(args)}))'
        raw = ["<null>" if s is None else s or "<empty>" for s in strings]
        raw.append(".".join(map(str, numbers)) if version else "<null>")
        return method, expression, (flags | 64 | 128 | 256 | 512, *raw)

    yield case("EmptyName", "Empty", "", None, None, None, None, 1)
    yield case("EntryName", "Entry", "", "StreamVersionNames", "1.0.0.0", "", "null", 2)
    yield case("LoadedName", "Definition", "", PAYLOAD, HIGH, "", "null", 2 | 32)
    yield case("RuntimeRef", "Reference", "", "System.Runtime", "10.0.0.0", "", "b03f5f7f11d50a3a", 4 | 32)
    names = [
        ("Simple", "", None, None, None, True),
        ("Two", ", Version=2.10", "2.10", None, None, True),
        ("Three", ", Version=2.10.20", "2.10.20", None, None, True),
        ("Four", ", Version=2.10.20.30", HIGH, None, None, True),
        ("Leading", ", Version=02.010.0020.0030", HIGH, None, None, True),
        ("LeadingMiss", ", Version=02.011.0020.0030", "2.11.20.30", None, None, False),
        ("NoToken", ", Version=2.9, Culture=neutral", "2.9", "", None, True),
        ("NoCulture", ", Version=2.10, PublicKeyToken=null", "2.10", None, "null", True),
        ("MixedToken", ", Version=2.10, PublicKeyToken=ABCDef0123456789", "2.10", None, "abcdef0123456789", True),
        ("MixedMiss", ", Version=2.11, PublicKeyToken=ABCDef0123456789", "2.11", None, "abcdef0123456789", False),
        ("CultureMiss", ", Version=2.10.20, Culture=fr-FR", "2.10.20", "fr-FR", None, False),
        ("Neutral", ", Culture=neutral", None, "", None, True),
        ("CultureOnly", ", Culture=fr-FR", None, "fr-FR", None, False),
        ("TokenOnly", ", PublicKeyToken=0011ABCD2345EF67", None, None, "0011abcd2345ef67", True),
        ("NoVersion", ", Culture=neutral, PublicKeyToken=null", None, "", "null", True),
        ("TrimBuild", ", Version=2.10.65535.0", "2.10", None, None, True),
        ("TrimRevision", ", Version=2.10.21.65535", "2.10.21", None, None, False),
        ("NeutralMiss", ", Version=2.11, Culture=neutral", "2.11", "", None, False),
        ("NoCultureMiss", ", Version=2.11, PublicKeyToken=null", "2.11", None, "null", False),
        ("MissingSimple", "", None, None, None, False),
        ("FullMiss", ", Version=2.11.0.0, Culture=zh-Hans, PublicKeyToken=ABCDef0123456789",
         "2.11.0.0", "zh-Hans", "abcdef0123456789", False),
    ]
    for label, suffix, version, culture, token, hit in names:
        name = "MissingStreamProbe" if label == "MissingSimple" else PAYLOAD
        request = name + suffix
        yield case("Parse" + label, "Parsed", request, name, version, culture, token, 1)
        for route in ("ByContext", "ByText", "ByName"):
            if hit:
                # GetName describes the selected definition.
                yield case(route + label, route, request, PAYLOAD, HIGH, "", "null", 8 | 32)
            else:
                # Resolving supplies neutral culture and the null token if omitted.
                yield case(route + label, route, request, name, version, culture or "", token or "null", 16 | 32)


def resolver_cases():
    # Columns are handler, resident definition (0 absent, 1 high, 2 low),
    # first and second requests, whether the subscription crosses Unload,
    # then the seven lookup outcomes in time order and the notification count.
    cases = [
        ("LocalHigh", "Decline", 1, "LowName", "HighName", False, "1111111", 0),
        ("LocalLow", "Decline", 2, "HighName", "LowName", False, "6262662", 1),
        ("Missing", "Decline", 0, "HighName", "LowName", False, "6666666", 2),
        ("ReleaseMiss", "Decline", 1, "Above", "Above", False, "6661661", 2),
        ("Same", "Existing", 1, "Above", "Above", False, "1111111", 1),
        ("SameCase", "Existing", 1, "Folded", "Folded", False, "1111111", 1),
        ("SameCulture", "Existing", 1, "ForeignCulture", "ForeignCulture", False, "1111111", 1),
        ("SameRequests", "Existing", 2, "HighName", "Above", False, "2222222", 2),
        ("SupplyAlias", "SupplyLow", 0, "HighName", "HighName", False, "2222222", 1),
        ("SupplyCase", "SupplyHigh", 0, "Folded", "HighName", False, "1111111", 1),
        ("SupplyWrong", "SupplyHigh", 0, "Other", "Other", False, "7761661", 2),
        ("ExternalName", "External", 0, "HighName", "HighName", False, "3366666", 2),
        ("ExternalCase", "External", 0, "Folded", "Folded", False, "3366666", 2),
        ("ExternalLower", "External", 0, "LowName", "HighName", False, "3366666", 2),
        ("ExternalCulture", "External", 0, "ForeignCulture", "ForeignCulture", False, "3366666", 2),
        ("ExternalHigher", "External", 2, "HighName", "HighName", False, "3362662", 2),
        ("ExternalMixed", "External", 2, "HighName", "Payload", False, "3262662", 1),
        ("ExternalActive", "External", 2, "HighName", "HighName", True, "3332362", 4),
        ("ExternalWrong", "External", 0, "Other", "Other", False, "7766666", 2),
        ("DefaultEntry", "Entry", 0, "AboveEntry", "AboveEntry", False, "4466666", 2),
    ]
    for route in ("ByContext", "ByText", "ByName"):
        for label, handler, resident, first, second, keep, outcomes, count in cases:
            call = f'Probe({route}, {handler}, {resident}, {first}, {second}, {str(keep).lower()})'
            yield route + label, call, (int(str(count) + outcomes[::-1]),)


def reload_cases():
    # Each five-bit group describes identity/resource, simple and low hits,
    # then high lookup (1 original, 2 FileNotFoundException).
    for route, prefix in enumerate(("Context", "Text", "Name")):
        for original, resident, peer in (("High", 15, 23), ("Low", 23, 15)):
            for replacement, fresh in (("High", 15), ("Low", 23)):
                first = str(original == "High").lower()
                second = str(replacement == "High").lower()
                groups = (resident, peer, fresh, peer, resident)
                # Reject stream load after Unload and a conflicting version
                # in the replacement. All three assemblies must be distinct.
                mask = sum(bits << (5 * i) for i, bits in enumerate(groups)) | (7 << 25)
                yield prefix + original + "To" + replacement, f"Probe({route}, {first}, {second})", (mask,)


def recovery_cases():
    # Fixed observations in the order of the 16 final queries. A higher
    # version (bit 14) requires explicit authorization by the handler.
    requests = [
        ("Simple", "Simple", 0xbfe0, 0xbfe3),
        ("Token", "Simple + Token", 0xbfe0, 0xbfe3),
        ("Neutral", "Simple + Neutral", 0xbfe0, 0xbfec),
        ("Low", "Low", 0x3c1f, 0xbc7f),
        ("LowFull", "Low + Neutral + Token", 0x3c1f, 0x3d9f),
        ("Folded", "LowerCase", 0x3c1f, 0x3e1f),
        ("Partial", "Partial", 0xbbff, 0xbfff),
        ("Exact", "High", 0xbfff, 0xbfff),
        ("TokenValue", "OtherToken", 0x9fff, 0xbfff),
        ("Above", "Above", 0xbfff, 0xffff),
    ]
    # Mode 0 loads after a miss. Other modes load during Resolving, then
    # return the image, decline or throw. A retry returns the loaded image.
    attempts = [
        ("Miss", 0, False, 0, 0), ("Supply", 1, False, 1, 1),
        ("Decline", 2, False, 0, 1), ("Throw", 3, False, 2, 1),
        ("RetryDecline", 2, True, 0, 2), ("RetryThrow", 3, True, 2, 2),
    ]
    for route, prefix in enumerate(("Context", "Text", "Name")):
        for label, key, missed, supplied in requests:
            for step, mode, retry, first, callbacks in attempts:
                if mode > 1 and label not in ("Simple", "LowFull", "Above"):
                    continue
                mask = supplied if mode == 1 or retry else missed
                flags = mask | first << 16 | int(retry) << 18 | callbacks << 19
                call = f"Probe({route}, {key}, {mode}, {str(retry).lower()})"
                yield prefix + step + label, call, (flags,)


def display_cases():
    # Literal spellings and expected identities are independent of the native parser.
    # None means omitted. An explicit neutral culture has an empty CultureName.
    valid = [
        ("Canonical", display(HIGH), display(HIGH), "", None),
        ("Compact", PAYLOAD + ",Version=2.10", PAYLOAD + ", Version=2.10", None, None),
        ("Padded", "  " + PAYLOAD + "  ", PAYLOAD, None, None),
        ("Spacing", PAYLOAD + " , Version = 2.10 , Culture = neutral , PublicKeyToken = NULL ",
         display("2.10"), "", None),
        ("MixedCase", PAYLOAD + ",VERSION=02.010,CuLtuRE=NEUTRAL,publiCKEYtoken=NULL",
         display("2.10"), "", None),
        ("Reverse", PAYLOAD + ",PublicKeyToken=NuLl,Culture=neutral,VERSION=02.009",
         display("2.9"), "", None),
        ("Partial", PAYLOAD + ",Culture=neutral, Version=2.10.65535",
         PAYLOAD + ", Version=2.10, Culture=neutral", "", None),
        ("Token", PAYLOAD + ",PublicKeyToken=NuLl", PAYLOAD + ", PublicKeyToken=null", None, None),
        ("VersionMiss", PAYLOAD + ",Culture=NEUTRAL,Version=2.11",
         PAYLOAD + ", Version=2.11, Culture=neutral", "", display("2.11")),
        ("CultureMiss", PAYLOAD + ", Culture=FR-fr", PAYLOAD + ", Culture=fr-FR",
         "fr-FR", PAYLOAD + ", Culture=fr-FR, PublicKeyToken=null"),
        ("Region", PAYLOAD + ",Culture=fr-fr,Version=2.11,PublicKeyToken=NULL",
         display("2.11", "fr-FR"), "fr-FR", display("2.11", "fr-FR")),
        ("Script", PAYLOAD + ", PublicKeyToken=0011223344556677, Culture=zh-hans, Version=2.11",
         display("2.11", "zh-Hans", "0011223344556677"), "zh-Hans", display("2.11", "zh-Hans", "0011223344556677")),
        ("ScriptRegion", PAYLOAD + ", CULTURE=ZH-HANT-tw, VERSION=2.9",
         PAYLOAD + ", Version=2.9, Culture=zh-Hant-TW", "zh-Hant-TW", display("2.9", "zh-Hant-TW")),
        ("TokenCase", PAYLOAD + ",Version= 02.010, PublicKeyToken=ABCD1234dcba5678, Culture=fr-FR",
         display("2.10", "fr-FR", "abcd1234dcba5678"), "fr-FR", display("2.10", "fr-FR", "abcd1234dcba5678")),
    ]
    invalid = [
        ("VersionTwice", "Version=2.10,vErSioN=2.11"), ("SameTwice", "Version=2.10,Version=2.10"),
        ("CultureTwice", "Culture=neutral,Culture=fr-FR"), ("TokenTwice", "PublicKeyToken=null,PublicKeyToken=null"),
        ("EmptyVersion", "Version="), ("EmptyCulture", "Culture="), ("EmptyToken", "PublicKeyToken="),
        ("Trailing", "Version=2.10,"), ("Gap", ",Version=2.10"), ("BadToken", "PublicKeyToken=bad"),
        ("LongToken", "PublicKeyToken=001122334455667788"), ("ShortVersion", "Version=2, Culture=neutral"),
        ("NoKey", "=2.10"), ("NoEquals", "Version"), ("TwoEquals", "Version==2.10"),
    ]
    for route, prefix in enumerate(("Context", "Text", "Name")):
        for label, text, full, culture, event in valid + [(k, PAYLOAD + "," + v, None, None, None) for k, v in invalid]:
            outcome = (8 if event else 1) if full else (4 if route == 1 else 2)
            if route == 1:
                full = culture = None
            args = ", ".join(json.dumps(x) for x in (text, full, culture, event))
            details = ["-" if x is None else x or "<empty>" for x in (full, culture, event)]
            yield prefix + label, f"Probe({route}, {args})", (outcome | 32 | 64 | 128, *details)


def quoted_cases():
    name = PAYLOAD
    special = "Stream,Name=Identity"
    escaped = r"Stream\,Name\=Identity"
    extra = ", Culture=neutral, PublicKeyToken=null"
    canonical = escaped + ", Version=" + HIGH + extra
    # Request, decoded simple name, normalized display and culture, event.
    valid = [
        ("Double", f'"{name}"', name, name, None, None),
        ("Single", f" '{name}' ", name, name, None, None),
        ("Keys", f'"{name}", "Version"="02.010"', name, name + ", Version=2.10", None, None),
        ("EmptyCulture", name + ', Culture=""', name, name + ", Culture=neutral", "", None),
        ("EmptyToken", name + ", PublicKeyToken=''", name, name + ", PublicKeyToken=null", None, None),
        ("Mixed", name + """, 'Culture'="NeUtRaL",Version='02.009',PublicKeyToken="NuLL" """,
         name, display("2.9"), "", None),
        ("TokenCase", name + """,Culture='',Version='2.10',PublicKeyToken="ABCD1234dcba5678" """,
         name, display("2.10", "neutral", "abcd1234dcba5678"), "", None),
        ("VersionMiss", name + ", 'Version'='2.11'", name, name + ", Version=2.11", None, display("2.11")),
        ("Region", name + ", 'Culture' = 'FR-fr', 'Version' = '02.010'", name,
         name + ", Version=2.10, Culture=fr-FR", "fr-FR", display("2.10", "fr-FR")),
        ("Script", name + ',Culture="zh-hant-TW"', name, name + ", Culture=zh-Hant-TW",
         "zh-Hant-TW", name + ", Culture=zh-Hant-TW, PublicKeyToken=null"),
        ("Number", name + ",Culture='es-419'", name, name + ", Culture=es-419", "es-419",
         name + ", Culture=es-419, PublicKeyToken=null"),
    ]
    # These names must miss, including the one which resembles two separate attributes.
    for label, text, decoded, full in [
        ("Comma", r"X\,Y", "X,Y", r"X\,Y"),
        ("Equals", '"X=Y"', "X=Y", r"X\=Y"),
        ("Slash", r"X\\Y", "X\\Y", r"X\\Y"),
        ("Quote", r'X\"Y', 'X"Y', r'"X\"Y"'),
        ("Apostrophe", '"X\'Y"', "X'Y", '"X\\\'Y"'),
        ("Spaces", "' X Y '", " X Y ", '" X Y "'),
        ("Controls", r"X\tY\nZ\rQ", "X\tY\nZ\rQ", r"X\tY\nZ\rQ"),
        ("LeadingTab", r"\tX", "\tX", r'"\tX"'),
        ("TrailingTab", r"X\t", "X", "X"),
        ("EmbeddedVersion", f'"{name}, Version=2.10"', name + ", Version=2.10", name + r"\, Version\=2.10"),
    ]:
        valid.append((label, text, decoded, full, None, full + extra))
    named = [
        ("SpecialQuoted", f"'{special}'", special, escaped, None, None),
        ("SpecialEscaped", escaped, special, escaped, None, None),
        ("SpecialCombined", f'"{escaped}"', special, escaped, None, None),
        ("SpecialLower", escaped.lower(), special.lower(), escaped.lower(), None, None),
        ("SpecialVersion", escaped + ", Version='2.9'", special, escaped + ", Version=2.9", None, None),
        ("SpecialHigher", escaped + ", Version='2.11'", special, escaped + ", Version=2.11",
         None, escaped + ", Version=2.11" + extra),
        ("SpecialPrefix", "Stream", "Stream", "Stream", None, "Stream" + extra),
    ]
    invalid = [
        ("Empty", "''"), ("Open", '"X'), ("MixedQuote", """'X" """), ("Inside", "X'Y"),
        ("Extra", '"X"Y'), ("UnescapedEquals", "X=Y"), ("UnknownEscape", r"X\qY"),
        ("Dangling", "X\\"), ("EmptyVersion", name + ",Version=''"),
        ("PaddedVersion", name + ",Version=' 2.10 '"), ("OpenCulture", name + ",Culture='fr-FR"),
        ("Junk", name + ',Version="2.10"junk'), ("CommaVersion", name + ",Version='2.1,0'"),
        ("Repeated", name + ',Version="2.10", "version"="2.10"'),
    ]
    bad = [(label, text, None, None, None, None) for label, text in invalid]
    for route, prefix in enumerate(("Context", "Text", "Name")):
        for is_special, group in ((False, valid + bad), (True, named)):
            for label, text, decoded, full, culture, event in group:
                outcome = (8 if event else 1) if full else (4 if route == 1 else 2)
                parsed = None if route == 1 else full
                args = ", ".join(json.dumps(x) for x in (is_special, text, decoded, parsed, culture, event))
                definition = canonical if is_special else display(HIGH)
                row = (outcome | 32 | 64 | 128, parsed or "-", event or "-", definition)
                yield prefix + label, f"Probe({route}, {args})", row


SUITES = {
    "VersionQuoted": (quoted_cases, "version-quoted-reference.tsv"),
    "VersionDisplay": (display_cases, "version-display-reference.tsv"),
    "VersionRecovery": (recovery_cases, "version-recovery-reference.tsv"),
    "VersionReload": (reload_cases, "version-reload-reference.tsv"),
    "Versions": (scenarios, "version-reference.tsv"),
    "VersionLimits": (limit_cases, "version-limits-reference.tsv"),
    "VersionNames": (name_cases, "version-names-reference.tsv"),
    "VersionResolving": (resolver_cases, "version-resolving-reference.tsv"),
}


def prepare(work, template):
    source = (HERE / f"{template}.cs").read_text(encoding="utf-8")
    payloads = [("HIGH", HIGH, 42)]
    if template in ("Versions", "VersionResolving", "VersionReload"):
        payloads.append(("LOW", LOW, 25))
    for label, version, tag in payloads:
        dll = build(work / label.lower(), PAYLOAD, "public static class Marker { }\n", bytes([tag]), version=version)
        source = source.replace(f"/*{label}_NAME*/", display(version))
        source = source.replace(f"/*{label}_BYTES*/", array(dll.read_bytes()))
        if template == "VersionQuoted":
            # Change only the #Strings entry, keeping the module name, row
            # offsets and the separate custom attribute strings intact.
            data = dll.read_bytes()
            old = b"\0" + PAYLOAD.encode("ascii") + b"\0"
            new = b"\0Stream,Name=Identity\0"
            if data.count(old) != 1 or len(old) != len(new):
                raise ValueError("cannot identify the single assembly name in the test image")
            source = source.replace("/*SPECIAL_BYTES*/", array(data.replace(old, new)))

    expected = {}
    methods = []
    cases, _ = SUITES[template]
    for name, expression, row in cases():
        methods.append(f"public static int {name}(int x) => x ^ {expression};")
        expected[name] = row
    if template == "Versions":
        expected["Paired"] = (63,)
    calls = [f"Write(nameof({name}), {name});" for name in expected]
    source = source.replace("/*METHODS*/", "\n    ".join(methods)).replace("/*CALLS*/", "\n        ".join(calls))
    return build(work / "caller", "Stream" + template, source), expected


def verify(work, native, template):
    dll, expected = prepare(work, template)
    _, snapshot = SUITES[template]
    rows = run(work, "dotnet", "--fx-version", "10.0.14", dll)
    raw = "\n".join(rows) + "\n"
    (work / snapshot).write_text(raw, encoding="utf-8", newline="\n")
    wanted = ["10.0.14"]
    for method, (mask, *details) in expected.items():
        wanted.append("\t".join([dll.stem, method, *(str(x ^ mask) for x in INPUTS), *details]))
    if rows != wanted:
        first = next((i for i, pair in enumerate(zip(rows, wanted), 1) if pair[0] != pair[1]),
                     min(len(rows), len(wanted)) + 1)
        raise ValueError(f"unexpected .NET result at line {first} in {work / snapshot}")
    if raw != (HERE / snapshot).read_text(encoding="utf-8"):
        raise ValueError("different from the recorded .NET 10.0.14 output")
    inputs = ["\t".join(row.split("\t")[:2 + len(INPUTS)]) for row in rows[1:]]
    (work / "cases.tsv").write_text("\n".join(inputs) + "\n", encoding="utf-8", newline="\n")
    shutil.copyfile(dll, work / dll.name)
    count = len(expected)
    print(f".NET {rows[0]} reference methods={count} rows={count * len(INPUTS)}", flush=True)
    if native:
        result = run(work, native, dll.name, "cases.tsv")
        passed = [f"PASS {dll.stem}::{method} 5" for method in expected]
        passed.append(f"NovaCLR priority methods={count} rows={count * len(INPUTS)} exceptions=0")
        if result != passed:
            raise ValueError(f"unexpected consumer output {result}")
        print(result[-1])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--native", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    suite = parser.add_mutually_exclusive_group()
    suite.add_argument("--limits", dest="template", action="store_const", const="VersionLimits",
                       help="check version parsing and normalization")
    suite.add_argument("--names", dest="template", action="store_const", const="VersionNames",
                       help="check names and properties for requests, definitions, references and events")
    suite.add_argument("--resolving", dest="template", action="store_const", const="VersionResolving",
                       help="compare local and external resolver results before and after Unload")
    suite.add_argument("--reload", dest="template", action="store_const", const="VersionReload",
                       help="compare version isolation when a collectible context name is reused")
    suite.add_argument("--recovery", dest="template", action="store_const", const="VersionRecovery",
                       help="compare failed version lookups and resolver retries after stream loads")
    suite.add_argument("--display", dest="template", action="store_const", const="VersionDisplay",
                       help="compare unordered assembly identity fields, cultures and duplicate errors")
    suite.add_argument("--quoted", dest="template", action="store_const", const="VersionQuoted",
                       help="compare quoted names, escaped fields and stream identity round trips")
    parser.set_defaults(template="Versions")
    parser.add_argument("--output", type=Path)
    options = parser.parse_args()
    if options.output:
        directory = options.output.resolve()
        directory.mkdir(parents=True)
    else:
        directory = Path(tempfile.mkdtemp(prefix="novaclr-stream-versions-")).resolve()
    try:
        verify(directory, options.native.resolve(strict=True) if options.native else None, options.template)
    except BaseException:
        print("Retained inputs:", directory)
        raise
    if not options.output:
        shutil.rmtree(directory)
