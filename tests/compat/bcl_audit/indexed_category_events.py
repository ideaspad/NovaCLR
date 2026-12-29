"""Replay indexed Char category tests from the existing scalar witnesses.

The string overloads retain the single-unit Latin-1 subtrees, but delegate
non-Latin data to the String and Int32 overload in CharUnicodeInfo.
"""
from char_cases import accessor_events, indexed_prefix
from decimal_cases import CORE
from migration import require


# Inspected CoreLib call offsets, keyed by the corresponding Char overload.
MASK = {1: 0x23, 8: 0x2A, 0x11: 0x33, 0x1F: 0x42}
SIMPLE = {1: 0x23, 9: 0x2C, 0x11: 0x34, 0x16: 0x39}
SITES = {
    "IsDigit": {1: 0x23, 0xD: 0x2F, 0x14: 0x37},
    "IsUpper": MASK,
    "IsLower": MASK,
    "IsLetter": {**MASK, 0x24: 0x47},
    "IsLetterOrDigit": SIMPLE,
    "IsPunctuation": SIMPLE,
    "IsSymbol": SIMPLE,
    "IsSeparator": {1: 0x23, 9: 0x2B, 0x10: 0x33, 0x15: 0x38},
    "IsNumber": {1: 0x23, 9: 0x2B, 0x15: 0x37, 0x1C: 0x3E, 0x21: 0x43, 0x28: 0x4B, 0x2D: 0x50},
}
INFO = "System.Globalization.CharUnicodeInfo::"
INTERNAL, DECODER = "0600338C", "0600338F"


def decoder_events(entry, unit, last):
    frame = [entry, CORE, INTERNAL, "IL_0002", DECODER, CORE, DECODER, INFO + "GetCodePointFromString"]
    events = [frame + ["enter"]]

    def read(il, token):
        events.extend(accessor_events(entry, DECODER, il, token, CORE, token))

    read("IL_0004", "060009E2")
    read("IL_000D", "060009E1")
    if 0xD800 <= unit <= 0xDBFF:
        read("IL_002A", "060009E2")
        if not last:
            read("IL_0033", "060009E1")
    return events + [frame + ["return"]]


def indexed_events(entry, site, op, unit, client, scalar, *, last):
    method, il, raw, root, name = site
    require(name == "System.Char::" + op and scalar[0][7] == name and scalar[0][6] != root,
            "wrong indexed or single-unit site")
    events = indexed_prefix(entry, method, il, raw, client, op, root, None)
    events.extend(accessor_events(entry, root, "IL_001C", "060009E1", CORE, "060009E1"))
    for original in scalar[1:-1]:
        row = original.copy()
        if row[2] == scalar[0][6]:
            row[2] = root
            offset = int(row[3][3:], 16)
            row[3] = f"IL_{SITES[op][offset]:04X}"
            if row[6] == "06003389":
                row[4] = row[6] = INTERNAL
                row[7] = INFO + "GetUnicodeCategoryInternal"
                events.append(row)
                if row[-1] == "enter":
                    events.extend(decoder_events(entry, unit, last))
                continue
        elif row[2] == "06003389":
            require(row[6] == "0600338E", "unexpected category leaf")
            row[2:4] = [INTERNAL, "IL_0007"]
        events.append(row)
    return events + [events[0][:-1] + ["return"]]
