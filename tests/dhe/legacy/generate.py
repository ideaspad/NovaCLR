"""Build a test-only direct-call backend from the verified TASK-008 BASE output."""

from pathlib import Path
import re
import sys


ENTRY = re.compile(r"static int32_t entry_(\d+)\(interp::Frame& f\) \{\n(.*?)\n\}", re.S)
METHOD = re.compile(r"^        \{(\d+), [^\n]+, (\d+), (\d+), \{\n(.*?)^        \}, entry_\1\},", re.M | re.S)
CALL = re.compile(r"f\.call\((\d+)\)")


def fold_prefix(functions: dict[str, str], caller: str, callee: str) -> None:
    """Specialize the straight-line caller and callee prefixes, keeping all steps.

    Only the pure register assignments enter constant evaluation. The ignored
    caller argument cannot appear in the expression. Reject any other shape.
    """
    def split(token):
        prior, call, after = re.split(
            r"(^    if \(auto s = legacy_\d+\(f, local\[\d+\], local\[\d+\]\)\) return s;)",
            functions[token], flags=re.M)
        prelude, *lines = prior.splitlines()
        if prelude.strip() != f"++hits_{token};":
            raise ValueError("missing counter")
        steps, assignments = [], []
        for line in lines:
            if re.fullmatch(r"    if \(!f.step\(\d+\)\) return 7;", line):
                steps.append(line)
            elif re.fullmatch(r"    (?:int32_t local\[\d+\]\{argument\}|local\[\d+\] = [^;]+);", line):
                assignments.append(line)
            else:
                raise ValueError(f"unsupported prefix: {line}")
        return prelude, steps, assignments, call, after

    count, steps, loads, call, suffix = split(caller)
    nested, more_steps, ops, leaf, tail = split(callee)
    if not re.fullmatch(rf"    if \(auto s = legacy_{callee}\(f, local\[1\], local\[1\]\)\) return s;", call):
        raise ValueError("unexpected intermediate call")
    if not re.fullmatch(r"\n    if \(!f.step\(\d+\)\) return 7;\n    result = local\[1\];\n    return 0;\n", tail):
        raise ValueError("expected forwarding return")
    if not re.fullmatch(r"    local\[1\] = interp::signed_bits\(\d+u\);", loads[1]) or len(loads) != 2:
        raise ValueError("expected constant caller")
    if not leaf.endswith("(f, local[1], local[1])) return s;"):
        raise ValueError("unexpected leaf call")
    expression = [loads[1].replace("local[1]", "constexpr int32_t input")]
    expression += [line.replace("{argument}", "{input}") for line in ops]
    functions[caller] = "\n".join([
        count, loads[0], *steps, nested, *more_steps,
        "    constexpr int32_t folded = [] {",
        *("    " + line.replace("local", "temporary") for line in expression),
        "        return temporary[1];", "    }();",
        leaf.replace("(f, local[1],", "(f, folded,"),
        tail.splitlines()[1] + suffix])


def generate(source: str, mode: str) -> str:
    # Restrict the fixture to single-argument straight-line scalar entries.
    # Keep the emitted arithmetic, registers and budget checks verbatim.
    entries = dict(ENTRY.findall(source))
    methods = METHOD.findall(source)
    if mode not in ("direct", "inline", "folded"):
        raise ValueError("expected direct, inline or folded")
    if len(entries) != 4 or len(methods) != 4 or source.count("}, true};") != 1:
        raise ValueError("review changed scalar generator output")
    generated = [source[:source.index("static int32_t entry_")]]
    folded = mode == "folded"
    if not folded:
        # The direct entry itself is also the address in the verified table.
        # This lets Frame::call_direct validate the slot before entering it.
        generated.append("""#if defined(_MSC_VER)
#define LEGACY_INLINE __declspec(dllexport) __forceinline
#define LEGACY_NOINLINE __declspec(dllexport) __declspec(noinline)
#else
#define LEGACY_INLINE __attribute__((used, visibility("default"), always_inline))
#define LEGACY_NOINLINE __attribute__((used, visibility("default"), noinline))
#endif
""")
    wrappers = []
    callers = set()
    callees = set()
    functions = {}
    for token, argc, registers, code in methods:
        if argc != "1" or "goto " in entries[token]:
            raise ValueError("unsupported legacy fixture shape")
        # A suffix word can be required for every normal evaluation slot.
        # Refuse an unbounded direct stack allocation before emitting C++.
        if not folded and 2 * int(registers) > 16:
            raise ValueError("direct frame exceeds the small activation limit")
        # A folded leaf must not use paired high slots or a throwing helper.
        if folded and ("; f.regs[" in entries[token] or not re.fullmatch(
                r"(?:    (?:auto\* trace|if \(trace|if \(!f\.step|if \(auto s = f\.call|"
                r"f\.regs|f\.value|return 0;)[^\n]*\n?)+", entries[token])):
            raise ValueError("only pure scalar expressions can be folded")
        instructions = code.splitlines()
        trace, logic = entries[token].split("    if (!f.step", 1)
        logic = "    if (!f.step" + logic

        def lower(match):
            raw = instructions[int(match[1])]
            fields = re.fullmatch(
                r"\s*\{static_cast<ir::Op>\(\d+\), (\d+), (\d+), (\d+), 1, \d+, (\d+)u\},", raw)
            if not fields:
                raise ValueError("unexpected call site")
            _, dst, arg, target = fields.groups()
            callers.add(token)
            callees.add(target)
            if target not in entries:
                raise ValueError("missing direct entry")
            if not folded:
                return f"f.call_direct<legacy_{target}>({match[1]})"
            return f"legacy_{target}(f, local[{arg}], local[{dst}])"

        if not folded:
            # Preserve f.regs and the matching Frame for every generated helper.
            functions[token] = f"    ++hits_{token};\n" + CALL.sub(lower, entries[token])
            if "f.call(" in functions[token]:
                raise ValueError("unconverted stable call")
            continue
        logic = CALL.sub(lower, logic).replace("f.regs", "local").replace("f.value", "result")
        if "f.call" in logic:
            raise ValueError("unconverted stable call")
        functions[token] = (
            f"    ++hits_{token};\n"
            f"    int32_t local[{registers}]{{argument}};\n{logic}\n")
        wrappers.append(
            f"static int32_t entry_{token}(interp::Frame& f) {{\n{trace}"
            f"    return legacy_{token}(f, f.regs[0], f.value);\n}}\n")
    if len(callers & callees) != 1 or len(callers) != 2 or len(callees) != 2:
        raise ValueError("expected a three-method chain")
    if folded:
        fold_prefix(functions, next(iter(callers - callees)), next(iter(callers & callees)))
    for token, logic in reversed(functions.items()):
        # BASE is in caller-before-callee order. A drift will fail compilation.
        if not folded:
            hint = "LEGACY_INLINE" if mode == "inline" and token in callers & callees else "LEGACY_NOINLINE"
            generated.append(
                f"static uint32_t hits_{token};\n"
                f'extern "C" {hint} int32_t legacy_{token}(interp::Frame& f) {{\n{logic}\n}}\n')
            continue
        annotation = "__declspec(noinline)"
        generated.append(
            f"static uint32_t hits_{token};\n"
            f'extern "C" __declspec(dllexport) {annotation} int32_t legacy_{token}('
            f"interp::Frame& f, int32_t argument, int32_t& result) {{\n{logic}}}\n")
    generated.append("uint32_t legacy_hits(uint32_t token) {\n    switch (token) {")
    generated.extend(f"    case {t}: return hits_{t};" for t in functions)
    generated.append("    default: return 0;\n    }\n}\n")
    generated.extend(wrappers)
    manifest = source[source.index("const Package& generated()"):]
    if not folded:
        manifest = manifest.replace("}, entry_", "}, legacy_")
    generated.append(manifest.replace("}, true};", "}, false};"))
    return "\n".join(generated)


if __name__ == "__main__":
    original, destination, mode = sys.argv[1:]
    text = generate(Path(original).read_text(encoding="utf-8"), mode)
    Path(destination).write_text(text, encoding="utf-8")
