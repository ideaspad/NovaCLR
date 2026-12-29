"""Exact .NET 10.0.14 win-x64 IL declarations for the mixed-to-managed root review.

All tokens are evidence identifiers within this pinned CoreLib. They are never runtime routing rules.
"""
from linked_events import require
from scale_meta import CORE, CORE_SHA, DEFINITIONS as SCALE_DEFS, MVID


# The equal-value branch of Math.Min/Max uses IsNegative. Its two signed
# conversions are nested-only in bcl-mixed. Phase 7 validates direct sites separately.
PREDICATES = {
    "0600120D": ("Double", "IsNaN", 8),
    "06001D95": ("Single", "IsNaN", 8),
    "0600120F": ("Double", "IsNegative", 11),
    "06001D97": ("Single", "IsNegative", 10),
}
CASTS = {
    "06000D49": ("DoubleToInt64Bits", "Double", "Int64", "2B000235"),
    "06000D4B": ("SingleToInt32Bits", "Single", "Int32", "2B000237"),
    "06000D4F": ("DoubleToUInt64Bits", "Double", "UInt64", "2B000239"),
    "06000D50": ("UInt64BitsToDouble", "UInt64", "Double", "2B00023A"),
    "06000D51": ("SingleToUInt32Bits", "Single", "UInt32", "2B00023B"),
    "06000D52": ("UInt32BitsToSingle", "UInt32", "Single", "2B00023C"),
}
EXTREMA = {
    # Owner, name, width, wrapper target. Math has two branching call sites.
    "06000665": ("Math", "Max", "Double", None),
    "0600066B": ("Math", "Max", "Single", None),
    "06000673": ("Math", "Min", "Double", None),
    "06000679": ("Math", "Min", "Single", None),
    "060006BD": ("MathF", "Max", "Single", "0600066B"),
    "060006BF": ("MathF", "Min", "Single", "06000679"),
    "0600128A": ("Double", "Max", "Double", "06000665"),
    "0600128D": ("Double", "Min", "Double", "06000673"),
    "06001E12": ("Single", "Max", "Single", "060006BD"),
    "06001E15": ("Single", "Min", "Single", "060006BF"),
}
BIGMUL = "0600063A"
BITCAST = "06008369"
NESTED_ONLY = frozenset(("0600120F", "06001D97", "06000D49", "06000D4B"))
ROOTS = frozenset(EXTREMA) | {"0600120D", "06001D95", "06000D4F", "06000D50", "06000D51", "06000D52", BIGMUL}


def _declaration(token, owner, method, arguments, result, size, intrinsic):
    sig = f"cc=00 arity=0 required={len(arguments)} ({','.join(arguments)})->{result}"
    return "System." + owner, method, sig, token, "IL", "", intrinsic, size, True


def _policy():
    methods = {BIGMUL: SCALE_DEFS[BIGMUL]}
    sites = {}

    def call(token, offset, target, raw=None, spec=""):
        sites[token, offset] = "call", raw or target, spec, target

    for token, (owner, name, width, wrapper) in EXTREMA.items():
        methods[token] = _declaration(token, owner, name, [width, width], width, 8 if wrapper else 34, True)
        if wrapper:
            call(token, 2, wrapper)
        else:
            call(token, 5, "0600120D" if width == "Double" else "06001D95")
            call(token, 23, "0600120F" if width == "Double" else "06001D97")
    for token, (width, name, size) in PREDICATES.items():
        methods[token] = _declaration(token, width, name, [width], "Boolean", size, False)
        if name == "IsNegative":
            call(token, 1, "06000D49" if width == "Double" else "06000D4B")
    for token, (name, src, dst, raw) in CASTS.items():
        methods[token] = _declaration(token, "BitConverter", name, [src], dst, 7, True)
        call(token, 1, BITCAST, raw, f"{src},{dst}")
    methods[BITCAST] = ("System.Runtime.CompilerServices.Unsafe", "BitCast",
                        "cc=10 arity=2 required=1 (!!0)->!!1", BITCAST, "IL", "", True, 66, True)
    return methods, sites


DEFINITIONS, SITES = _policy()


def is_mixed_root(method):
    token = method[3]
    return token in ROOTS and tuple(method[:3]) == DEFINITIONS[token][:3]


def check_graph(graph, core_sha):
    require(core_sha == CORE_SHA and graph.modules.get(CORE) == MVID, "wrong mixed CoreLib identity")
    for token, expected in DEFINITIONS.items():
        require(tuple(graph.methods.get((CORE, token), ())) == expected, f"wrong mixed MethodDef {token}")
    seen = {}
    for (module, token), offset, *edge in graph.calls:
        # The existing Unsafe.BitCast service ends inspection at its boundary.
        if module == CORE and token in DEFINITIONS and token != BITCAST:
            require((token, offset) not in seen, "ambiguous mixed IL call site")
            seen[token, offset] = tuple(edge)
    require(seen == SITES, "wrong mixed IL call, overload or closed MethodSpec")
