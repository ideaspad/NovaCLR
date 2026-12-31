"""Deterministic single-purpose CLI bodies for the 136 gaps in the scalar baseline."""
import struct


def bodies():
    # Public static int Mxx(int x) with x=7, zeroed locals, maxstack=8.
    # TypeRef order, field and method tokens must match ManagedFixtures.cs.
    methods = {}

    def add(op, group, il, result=7, locals_="", clauses=(), suffix=""):
        name = f"M{op:02X}{suffix}"
        if name in methods:
            raise ValueError(name)
        eh = b""
        if clauses:
            eh = bytes((1, 4 + 12 * len(clauses), 0, 0))
            eh += b"".join(struct.pack("<HHBHBI", *row) for row in clauses)
        methods[name] = dict(op=op, group=group, il=il, expected=result, locals=locals_,
                             eh=eh.hex().upper(), clauses=len(clauses))

    box, ctor, value, field = "02000002", "01000006", "02000006", "01000004"
    identity, int32, exception = "03000006", "03000001", 0x01000002
    new = "73" + ctor
    discard = "26022A"
    add(0x01, "control", "01022A")
    add(0x27, "control", "27" + identity)
    add(0x45, "control", "021D59450100000002000000162A022A")
    add(0x14, "reference", "14" + discard)
    add(0x21, "numeric", "210700000000000000692A")
    add(0x22, "numeric", "220000E040692A")
    add(0x23, "numeric", "230000000000001C40692A")
    for op in range(0x5B, 0x5F):
        add(op, "numeric", f"0218{op:02X}2A", 3 if op < 0x5D else 1)
    for op in (0x67, 0x68, 0x6A, 0x6B, 0x6C, 0x6E, 0x76, *range(0x82, 0x8C),
               *range(0xB3, 0xBB), *range(0xD1, 0xD6), 0xE0):
        add(op, "conversion", f"02{op:02X}692A")
    for op, expected in enumerate([9, 9, 14, 14, 5, 5], 0xD6):
        add(op, "numeric", f"0218{op:02X}2A", expected)
    add(0xC3, "numeric", "230000000000001C40C3692A")
    for op, il in [(0x0F, "0F00"), (0xFE0A, "FE0A0000")]:
        add(op, "address", il + "71" + int32 + "2A")
    for op, il in [(0x12, "1200"), (0xFE0D, "FE0D0000")]:
        add(op, "address", "020A" + il + "71" + int32 + "2A", locals_="070108")
    add(0x7F, "address", "7F02000004" + discard)
    add(0x7C, "address", new + "7C" + field + discard)
    add(0x7B, "object", new + "7B" + field + "2A", 0)
    add(0x7D, "object", new + "25027D" + field + "7B" + field + "2A")
    add(0x73, "object", new + discard)
    add(0x6F, "object", new + "6F" + value + "2A")
    add(0x74, "object", new + "74" + box + discard)
    add(0x75, "object", new + "75" + box + discard)
    add(0x72, "reference", "7201000070" + discard)
    boxed = "028C" + int32
    add(0x8C, "object", boxed + discard)
    add(0x79, "object", boxed + "79" + int32 + "71" + int32 + "2A")
    add(0xA5, "object", boxed + "A5" + int32 + "2A")
    add(0x70, "address", "12000F0070" + int32 + "062A", locals_="070108")
    add(0x71, "address", "0F0071" + int32 + "2A")
    add(0x81, "address", "12000281" + int32 + "062A", locals_="070108")
    add(0xFE15, "address", "0F00FE15" + int32 + "022A", 0)

    # type ref row, local type, value to store, indirect store, vector store
    kinds = [(4, "04", "02", 0x52, 0x9C), (5, "05", "02", None, None),
             (6, "06", "02", 0x53, 0x9D), (7, "07", "02", None, None),
             (3, "08", "02", 0x54, 0x9E), (8, "09", "02", None, None),
             (9, "0A", "026A", 0x55, 0x9F), (10, "18", "02D3", 0xDF, 0x9B),
             (11, "0C", "026B", 0x56, 0xA0), (12, "0D", "026C", 0x57, 0xA1),
             (1, "1C", "14", 0x51, 0xA2)]
    for j, (row, kind, push, indirect, store) in enumerate(kinds):
        local = "0701" + kind
        element = f"178D{row:02X}00000116"
        # Read the actual memory result, including narrow, native and float
        # slots. Reference probes use a null comparison rather than conv.i4.
        reference = kind == "1C"
        read = "14FE012A" if reference else "692A"
        add(0x46 + j, "indirect", push + f"0A1200{0x46+j:02X}" + read,
            1 if reference else 7, locals_=local)
        add(0x90 + j, "vector", element + f"{0x90+j:02X}" + read, 1 if reference else 0)
        if indirect:
            add(indirect, "indirect", f"1200{push}{indirect:02X}06" + read,
                1 if reference else 7, locals_=local)
            add(store, "vector", element[:-2] + "2516" + push + f"{store:02X}16{0x90+j:02X}" + read,
                1 if reference else 7)
    array = "178D" + int32
    add(0x8D, "vector", array + discard)
    add(0x8E, "vector", array + "8E692A", 1)
    add(0x8F, "vector", array + "168F" + int32 + discard)
    add(0xA3, "vector", array + "16A3" + int32 + "2A", 0)
    add(0xA4, "vector", array + "251602A4" + int32 + "16A3" + int32 + "2A")

    add(0xD0, "metadata", "D0" + int32 + discard)
    add(0xFE1C, "metadata", "FE1C" + int32 + "2A", 4)
    add(0xFE06, "function", "FE06" + identity + discard)
    # new Derived, dup, ldvirtftn Box.Value, new Func<int>, callvirt Invoke.
    # The override returns 12. Selecting Box.Value would incorrectly return 7.
    add(0xFE07, "function", "739600000625FE07" + value + "730300000A6F0400000A2A", 12)
    add(0x29, "function", "02FE06" + identity + "29010000112A")
    add(0xFE00, "function", "02280200000A2A")  # Varargs contains arglist
    typed = "0F00C6" + int32
    add(0xC6, "typedref", typed + discard)
    add(0xC2, "typedref", typed + "C2" + int32 + "4A2A")
    add(0xFE1D, "typedref", typed + "FE1D" + discard)
    # Allocate 26 bytes, construct Span<char>(pointer, 13) and read Length.
    # The old unconstrained pop remains an independent negative control.
    add(0xFE0F, "memory", "1F1AE0FE0F1F0D730500000A0A1200280600000A02582A", 20,
        locals_="07011511390103")
    add(0xFE17, "memory", "12000F001AFE17062A", locals_="070108")
    add(0xFE18, "memory", "0F00161AFE18022A", 0)
    add(0xFE12, "prefix", "0F00FE120171" + int32 + "2A")
    # Publish a Box containing x + 1. Only the static field holds the
    # reference during GC.Collect. Read the original field back afterwards.
    add(0xFE13, "prefix", new + "250217587D" + field + "FE138003000004280700000A"
        "FE137E030000047B" + field + "2A", 8)
    add(0xFE14, "prefix", "02FE1428" + identity + "2A")
    add(0xFE16, "prefix", new + "0A1200FE16" + box + "6F" + value + "2A", locals_="07011208")
    add(0xFE19, "prefix", new + "FE19046F" + value + "2A")
    add(0xFE1E, "prefix", array + "16FE1E8F" + int32 + "71" + int32 + "2A", 0)
    for op, leave in [(0xDD, "DD01000000"), (0xDE, "DE01"), (0xDC, "DE01")]:
        length = len(leave) // 2
        add(op, "eh", leave + "DC022A", clauses=[(2, 0, length, length, 1, 0)])
    add(0x7A, "eh", "147A26DE00022A", clauses=[(0, 0, 2, 2, 3, exception)])
    add(0xFE11, "eh", "147A2617FE1126DE00022A", clauses=[(1, 0, 2, 6, 3, 2)])
    add(0xFE1A, "eh", "147A26FE1A26DE00022A",
        clauses=[(0, 0, 2, 2, 3, exception), (0, 0, 5, 5, 3, exception)])
    # Keep both the SByte and Byte stores. Reading the Byte back proves
    # the stored result even when SByte storage is not yet accepted.
    add(0x52, "indirect", "12000252062A", locals_="070105", suffix="Byte")
    # Preserve the integer div/rem failures while observing other legal
    # operand categories. 7 / 2 = 3.5, 7 % 2 = 1, 7u % 2u = 1.
    add(0x5B, "numeric", "026C186C5B186C5A692A", suffix="Float")
    add(0x5D, "numeric", "026B186B5D692A", 1, suffix="Float")
    add(0x5E, "numeric", "02E018E05E692A", 1, suffix="Native")
    # A call to a native-int-returning helper keeps the pointer producer
    # out of the parent method. A real invocation still needs both methods.
    add(0x29, "function", "02289200000629010000112A", suffix="Indirect")
    return methods
