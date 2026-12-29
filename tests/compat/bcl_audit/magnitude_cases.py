"""Expected CoreLib frames for native_extrema.py --family magnitude (Windows x64 .NET 10.0.14)."""
from decimal_cases import CORE
from float_bits import INFINITY
from float_cases import TARGETS as BIT_CASTS
from minmax_cases import PAIRS


# Owner-specific MethodDefs. The old handlers alone do not identify a declaration.
ROOTS = {
    "D_Math_MaxMagnitude": ("06000670", "00001F0D"),
    "D_Math_MinMagnitude": ("0600067E", "0000200D"),
    "S_MathF_MaxMagnitude": ("060006BE", "00001F0C"),
    "S_MathF_MinMagnitude": ("060006C0", "0000200C"),
    "D_Double_MaxMagnitude": ("060012A1", "00001F0D"),
    "D_Double_MinMagnitude": ("060012A3", "0000200D"),
    "S_Single_MaxMagnitude": ("06001E29", "00001F0C"),
    "S_Single_MinMagnitude": ("06001E2B", "0000200C"),
    "D_Double_MaxMagnitudeNumber": ("060012A2", "0000460D"),
    "D_Double_MinMagnitudeNumber": ("060012A4", "0000470D"),
    "S_Single_MaxMagnitudeNumber": ("06001E2A", "0000460C"),
    "S_Single_MinMagnitudeNumber": ("06001E2C", "0000470C"),
}
# Add ordered unequal magnitudes in both directions and identical NaN payloads.
CASES = PAIRS + ("dp", "pd", "iP", "Pi", "Dz", "zD", "qq", "QQ", "ss", "SS")


def magnitude_children(entry, key, left, right):
    """Check the physical IL branches. Only the .NET oracle supplies return values."""
    tag, owner, op = key.split("_")
    single = tag == "S"
    kind, width = ("Single", 32) if single else ("Double", 64)
    root = ROOTS[key][0]
    events = []

    def call(parent, offset, token, name):
        return [entry, CORE, parent, offset, token, CORE, token, "System." + name]

    def bits(parent, offset, reverse=False, signed=False):
        if signed:
            token, spec = ("06000D4B", "2B000237") if single else ("06000D49", "2B000235")
            name = "BitConverter::" + kind + f"ToInt{width}Bits"
        else:
            alias = "Bits" + kind if reverse else kind + "Bits"
            _, _, method, token, _, _, spec = BIT_CASTS[alias]
            name = method.replace(".", "::")
        frame = call(parent, offset, token, name)
        return [frame + ["enter"], [entry, CORE, token, "IL_0001", spec, CORE, "06008369",
                                    "System.Runtime.CompilerServices.Unsafe::BitCast", "service"],
                frame + ["return"]]

    # Single/Double forward only the ordinary magnitude overloads to MathF/Math.
    bridge = None
    if owner == kind and not op.endswith("Number"):
        owner = "MathF" if single else "Math"
        forwarded = ROOTS[f"{tag}_{owner}_{op}"][0]
        bridge = call(root, "IL_0002", forwarded, owner + "::" + op)
        events.append(bridge + ["enter"])
        root = forwarded

    chain = [("Single", "06001E1C"), ("MathF", "060006B6"), ("Math", "06000638")] if single else [
        ("Double", "06001294"), ("Math", "06000637")]
    if owner != kind:
        chain = chain[1:]
    for offset in ("IL_0001", "IL_0008"):
        frames = []
        parent = root
        for cls, token in chain:
            frames.append(call(parent, offset, token, cls + "::Abs"))
            parent, offset = token, "IL_0001"
        events.extend(f + ["enter"] for f in frames)
        events.extend(bits(parent, "IL_0001"))
        events.extend(bits(parent, "IL_000C" if single else "IL_0010", reverse=True))
        events.extend(f + ["return"] for f in reversed(frames))

    # bgt.s/blt.s are ordered. NaN is unordered even against the same payload.
    mask = (1 << (width - 1)) - 1
    a, b = left & mask, right & mask
    ordered = max(a, b) <= INFINITY[width]
    jump = ordered and (a > b if op.startswith("Max") else a < b)
    if not jump:
        frame = call(root, "IL_0013", BIT_CASTS[kind + "NaN"][3], kind + "::IsNaN")
        events.extend([frame + ["enter"], frame + ["return"]])
    if ordered and a == b:
        token = "06001D97" if single else "0600120F"
        frame = call(root, "IL_0021", token, kind + "::IsNegative")
        events.append(frame + ["enter"])
        events.extend(bits(token, "IL_0001", signed=True))
        events.append(frame + ["return"])
    if bridge:
        events.append(bridge + ["return"])
    return events
