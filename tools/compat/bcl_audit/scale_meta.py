"""Reviewed .NET 10.0.14 win-x64 Decimal.Clamp closure, cross-checked against scan.jsonl.

This is an offline audit of one PE. MethodDefs and offsets must never drive VM execution.
The 0A MemberRef is closed by its TypeSpec. Unsafe.Add<!0> then inherits UInt32.
"""
from linked_events import require


CORE = "System.Private.CoreLib"
CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
MVID = "47f87616-cc44-40db-91db-a39140060003"
_DEC = f"valuetype [{CORE}]System.Decimal"
_CALC = "System.Decimal+DecCalc"
_COMPILER = "System.Runtime.CompilerServices."
_BMI = "System.Runtime.Intrinsics.X86.Bmi2+X64"
_SPAN = "System.ReadOnlySpan`1"
_TABLE = f"valuetype [{CORE}]{_SPAN}<UInt32>"
_IN = f"modreq([{CORE}]System.Runtime.InteropServices.InAttribute)"
_CLAMP = f"({_DEC},{_DEC},{_DEC})->{_DEC}"
_CMP = f"({_DEC}&,{_DEC}&)->Int32"
_REL = f"({_DEC},{_DEC})->Boolean"
_MUL = "(UInt64,UInt64,UInt64&)->UInt64"
_ROOTS = {"06000416", "06000653"}
# key = MethodDef, value = owner, member, IL bytes, calling convention, signature.
_IL = {
    "06000416": ("System.Decimal", "Clamp", 9, "00", _CLAMP),
    "06000653": ("System.Math", "Clamp", 40, "00", _CLAMP),
    "060003F1": ("System.Decimal", "op_LessThan", 13, "00", _REL),
    "060003F3": ("System.Decimal", "op_GreaterThan", 13, "00", _REL),
    "0600044B": ("System.Decimal", "get_High", 7, "20", "()->UInt32"),
    "0600044E": ("System.Decimal", "get_Low64", 7, "20", "()->UInt64"),
    "06000473": (_CALC, "VarDecCmp", 108, "00", _CMP),
    "06000474": (_CALC, "VarDecCmpSub", 201, "00", _CMP),
    "0600045C": (_CALC, "get_UInt32Powers10", 11, "00", "()->" + _TABLE),
    "06001CD9": (_SPAN, "get_Item", 28, "20", f"(Int32)->{_IN} !0&"),
    "0600063A": ("System.Math", "BigMul", 6, "00", "(UInt32,UInt32)->UInt64"),
    "0600063C": ("System.Math", "BigMul", 10, "00", "(UInt64,UInt32,UInt64&)->UInt64"),
    "0600063E": ("System.Math", "BigMul", 33, "00", _MUL),
    "06000699": ("System.Math", "<BigMul>g__SoftwareFallback|49_0", 75, "00", _MUL),
    "06000693": ("System.Math", "ThrowMinMaxException", 28, "10", "(!!0,!!0)->Void"),
    "060020DB": ("System.SR", "get_Argument_MinMaxValue", 11, "00", "()->String"),
    "06002449": ("System.ThrowHelper", "ThrowIndexOutOfRangeException", 6, "00", "()->Void"),
}
_VM = {
    "0600812F": (_COMPILER + "RuntimeHelpers", "CreateSpan", 35, "10",
                 f"(valuetype [{CORE}]System.RuntimeFieldHandle)->valuetype [{CORE}]{_SPAN}<!!0>"),
    "06008364": (_COMPILER + "Unsafe", "Add", 22, "10", "(!!0&,IntPtr)->!!0&"),
    "060077FE": (_BMI, "get_IsSupported", 6, "00", "()->Boolean"),
    "06001F56": ("System.SR", "GetResourceString", 25, "00", "(String)->String"),
    "06001F58": ("System.SR", "Format", 73, "00", "(String,Object,Object)->String"),
    "06000C87": ("System.ArgumentException", ".ctor", 19, "20", "(String)->Void"),
    "060015B8": ("System.IndexOutOfRangeException", ".ctor", 23, "20", "()->Void"),
}
_PRUNED = {"06007801": (_BMI, "MultiplyNoFlags", 9, "00", "(UInt64,UInt64,UInt64*)->UInt64")}
_INTRINSICS = {"06001CD9", "0600812F", "06008364"}
# These MethodSpecs occur at a single site each. Keep both open and closed signatures.
_SPECS = {
    "0600812F": ("2B0000AF", "UInt32", "UInt32"),
    "06008364": ("2B0004B3", "!0", "UInt32"),
    "06000693": ("2B000178", _DEC, "Decimal"),
}
# Every syntactic call, including the statically excluded hardware branch.
_SITES = {
    "06000416": {3: "06000653"},
    "06000653": {2: "060003F3", 11: "06000693", 18: "060003F1", 29: "060003F3"},
    "060003F1": {4: "06000473"},
    "060003F3": {4: "06000473"},
    "06000473": {1: "0600044E", 7: "0600044B", 17: "0600044E", 23: "0600044B",
                 47: "0600044E", 53: "0600044B", 102: "06000474"},
    "06000474": {22: "0600044E", 29: "0600044B", 36: "0600044E", 44: "0600044B",
                 86: "0600045C", 96: "06001CD9", 116: "0600063C", 128: "0600063A"},
    "0600045C": {5: "0600812F"},
    "06001CD9": {9: "06002449", 22: "06008364"},
    "0600063C": {4: "0600063E"},
    "0600063E": {0: "060077FE", 12: "06007801", 27: "06000699"},
    "06000693": {0: "060020DB", 17: "06001F58", 22: "06000C87"},
    "060020DB": {5: "06001F56"},
    "06002449": {0: "060015B8"},
}


def _definition(token, owner, name, size, cc, shape):
    parameters = shape[1:shape.index(")")]
    count = parameters.count(",") + int(bool(parameters))
    signature = f"cc={cc} arity={int(cc == '10')} required={count} {shape}"
    return owner, name, signature, token, "IL", "", token in _INTRINSICS, size, cc != "20"


DEFINITIONS = {t: _definition(t, *m) for t, m in (_IL | _VM | _PRUNED).items()}


def is_scale_root(method):
    return any(tuple(method[:3]) == DEFINITIONS[token][:3] for token in _ROOTS)


def _edge(token):
    if token == "06001CD9":
        return ("call", "0A0000FF", "", _TABLE, *DEFINITIONS[token][1:3])
    op = "newobj" if DEFINITIONS[token][1] == ".ctor" else "call"
    raw, instance, _ = _SPECS.get(token, (token, "", ""))
    return op, raw, instance, token


def check_graph(graph):
    require(graph.modules.get(CORE) == MVID, "wrong Decimal.Clamp image")
    for token, expected in DEFINITIONS.items():
        require(tuple(graph.methods.get((CORE, token), ())) == expected, f"wrong scale MethodDef {token}")
    span = DEFINITIONS["06001CD9"]
    require(graph.find(CORE, _SPAN, "method", *span[1:3]) == [(CORE, span[3])],
            "unresolved or ambiguous closed span getter")
    seen = {}
    for (module, token), offset, *edge in graph.calls:
        if module == CORE and token in _IL:
            require((token, offset) not in seen, "ambiguous Decimal.Clamp IL site")
            seen[token, offset] = tuple(edge)
    expected = {(t, offset): _edge(target) for t, sites in _SITES.items() for offset, target in sites.items()}
    require(seen == expected, "unexpected Decimal.Clamp graph, MemberRef or MethodSpec")

