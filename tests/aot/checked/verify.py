"""Run in an x64 developer shell with source root, AOT tools dir, novaclr.lib and fresh output dir."""
from pathlib import Path
import hashlib
import os
import shutil
import subprocess
import sys

root, tools, lib, out = (Path(arg).resolve() for arg in sys.argv[1:])
here = Path(__file__).resolve().parent
sys.path.insert(0, str(root / "tests/aot"))
import wasm

out.mkdir(parents=True)
os.environ.update(TEMP=str(out), TMP=str(out), EMCC_CORES="1", BINARYEN_CORES="1")


def run(*args):
    print(subprocess.list2cmdline(args), flush=True)
    result = subprocess.run(args, cwd=out, stdout=subprocess.PIPE,
                          timeout=600)
    if result.returncode:
        print(result.stdout.decode("utf-8", "replace"))
        result.check_returncode()
    return result.stdout.decode("utf-8", "replace").splitlines()


# Use unique C# 14 instruction sequences and preserve IL offsets. No other
# method is modified. Refuse an unexpected compiler shape or a duplicate.
def remove_casts(dll, helpers):
    data = bytearray(dll.read_bytes())

    def replace(sequence, offset):
        if data.count(sequence) != 1:
            raise ValueError(("ambiguous boundary probe", sequence.hex()))
        data[data.index(sequence) + offset] = 0  # nop

    for suffix, cast in (("I1", 0x67), ("U1", 0xd2), ("I2", 0x68), ("U2", 0xd1)):
        token = int(helpers["Fold" + suffix], 16).to_bytes(4, "little")
        # ldarg.0, conv.*, ldarg.1, call Fold*, ret
        replace(bytes([2, cast, 3, 0x28]) + token + b"\x2a", 1)
        # ldarg.0, ldc.i4.1, shr, ldarg.1, xor, conv.*, ret
        replace(bytes([2, 0x17, 0x63, 3, 0x61, cast, 0x2a]), 5)
    # ldarg.0, ldarg.1, add, conv.i1, starg.s 0
    replace(bytes([2, 3, 0x58, 0x67, 0x10, 0]), 3)
    token = int(helpers["FoldChar"], 16).to_bytes(4, "little")
    replace(bytes([2, 0xd1, 3, 0x28]) + token + b"\x2a", 1)
    replace(bytes.fromhex("0218630361D12A"), 5)  # shr by 2, xor, conv.u2, ret
    # Omit the explicit conv.u2 before each Char store in LoopUnits.
    replace(bytes.fromhex("02D10A0316FE040B"), 1)
    replace(bytes.fromhex("172B011558D10A0716FE01"), 5)
    # KeepValue computes (long)x + ZeroByte((byte)y). Duplicate the
    # original I8, narrow only the copy for the call and pop its widened
    # zero result instead of adding it. The live I8 spans another frame.
    zero = int(helpers["ZeroByte"], 16).to_bytes(4, "little")
    shape = b"\x02\x6e\x03\xd2\x28" + zero + b"\x6e\xd6\xb6\x2a"
    if data.count(shape) != 1:
        raise ValueError("ambiguous live I8 probe")
    start = data.index(shape)
    data[start + 2] = 0x25  # dup
    data[start + 10] = 0x26  # pop
    dll.write_bytes(data)


def raw_flags(dll, helpers):
    # Replace comparisons with nop, preserving the number and types of
    # stack operands at each boundary. No altered byte moves a call site.
    data = bytearray(dll.read_bytes())

    def clear(pattern, *spans):
        if data.count(pattern) != 1:
            raise ValueError(("ambiguous Boolean probe", pattern.hex(), data.count(pattern)))
        start = data.index(pattern)
        for offset, count in spans:
            data[start + offset:start + offset + count] = bytes(count)

    reader = int(helpers["BoolArg"], 16).to_bytes(4, "little")
    writer = int(helpers["FlagValue"], 16).to_bytes(4, "little")
    # Keep ldarg.0 in RawInput and expose it directly in BoolArg.
    clear(b"\x02\x03\xfe\x02\x28" + reader + b"\x2a", (1, 3))
    clear(bytes.fromhex("16 02 16 FE03 2A"), (2, 3))  # tiny header, body
    # FlagValue returns the XOR. Observe the returned I4 without cgt.un.
    clear(bytes.fromhex("020361 2045230100 FE01 2A"), (3, 7))
    clear(b"\x02\x03\x28" + writer + b"\x16\xfe\x03\x2a", (7, 3))
    # Store raw x instead of the comparison, then read the storage directly.
    clear(bytes.fromhex("042C0A03 2032540600FE01 100002 16FE03 2A"), (4, 7), (14, 3))
    clear(bytes.fromhex("02 20CDAB0100FE01 0A160B2B090316FE030A0717580B0703175F32F106 16FE03 2A"),
          (1, 7), (29, 3))
    dll.write_bytes(data)


shutil.copyfile(here / "Checked.cs.in", out / "Checked.cs")
shutil.copyfile(here / "Checked.csproj", out / "Checked.csproj")
run("dotnet", "build", "Checked.csproj", "-c", "Release", "-m:1",
    "--disable-build-servers", "-p:NuGetAudit=false")
dll = out / "bin/Release/net10.0/Checked.dll"
before = run("dotnet", "--fx-version", "10.0.14", dll)
helpers = {row.split()[2]: row.split()[1] for row in before if row.startswith("helper ")}
if len(helpers) != 138:
    raise ValueError("incomplete helper token list")
shutil.copyfile(dll, out / "original.dll")
remove_casts(dll, helpers)
after = run("dotnet", "--fx-version", "10.0.14", dll)
if before != after:
    raise ValueError("narrow boundary changed .NET results")
# Raw probes intentionally change the input or return bits. Compare both
# images against .NET and require that no other row, including a helper
# shared with an ordinary Boolean call, changes.
raw_names = {"RawInput", "RawReturn", "RawStore", "RawLocal", "RawBranch"}
shutil.copyfile(dll, out / "canonical.dll")
raw_flags(dll, helpers)
raw = run("dotnet", "--fx-version", "10.0.14", dll)
changed = set()
for previous, current in zip(after, raw, strict=True):
    if previous != current:
        if previous.split()[:4] != current.split()[:4]:
            raise ValueError(("raw probe identity changed", previous, current))
        changed.add(current.split()[1])
if changed != raw_names:
    raise ValueError(("unexpected Boolean probe coverage", changed))
(out / "canonical.txt").write_text("\n".join(after) + "\n", encoding="ascii")
rows = [row for row in raw if not row.startswith("helper ")]
word32 = run("dotnet", "--fx-version", "10.0.14", dll, "word32")
rows32 = [row for row in word32 if not row.startswith("helper ")]
(out / "reference32.txt").write_text("\n".join(rows32) + "\n", encoding="ascii")
(out / "reference.txt").write_text("\n".join(rows) + "\n", encoding="ascii")


def arguments(size):
    return list(dict.fromkeys(" ".join(row.split()[2:4]) for row in rows
                              if row.split()[1].startswith("Observe") == size))


pairs = arguments(False)
size_pairs = arguments(True)
methods = {row.split()[1]: row.split()[0] for row in rows}
tokens = [*methods.values(), *helpers.values()]
if (len(pairs) != 34 or len(size_pairs) != 66 or size_pairs[:34] != pairs or
        len(set(tokens)) != 306 or len(rows) != 6128):
    raise ValueError("incomplete oracle")
(out / "pairs.txt").write_text("\n".join(pairs) + "\n", encoding="ascii")
(out / "size-pairs.txt").write_text("\n".join(size_pairs) + "\n", encoding="ascii")
chains = {
    "Chain": ("Mul", "Add"),
    "ChainU": ("MulU", "AddU"),
    "AddThenNarrow": ("Add", "IntToSByte"),
    "AddThenNarrowU": ("AddU", "UIntToByte"),
}
branches = {-1: "Sub", 0: "IntToSByte", 1: "AddThenNarrow", 2: "ChainU", 3: "UnsignedLoop"}
bounds = {
    "LoopSByte": (-128, 127), "LoopByte": (0, 255),
    "LoopInt16": (-32768, 32767), "LoopUInt16": (0, 65535),
}


internal = {
    "CallUnsignedFlag": ("IsWithin",), "CallPack": ("Pack",),
    "CallUnsignedChar": ("NarrowChar",), "CallMask": ("Mask",),
    "CallSignedByte": ("WidenByte",), "CallCodeUnit": ("CombineChar",),
    "CallUnsignedShort": ("CombineShort",), "CallUnsignedByte": ("NarrowByte",),
    "CallUnsignedInt": ("ToSigned",),
    "CallBool": ("BoolArg",), "CallChar": ("AddChar",), "CallUnits": ("UpperHalf", "Pick"),
    "PassChar": ("FoldChar",), "RawInput": ("BoolArg",), "RawReturn": ("FlagValue",),
    "RawStore": ("StoreFlag",), "RawBranch": ("FlagValue", "Pick"),
    "CallI1": ("AddI1",), "CallU1": ("AddU1",), "CallI2": ("AddI2",), "CallU2": ("AddU2",),
    "CallMixed": ("MixedArgs",), "CallStore": ("Store",), "CallStack": ("EchoU2", "EchoI1"),
    "PassI1": ("FoldI1",), "PassU1": ("FoldU1",), "PassI2": ("FoldI2",), "PassU2": ("FoldU2",),
}
for name in methods:
    if name.startswith("Via"):
        internal[name] = (name[3:],)
    elif name.startswith(("Through", "Compose", "Observe")):
        internal[name] = (name[7:],)
internal["ComposeCallLive"] = ("CallLive", "ZeroByte")
internal["ThroughKeepValue"] = ("KeepValue", "ZeroByte")


def call_path(name, x, y, outcome):
    # Only predict entry order. Results and exception leaves come from .NET.
    yield methods[name]
    if name in internal:
        for helper in internal[name]:
            yield helpers[helper]
    elif name == "CallUnsignedChain":
        yield helpers["AddWords"]
        if not outcome.endswith("@AddWords"):
            yield helpers["NarrowChar"]
    elif name == "Select":
        yield from call_path(branches.get(y, "Mul"), x, y, outcome)
    elif name == "SelectNarrow":
        child = "LoopSByte" if x < 0 else "LoopUInt16"
        yield from call_path(child, x, y, outcome)
        if not outcome.endswith(("@" + child, "@Add")):
            yield methods["IntToSByte"]
    elif name in chains:
        first, second = chains[name]
        yield methods[first]
        if not outcome.endswith("@" + first):
            yield methods[second]
    elif name == "UnsignedLoop":
        if not outcome.endswith("@UnsignedLoop"):
            yield methods["UIntToInt32"]
    elif name == "Repeat" or name in bounds:
        low, high = bounds.get(name, (-(1 << 31), (1 << 31) - 1))
        # A failed initial cast skips all calls. After a failed add or cast
        # the next iteration must never start, even with rounds remaining.
        value = x
        for _ in range(y & 3):
            if not low <= value <= high:
                return
            yield methods["Add"]
            value += x if name == "Repeat" else y
        if name == "Repeat" and low <= value <= high:
            yield methods["IntToInt16"]


def expected(row):
    token, name, x, y, outcome = row.split()
    visits = call_path(name, int(x), int(y), outcome)
    return f"{row} {','.join(visits)}"


def verify(target, lines, reference):
    (out / (target + ".txt")).write_text("\n".join(lines) + "\n", encoding="ascii")
    for want, got in zip(map(expected, reference), lines, strict=True):
        if want != got.rsplit(" ", 2)[0]:
            raise ValueError((target, want, got))
    print(target, "PASS", len(lines), "overflows", sum("System.OverflowException@" in line for line in lines),
          "zero divisors", sum("System.DivideByZeroException@" in line for line in lines))


for target in ("native", "wasm32"):
    run(tools / "novaclr_aotc.exe", dll, target + ".cpp", target, *tokens)
# Only the package header is target-specific. An x64 generator must keep
# sizeof in the emitted body so that the target compiler supplies its value.
native_source = (out / "native.cpp").read_text(encoding="utf-8")
wasm_source = (out / "wasm32.cpp").read_text(encoding="utf-8")
if (native_source.count("static_cast<int32_t>(sizeof(void*))") != 15 or
        native_source.count('"x64-windows", 64') != 1 or
        native_source.replace('"x64-windows", 64', '"wasm32-emscripten", 32') != wasm_source):
    raise ValueError("target-specific lowering leaked into the scalar body")
host = here / "checked.cpp"
print(run("cl", "/nologo", "/std:c++17", "/utf-8", "/W4", "/WX", "/O2", "/EHsc", "/MD", "/bigobj",
          "/I" + str(root / "src"), host, "native.cpp", tools / "novaclr_aot_bridge.lib",
          lib, "/Fecheck.exe"))
native = run(out / "check.exe", dll)
verify("native", native, rows)


def pack(part):
    name = f"Microsoft.NET.Runtime.Emscripten.3.1.56.{part}.win-x64"
    return Path(os.environ["ProgramFiles"]) / "dotnet/packs" / name / "10.0.14/tools"


sdk = pack("Sdk")
node = shutil.which("node")
os.environ.update(DOTNET_EMSCRIPTEN_LLVM_ROOT=str(sdk / "bin"),
                  DOTNET_EMSCRIPTEN_BINARYEN_ROOT=str(sdk), DOTNET_EMSCRIPTEN_NODE_JS=node,
                  EM_CACHE=str(pack("Cache") / "emscripten/cache"))
sources = [root / p for p in wasm.SOURCES if p != "tests/aot/bridge_test.cpp"]
run(pack("Python") / "python.exe", sdk / "emscripten/em++.py", "-std=c++17", "-fexceptions",
    "-O2", "-Wall", "-Wextra", "-Werror", "-I", root / "src", "-sENVIRONMENT=node",
    "-sSTACK_OVERFLOW_CHECK=2", "-sALLOW_MEMORY_GROWTH", "--embed-file", f"{dll}@/Checked.dll", "--embed-file",
    "pairs.txt@/pairs.txt", "--embed-file", "size-pairs.txt@/size-pairs.txt",
    *sources, host, "wasm32.cpp", "-o", "check.js")
web = run(node, "check.js", "/Checked.dll")
verify("wasm32", web, rows32)
# Keep all common results, visits, offsets and step counts identical. For
# high-bit inputs only, verify the exact instruction at which width matters.
# The pair is the failing IL offset on x64 / Wasm32 (None means success).
width = {"ViaCheckNative": (None, 1), "ViaSignNative": (2, None),
         "ViaRecastNative": (2, None), "ViaChainNative": (2, 1),
         "ViaFoldNative": (2, 1), "ViaRecheckNative": (None, 2)}


def chain_width(name, x, y):
    # Offsets on x64 and Wasm32, for cases where the native widths diverge.
    if x < 0:
        if name in {"WideChain", "UnsignedChain", "Echo"}:
            return 3, 2
        if name in {"SignChain", "RewrapChain"}:
            return 3, None
        if name == "ViaNativeUnsigned":
            return 2, 3
    if x < 0 or y < 0:
        if name == "JoinNative":
            return 10, 9 if (x & 0xffffffff) < (y & 0xffffffff) else 5
        if name == "JoinChain":
            return 11, 10
    if name == "Cross" and (x < 0) == (y < 0):
        return None, 12
    return None


def check_chain(trace, name, x, y, expected_offset):
    if "@" not in trace[4]:
        if expected_offset is not None:
            raise ValueError(("missing wide overflow", trace))
        return
    if expected_offset is None:
        raise ValueError(("unexpected wide overflow", trace))
    offset = int(trace[7])
    steps = offset + 3
    if name.startswith("Join"):
        taken = x < 0 if name == "JoinWidth" else (x & 0xffffffff) < (y & 0xffffffff)
        steps = 8 if offset in (5, 9) else offset - int(taken)
    elif name == "Cross":
        steps = 10 if y < 0 else 12
    elif name == "KeepValue":
        steps = 13
    if offset != expected_offset or int(trace[6]) != steps:
        raise ValueError(("wrong wide step", trace, expected_offset, steps))


def common_offset(name, x):
    if name == "KeepValue" or name == "JoinChain":
        return 11
    if name.startswith("Join"):
        return 10
    if x < 0:
        if name in {"CheckedChain", "DropI64"}:
            return 1
        if name in {"SignedChain", "CheckU64", "DropU64", "EchoUnsigned", "UnsignedAfterNative"}:
            return 2
    return 3


# IL offsets and charged steps include the two argument loads and call
# in each wrapper. The exact exception type, leaf, and returned bits come
# from .NET. Verify which operation failed independently of the backend.
def compose_failure(name, x, y, word32):
    if name in {"AddWide", "SubWide", "MulWide", "NarrowProduct", "AndWide", "RoundTrip"}:
        return 5, 9
    if name in {"TrapAdd", "TrapSubtract", "TrapMul", "TrapMulU"}:
        return 7, 10
    if name in {"DivideWide", "ModuloWide", "DivideWideU", "ModuloWideU"}:
        if y == 0 or (not name.endswith("U") and x == -(1 << 31) and y == -1):
            return 7, 10
        return 8, 11
    if name in {"NativeDivide", "NativeModulo", "NativeDivideU", "NativeModuloU", "TrapSubU"}:
        return 4, 8
    if name in {"XorWide", "NativeProject"}:
        return 6, 10
    if name == "RecastWide":
        return (5, 9) if x * y < 0 else (6, 10)
    if name == "NativeRecast":
        return (5, 9) if word32 else (6, 10)
    if name in {"NativeAdd", "NativeSub", "NativeChainSum", "NativeOne", "NativeMul"}:
        if name == "NativeMul":
            overflow = (x & 0xffffffff) * (y & 0xffffffff) > 0xffffffff
        else:
            total = x + (1 if name == "NativeOne" else -y if name == "NativeSub" else y)
            overflow = not -(1 << 31) <= total < (1 << 31)
        if word32 and overflow:
            return 4, 8
        return (6, 10) if name == "NativeChainSum" else (5, 9)
    return {"OrWide": (8, 11), "CarryJoin": (16, 13), "TrapAddU": (10, 12),
            "CallLive": (14, 15)}[name]


def check_composition(trace, word32):
    name, x, y = trace[1][7:], int(trace[2]), int(trace[3])
    if "@" in trace[4]:
        want = compose_failure(name, x, y, word32)
        if (int(trace[7]), int(trace[6])) != want:
            raise ValueError(("wrong arithmetic failure", trace, want))
    elif int(trace[7]) != 0:
        raise ValueError(("unexpected success offset", trace))


# These counts include the wrapper's two loads, call and successful ret.
# The oracle supplies result bits or the failing leaf. Check the first
# failing instruction independently, including the six-byte sizeof.
def check_size(trace, size):
    name, x, y = trace[1][7:], int(trace[2]), int(trace[3])
    steps = {
        "SizeSigned": 6, "SizeUnsigned": 6, "NativeOr33": 19, "MaskedLeft": 16,
        "MaskedRight": 16, "MaskedLogical": 16, "NarrowLeft": 16, "NarrowLogical": 16,
        "NarrowOr": 19, "NarrowSize": 9, "SelectSize": 10 if x < y else 11,
        "SizeToNative": 11, "SizeToLong": 18,
    }[name]
    offset = 0
    if "@" in trace[4]:
        if name in {"NarrowLeft", "NarrowLogical"}:
            offset, steps = 15, 14
        elif name == "NarrowOr":
            offset, steps = (1, 5) if x < 0 else (23, 17)
        elif name == "NarrowSize":
            offset, steps = (7, 6) if x + size >= 1 << 31 else (8, 7)
        elif name == "SizeToNative":
            offset, steps = (10, 9) if size == 8 else (1, 5) if x < 0 else (9, 8)
        else:
            raise ValueError(("unexpected sizeof exception", trace))
    if (int(trace[7]), int(trace[6])) != (offset, steps):
        raise ValueError(("wrong sizeof instruction", trace, offset, steps))


size_differences = {}
# New methods keep all their original C# instructions. Only an explicit
# native-width expression may differ between targets. Verify its independent
# Word32 result above and compare every matching trace below.
composition_differences = 0
differences = 0
for left, right in zip(native, web, strict=True):
    a, b = left.split(), right.split()
    if a[:4] != b[:4] or a[5] != b[5]:
        raise ValueError(("entry or call path changed", left, right))
    if a[1].startswith("Observe"):
        check_size(a, 8)
        check_size(b, 4)
        name = a[1][7:]
        size_differences[name] = size_differences.get(name, 0) + (left != right)
    elif a[1].startswith("Compose"):
        check_composition(a, False)
        check_composition(b, True)
        if left != right:
            if not a[1].startswith("ComposeNative"):
                raise ValueError(("fixed width trace changed", left, right))
            if a[4] == b[4] and "@" not in a[4]:
                raise ValueError(("success trace changed", left, right))
            composition_differences += 1
    elif a[1].startswith("Through"):
        name, x, y = a[1][7:], int(a[2]), int(a[3])
        offsets = chain_width(name, x, y)
        if offsets is None:
            if left != right:
                raise ValueError(("unexpected wide difference", left, right))
            if "@" in a[4]:
                check_chain(a, name, x, y, common_offset(name, x))
        else:
            for trace, offset in zip((a, b), offsets, strict=True):
                check_chain(trace, name, x, y, offset)
            differences += 1
    elif a[1] in width and int(a[2]) < 0:
        for trace, offset in zip((a, b), width[a[1]], strict=True):
            if ("@" in trace[4]) != (offset is not None):
                raise ValueError(("unexpected conversion result", trace))
            if offset is not None and (int(trace[7]) != offset or int(trace[6]) != offset + 3):
                raise ValueError(("wrong conversion step", trace))
        differences += 1
    elif a[1].startswith("Via") and "@" in a[4]:
        first = {"ViaCheckedWide", "ViaProjectWide", "ViaNarrowWide", "ViaUnsignedNative"}
        offset = 1 if a[1] in first and int(a[2]) < 0 else 2
        if left != right or int(a[7]) != offset or int(a[6]) != offset + 3:
            raise ValueError(("wrong conversion location", left, right))
    elif left != right:
        raise ValueError(("platform trace mismatch", left, right))
if differences != 189 or composition_differences != 102:
    raise ValueError(("missing native-width cases", differences, composition_differences))
expected_sizes = {
    "SizeSigned": 66, "SizeUnsigned": 66, "NativeOr33": 47, "MaskedLeft": 15,
    "MaskedRight": 2, "MaskedLogical": 12, "NarrowLeft": 21, "NarrowLogical": 19,
    "NarrowOr": 30, "NarrowSize": 38, "SelectSize": 66, "SizeToNative": 66, "SizeToLong": 66,
}
if size_differences != expected_sizes:
    raise ValueError(("wrong target-size differences", size_differences))
print("sizeof differences", sum(size_differences.values()))
print("native-width differences", differences, "composition differences", composition_differences)
for path in (dll, lib, tools / "novaclr_aotc.exe", out / "check.wasm", out / "native.txt", out / "wasm32.txt"):
    print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
