"""Exercise rejection paths on a successful verify_wasm.py output, in memory.

python -B tests/aot/wide_locals/check_rejections.py OUTPUT_DIR
The input DLL, generated code, traces and disassembly are never rewritten.
"""

from pathlib import Path
import re
import sys

from verify_wasm import validate_trace, wasm


def reject(label, reason, action, *args):
    try:
        action(*args)
    except ValueError as error:
        if reason not in str(error):
            raise
        print("REJECT", label, "-", reason)
        return
    raise AssertionError(f"accepted {label}")


def trace_cases(out):
    records = (out / "oracle.txt").read_text(encoding="ascii").splitlines()
    left = (out / "x64.txt").read_text(encoding="ascii").splitlines()
    right = (out / "wasm32.txt").read_text(encoding="ascii").splitlines()
    validate_trace(left, right, records)

    def change(index, field, value):
        altered = right.copy()
        fields = altered[index].split()
        fields[field] = str(value)
        altered[index] = " ".join(fields)
        return altered

    def both(label, reason, altered):
        # Agreement alone must not admit a corrupt record on both targets.
        reject(label, reason, validate_trace, altered, altered, records)

    full = int(right[0].split()[8]) + 1
    leaf = next(i for i, line in enumerate(right) if line.startswith("R Leaf ") and
                not 0 <= int(line.split()[5]) <= 3)
    overflow = next(i for i, line in enumerate(right) if line.endswith("System.OverflowException"))
    divide = next(i for i, line in enumerate(right) if line.endswith("System.DivideByZeroException"))
    minimum = next(i for i, line in enumerate(right) if line.startswith("R Magnitude -2147483648 0 "))
    checked = next(i for i, line in enumerate(right) if line.startswith("R CheckedMagnitude -2147483648 0 "))
    selected = next(i for i, line in enumerate(right) if line.startswith("R SelectSigned -1 -1 "))
    shifted = next(i for i, line in enumerate(right) if line.startswith("R SelectUnsigned -1 -1 "))
    narrowed = next(i for i, line in enumerate(right) if line.startswith("R SelectUnsigned ") and
                    line.endswith("System.OverflowException"))
    branch = next(i for i, line in enumerate(right) if line.startswith("R CompareSigned -1 -1 "))
    less = next(i for i, line in enumerate(right) if line.startswith("R CompareUnsigned -1 -1 "))
    summed = next(i for i, line in enumerate(right) if line.startswith("R SumSigned -1 -1 "))
    trapped = next(i for i, line in enumerate(right) if line.startswith("R SumChecked -1 0 "))
    signed_shift = next(i for i, line in enumerate(right) if line.startswith("R ShiftSigned -1 -1 "))
    left_shift = next(i for i, line in enumerate(right) if line.startswith("R ShiftLeft -1 -1 "))
    checked_shift = next(i for i, line in enumerate(right) if line.startswith("R ShiftChecked -1 -1 "))
    call_shift = next(i for i, line in enumerate(right) if line.startswith("R CallShift -1 -1 "))
    call_checked = next(i for i, line in enumerate(right) if line.startswith("R CallChecked -1 -1 "))
    call_compare = next(i for i, line in enumerate(right) if line.startswith("R CallCompare -1 -1 "))
    both("call overwrote left pair", "result mismatch", change(call_shift, 5, 0))
    both("call lost checked opcode", "exception mismatch", change(call_checked, 4, 0))
    both("call changed right extension", "result mismatch", change(call_compare, 5, 1))
    both("call helper counted", "selection mismatch", change(call_shift, 10, 127))
    both("call fallback counted", "incompatible root counted", change(call_checked, 13, 2))
    reject("different targets", "target mismatch", validate_trace, left, change(1, 2, 0), records)
    both("shift lost high word", "result mismatch", change(signed_shift, 5, 0))
    both("shift wrong count", "result mismatch", change(left_shift, 5, 0))
    both("shift overflow ignored", "exception mismatch", change(checked_shift, 4, 0))
    both("shift fallback counted", "incompatible root counted", change(signed_shift, 13, 2))
    both("sum lost high word", "result mismatch", change(summed, 5, 0))
    both("sum overflow wrapped", "exception mismatch", change(trapped, 4, 0))
    both("sum fallback counted", "incompatible root counted", change(summed, 13, 2))
    both("comparison lost sign", "result mismatch", change(branch, 5, 0))
    both("comparison lost high word", "result mismatch", change(less, 5, 0))
    both("comparison fallback counted", "incompatible root counted", change(branch, 13, 2))
    both("wrong extension", "result mismatch", change(selected, 5, 0))
    both("lost selected pair", "result mismatch", change(shifted, 5, 0))
    both("selected overflow wrapped", "exception mismatch", change(narrowed, 4, 0))
    both("selection fallback counted", "incompatible root counted", change(selected, 13, 2))
    both("unchecked negation trapped", "result mismatch", change(minimum, 4, 6))
    both("checked negation wrapped", "exception mismatch", change(checked, 4, 0))
    both("negation fallback counted", "incompatible root counted", change(minimum, 13, 2))
    both("lost high word", "result mismatch", change(leaf, 5, 0))
    both("wrong overflow source", "exception mismatch", change(overflow, 6, 0))
    both("wrong divide reason", "exception mismatch", change(divide, -1, "System.OverflowException"))
    both("fallback counted", "incompatible root counted", change(0, 13, right[0].split()[11]))
    both("Hop counted", "selection mismatch", change(0, 10, 7))
    both("missing stop", "budget did not stop", change(1, 2, 0))
    both("lost token", "budget did not stop", change(1, 3, 0))
    both("phantom entry", "budget selection mismatch", change(1, 8, 2))
    both("phantom polls", "budget path mismatch", change(1, 9, 1000))
    both("wrong final status", "full budget mismatch", change(full, 2, 7))
    both("short budget", "bad budget boundary", [right[0], right[1].rsplit(" ", 1)[0], *right[2:]])
    both("missing budget", "bad budget boundary", [right[0], *right[2:]])
    both("missing summary", "incomplete trace", right[:-1])
    both("trailing records", "incomplete trace", right + [right[-1]])


def module_cases(out):
    source, wat, js = [(out / name).read_text(encoding="utf-8")
                       for name in ("wasm32.cpp", "wide.wat", "wide.js")]
    wasm.verify_module(source, wat, js)
    # Change only an element record. The function body is still present.
    broken, changed = re.subn(r"(?m)^( \(elem .+?)\$novaclr::aot::entry_\d+",
                              r"\1$removed", wat, count=1)
    if changed != 1:
        raise AssertionError("no generated table element")
    reject("missing table entry", "missing table slot", wasm.verify_module, source, broken, js)
    reject("missing indirect dispatch", "missing Emscripten table dispatch", wasm.verify_module,
           source, wat, js.replace("getWasmTableEntry(index)(a1)", "0"))


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    out = Path(sys.argv[1]).resolve()
    trace_cases(out)
    module_cases(out)
    print("All corrupt trace and module samples rejected")


if __name__ == "__main__":
    main()
