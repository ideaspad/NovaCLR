"""Expected CoreLib call and exception edges of the pinned x64 rounding methods."""

from decimal_cases import CORE
from float_cases import TARGETS as CASTS


# Width, Round(value), Round(value, digits), Round(value, mode),
# Round(value, digits, mode) and Truncate(value).
TARGETS = {
    "MathF": (32, "060006C3", "060006C4", "060006C5", "060006C6", "060006C8"),
    "Single": (32, "06001DDD", "06001DDE", "06001DDF", "06001DE0", "06001DE1"),
    "Math": (64, "06000685", "06000686", "06000687", "06000688", "06000692"),
    "Double": (64, "06001255", "06001256", "06001257", "06001258", "06001259"),
}


def bitcast(entry, parent, spec):
    return [entry, CORE, parent, "IL_0001", spec, CORE, "06008369",
            "System.Runtime.CompilerServices.Unsafe::BitCast", "service"]


class Graph:
    def __init__(self, entry, owner):
        self.entry = entry
        self.owner = owner
        self.width = TARGETS[owner][0]
        self.single = self.width == 32
        self.kind, self.math = ("Single", "MathF") if self.single else ("Double", "Math")
        _, self.unary, self.digits, self.mode, self.both, self.truncate = TARGETS[self.math]

    def call(self, parent, offset, child, label, body=(), member=None, throws=False):
        frame = [self.entry, CORE, parent, f"IL_{offset:04X}", member or child, CORE, child, "System." + label]
        if body is None:
            return [frame + ["service"]]
        return [frame + ["enter"], *body, frame + ["unwind" if throws else "return"]]

    def bits(self, parent, offset, reverse=False):
        alias = "Bits" + self.kind if reverse else self.kind + "Bits"
        _, _, name, child, _, _, spec = CASTS[alias]
        return self.call(parent, offset, child, name.replace(".", "::"), [bitcast(self.entry, child, spec)])

    def magnitude(self, parent, offset):
        absolute = "06000638" if self.single else "06000637"
        body = self.bits(absolute, 1) + self.bits(absolute, 12 if self.single else 16, True)
        if self.single:
            body = self.call("060006B6", 1, absolute, "Math::Abs", body)
            return self.call(parent, offset, "060006B6", "MathF::Abs", body)
        return self.call(parent, offset, absolute, "Math::Abs", body)

    def copy_sign(self, parent, offset):
        copy, software = ("060006B9", "060006CA") if self.single else ("06000644", "0600069A")
        check = self.call(copy, 0, "06004F37", "Runtime.Intrinsics.Vector128::get_IsHardwareAccelerated", None)
        helper = self.math + "::<CopySign>g__SoftwareFallback|" + ("39_0" if self.single else "55_0")
        body = self.bits(software, 1) + self.bits(software, 7)
        body += self.bits(software, 0x1B if self.single else 0x23, True)
        fallback = self.call(copy, 0x2A if self.single else 0x2E, software, helper, body)
        return self.call(parent, offset, copy, self.math + "::CopySign", check + fallback)

    def nearest(self, raw):
        events = self.magnitude(self.unary, 1)
        # blt.un visits the arithmetic body for unordered inputs, including sNaN.
        bound, inf = (0x4B000000, 0x7F800000) if self.single else (0x4330000000000000, 0x7FF0000000000000)
        if bound <= (raw & ((1 << (self.width - 1)) - 1)) <= inf:
            return events
        for offset in ((0x15, 0x21) if self.single else (0x1D, 0x29)):
            events += self.copy_sign(self.unary, offset)
        return events

    def invalid(self, digits):
        if digits:
            label = "ArgumentOutOfRange_RoundingDigits" + ("_MathF" if self.single else "")
            method, getter = ("06002462", "0600216D") if self.single else ("06002461", "0600216C")
            helper = "ThrowHelper::Throw" + label
            start, ctor, at = 1, "06000CA0", 6
            source, offset, member = self.both, (9 if self.single else 10), None
            exception, end = "ArgumentOutOfRangeException", 11
        else:
            method, getter = "0600244D", "060020B1"
            helper, label = "ThrowHelper::ThrowArgumentException_InvalidEnumValue", "Argument_InvalidEnumValue"
            start, ctor, at = 0, "06000C8A", 0x20
            source, offset, member = self.mode, (0x54 if self.single else 0x58), "2B000184"
            exception, end = "ArgumentException", 0x25
        service = self.call(getter, 5, "06001F56", "SR::GetResourceString", None)
        body = self.call(method, start, getter, "SR::get_" + label, service)
        if not digits:
            body += self.call(method, 0x10, "06000A81", "Type::GetTypeFromHandle")
            body += self.call(method, 0x15, "060084FF", "Reflection.MemberInfo::get_Name", None)
            body += self.call(method, 0x1A, "06001F58", "SR::Format", None)
        body += self.call(method, at, ctor, exception + "::.ctor", None)
        body.append([self.entry, CORE, method, f"IL_{end:04X}", "00000000", CORE, method, "System." + helper, "throw"])
        return self.call(source, offset, method, helper, body, member, True)

    def split(self):
        return self.call(self.truncate, 4, "060006B3" if self.single else "0600062E", self.math + "::ModF", None)

    def switch(self, mode):
        delta = 0 if self.single else 4
        if mode == 0:
            # The ordinary test inputs are small. ModesAtLimit uses NaN for ToEven.
            return self.call(self.mode, 0x33 + delta, self.unary, self.math + "::Round", self.nearest(0))
        if mode in (1, 2):
            events = self.copy_sign(self.mode, 0x26 + delta) if mode == 1 else []
            return events + self.call(self.mode, (0x2C if mode == 1 else 0x3A) + delta,
                                      self.truncate, self.math + "::Truncate", self.split())
        if mode == 3:
            return self.call(self.mode, 0x41 + delta, "060006A7" if self.single else "06000622",
                             self.math + "::Floor", None)
        if mode == 4:
            return self.call(self.mode, 0x48 + delta, "060006A3" if self.single else "0600061E",
                             self.math + "::Ceiling", None)
        return self.invalid(False)

    def scaled(self, mode, special, invalid_digits):
        if invalid_digits:
            return self.invalid(True)
        events = self.magnitude(self.both, 15 if self.single else 16)
        if special:  # bge.un precedes the power table, the mode switch and mode validation.
            return events
        getter, span, index = (("060006B5", "2B00018A", "0A00015D") if self.single else
                               ("06000630", "2B0000B1", "0A000101"))
        base = 0x1B if self.single else 0x20
        create = self.call(getter, 5, "0600812F", "Runtime.CompilerServices.RuntimeHelpers::CreateSpan", None, span)
        events += self.call(self.both, base, getter, self.math + "::get_RoundPower10" + self.kind, create)
        add = self.call("06001CD9", 0x16, "06008364", "Runtime.CompilerServices.Unsafe::Add", None, "2B0004B3")
        events += self.call(self.both, base + 9, "06001CD9", "ReadOnlySpan`1::get_Item", add, index)
        events += self.call(self.both, base + 20, self.mode, self.math + "::Round", self.switch(mode),
                            throws=mode < 0)
        return events

    def children(self, route, raw=0, mode=0, special=False, invalid_digits=False):
        throws = invalid_digits or (mode < 0 and not special)
        if self.owner == self.kind:
            at = (0, 1, 2, 2, 3, 1)[route]
            label = self.math + ("::Truncate" if route == 5 else "::Round")
            nested = Graph(self.entry, self.math).children(route, raw, mode, special, invalid_digits)
            return self.call(TARGETS[self.kind][route], at, TARGETS[self.math][route], label, nested, throws=throws)
        if route == 1:
            return self.nearest(raw)
        if route == 2:
            body = self.scaled(0, special, invalid_digits)
            return self.call(self.digits, 3, self.both, self.math + "::Round", body, throws=throws)
        if route == 3:
            return self.switch(mode)
        if route == 4:
            return self.scaled(mode, special, invalid_digits)
        if route == 5:
            return self.split()
        raise ValueError(route)
