"""Independent checked arithmetic, control-flow and per-entry expectations."""

from collections import Counter
import hashlib

from verify_width import INT_MIN, INT_MAX, MODES, inputs

VARIANTS = ("BASE", "MOVE", "EDIT", "REBIND")
CYCLES = (("BASE", "BASE"), ("EDIT", "EDIT"), ("RESTORE", "BASE"), ("MOVE", "MOVE"),
          ("REBIND", "REBIND"), ("REEDIT", "EDIT"), ("ROLLBACK", "BASE"))


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def signed(value):
    return (value - INT_MIN) % (1 << 32) + INT_MIN


def mix(p, child):
    # Each product is p * 0x100000001. Compute the two upper halves and
    # carry of the two lower halves, without using a 64-bit multiplication.
    carry = ((p & 0xffffffff) + (child & 0xffffffff)) >> 32
    return signed(p - (p < 0) + child - (child < 0) + carry)


def outcome(variant, p, word32):
    # Return value, exception, failing depth, IL offset, charged instructions.
    # Tick has consumed six steps at IL+13. Damage adds 22 through IL+35.
    product = p * 2
    if word32 and not INT_MIN <= product <= INT_MAX:
        return 0, "OverflowException", 2, 32, 25
    total = product + (p >> (1 if word32 else 33))
    if not INT_MIN <= total <= INT_MAX:
        return (0, "OverflowException", 2, 33, 26) if word32 else (0, "OverflowException", 2, 34, 27)
    other = variant == "REBIND"
    divisor = (total >> (3 if variant == "EDIT" else 2)) + (2 if other else 0)
    if divisor in (0, -1):
        reason = "DivideByZeroException" if divisor == 0 else "OverflowException"
        return 0, reason, 3, 10 if other else 8, 35 if other else 33
    magnitude = -INT_MIN // abs(divisor)
    leaf = -magnitude if divisor > 0 else magnitude
    mask = (p & 0xffffffff) >> (1 if word32 else 33)
    return signed(mix(p, mix(p, leaf)) ^ mask), "-", 0, 0, 64 if other else 62


def check_reference(folder):
    values = inputs()
    if (folder / "inputs.txt").read_text(encoding="ascii").splitlines() != list(map(str, values)):
        raise ValueError("wrong input order or set")
    expected = ((v, p) for v in VARIANTS for p in values)
    lines = (folder / "reference.txt").read_text(encoding="ascii").splitlines()
    for (variant, p), line in zip(expected, lines, strict=True):
        fields = [variant, str(p)]
        for word32 in (False, True):
            value, reason, *_ = outcome(variant, p, word32)
            fields.append(str(value) if reason == "-" else reason)
        if line.split() != fields:
            raise ValueError(("reference/model mismatch", line, fields))


def row(label, variant, p, word32, stable):
    value, reason, depth, offset, steps = outcome(variant, p, word32)
    candidate = [2, 3, 1] if variant in ("MOVE", "EDIT") else [1, 2, 3]
    baseline = [1, 2, 3]
    if variant == "EDIT":
        baseline = [1, 2, 0] if stable else [0, 0, 0]
    if variant == "REBIND":
        baseline = [1, 0, 4] if stable else [0, 0, 4]
    if depth == 2:
        candidate[2] = baseline[2] = 0
    method = candidate[depth - 1] if depth else 0
    return [label, p, 6 if depth else 0, value, "System." + reason if depth else "-", method,
            offset, steps, ".".join(map(str, candidate)), ".".join(map(str, baseline))]


def check_rows(folder, mode, word32):
    values = inputs()
    # One stop before every step, one full run, plus max depth one and two.
    stops = sum(outcome("BASE", p, word32)[4] + 3 for p in values)
    lines = (folder / (mode + ".txt")).read_text(encoding="ascii").splitlines()
    if not lines or lines[0] != f"limits {stops}":
        raise ValueError(("budget sweep", mode))
    failures, paths = Counter(), Counter()
    steps = 0
    expected = (row(label, v, p, word32, mode == "stable") for label, v in CYCLES for p in values)
    for want, line in zip(expected, lines[1:], strict=True):
        if line.split() != list(map(str, want)):
            raise ValueError(("session mismatch", mode, line, want))
        if want[2]:
            failures[f"{want[4]} at {want[5]}+{want[6]}"] += 1
        paths[want[-2] + " -> " + want[-1]] += 1
        steps += want[7]
    return {"rows": len(lines) - 1, "limits": stops, "steps": steps,
            "failures": dict(failures), "paths": dict(paths)}


def summarize(target, out):
    web = target == "wasm32"
    modes = {mode: check_rows(out, mode, web) for mode in MODES}
    if (out / "direct.txt").read_bytes() != (out / "inline.txt").read_bytes():
        raise ValueError("direct/inline execution mismatch")
    names = [mode + ext for mode in MODES for ext in (".cpp", ".txt")]
    if web:
        names += [mode + ext for mode in MODES for ext in (".js", ".wasm", ".wat")]
    else:
        names += [mode + ext for mode in MODES for ext in (".exe", ".map")]
        names += ["stable.asm", "direct.edges", "inline.edges"]
    return modes, {name: digest(out / name) for name in names}
