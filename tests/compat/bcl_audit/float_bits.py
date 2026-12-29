"""Integer-only checks for the binary32 and binary64 observer inputs and results."""
from migration import require


INFINITY = {32: 0x7F800000, 64: 0x7FF0000000000000}


def check_patterns(width, values, count):
    """Check the actual bit classes before generating both wrappers and reference answers."""
    require(len(values) == len(set(values)) == count, f"binary{width} pattern inventory")
    sign = 1 << (width - 1)
    infinity = INFINITY[width]
    quiet = 1 << (22 if width == 32 else 51)
    seen = set()
    for bits in values:
        require(0 <= bits < sign * 2, f"binary{width} pattern out of range")
        magnitude = bits & (sign - 1)
        if not magnitude:
            kind = "zero"
        elif magnitude < quiet * 2:
            kind = "subnormal"
        elif magnitude < infinity:
            kind = "normal"
        elif magnitude == infinity:
            kind = "infinity"
        elif magnitude == infinity + quiet:
            # A canonical quiet NaN cannot exercise preservation of a nonzero payload.
            continue
        else:
            kind = "qNaN" if magnitude & quiet else "sNaN"
        seen.add(("-" if bits & sign else "+") + kind)
    for prefix in ("+", "-"):
        for kind in ("zero", "subnormal", "normal", "infinity", "qNaN", "sNaN"):
            require(prefix + kind in seen, f"binary{width} missing {prefix}{kind}")


def minmax_bits(width, operation, left, right):
    """The first NaN wins with its original payload. Signed zero sorts as -0 < +0."""
    sign = 1 << (width - 1)
    for bits in (left, right):
        if (bits & (sign - 1)) > INFINITY[width]:
            return bits

    def order(bits):
        # Larger negative magnitudes sort earlier. Keep the original words intact.
        return ~bits if bits & sign else bits

    return {"Min": min, "Max": max}[operation](left, right, key=order)
