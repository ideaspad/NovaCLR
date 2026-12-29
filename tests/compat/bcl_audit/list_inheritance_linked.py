"""Exercise by-value List<int> arguments and returns with inherited instance fields.
Use --hosts HOSTS --runtime FX --out NEW [--baseline PRIOR] [--binding CLIENT].
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture
from list_add import COLLECTIONS
from list_add_linked import reference
from migration import require


FAMILIES = {
    "ListInheritance": ("Hidden", "Alias", "Clone", "Property", "Virtual", "Predicate", "Identity", "Fault", "Recover"),
    "ListFieldCalls": ("SwapAlias", "NullFlow", "Nested", "StaticPass", "Unwind", "ReadBack", "Address", "OtherType"),
}
LIST = "System.Collections.Generic.List`1::"
METHODS = (("0600A450", "Add"), ("0600A44B", "get_Item"), ("0600A445", "get_Count"),
           ("0600A467", "FindIndex"), ("0600A480", "RemoveAll"))


def inspect_trace(out, label, suite, caller, trace, frames):
    fields = suite == "ListInheritance"
    caller_id = digest(caller)
    visits = (137, 65, 25, 5, 5) if fields else (85, 50, 15, 5, 5)
    wanted = dict(zip(METHODS, visits, strict=True))
    seen, before, after = Counter(), Counter(), Counter()
    for frame in frames:
        entry, source, method, pc, operand, image, token, target = frame.row
        if source != caller_id:
            continue
        require(image == CORE and target.startswith(LIST), "wrong direct CoreLib target")
        seen[token, target[len(LIST):]] += 1
        failed = target == LIST + "RemoveAll"
        require(frame.outcome == ("unwind" if failed else "return"), "wrong outcome for " + entry)
        before[pc, "6F", operand, entry, method] += 1
        after[target, pc, "20001" if failed else "20000", token, entry, method] += 1
    require(seen == wanted, "wrong managed calls " + str(seen))
    actual = Counter(tuple(row) for row in trace if row[2] in ("20000", "20001"))
    sites = Counter(tuple(row[1:]) for row in trace if row[2] in ("28", "6F"))
    require(after == actual and not (before - sites), "missing or incorrect call site")
    require(not any(r[2] == "10045" or (r[2] == "100B8" and r[3] != "00000001") for r in trace),
            "native list operations other than construction")
    collects = sum(tuple(r[2:4]) == ("10079", "00000000") for r in trace)
    require(collects == (50 if fields else 105), "wrong GC count " + str(collects))
    raw = (out / (label + ".managed.tsv")).read_text(encoding="utf-8")
    events = [line.split("\t") for line in raw.splitlines()]
    pair = ("Entry+Ancestor::Match", "Entry::Throw") if fields else ("Entry+Child::Match", "Entry::Fails")
    first, second = pair
    visits = [(caller_id, first, mode) for mode in ("callback", "callback-return")]
    match = [(caller_id, second, mode) for mode in ("callback", "callback-return")]
    failed = [(caller_id, second, mode) for mode in ("callback", "callback-unwind")]
    steps = [(row[5], row[7], row[8]) for row in events if row[8].startswith("callback")]
    require(steps == visits * 5 + (match * 2 + failed) * 5, "wrong predicate targets or unwind order")
    require(sum(row[5:] == [CORE, "06000BDD", "System.Predicate`1::Invoke", "service"]
                for row in events) == 20, "wrong Predicate.Invoke count")
    print(f"PASS {suite} original calls={sum(seen.values())} collections={collects} callbacks=20")


def verify_values(hosts, fx, out, caller, suite, rows, baseline=False):
    label = suite + ("-before" if baseline else "-after")
    names = FAMILIES[suite]
    observed, trace, frames = capture(hosts, fx, out, caller, label, names, rows)
    refused = {"Address", "OtherType"}
    expected_blocked = {"Property", "Virtual"} if suite == "ListInheritance" else set(names) - refused
    for name in names:
        for x, expected in zip(INPUTS, rows[name], strict=True):
            # Keep the C consumer sentinel distinct even for Int32.MinValue results.
            sentinel = 2147483647 if expected == -2147483648 else -2147483648
            if name in ("Fault", "Unwind"):
                require(expected == 0, "reference did not catch the user fault")
            if name in refused or (baseline and name in expected_blocked):
                wanted = (sentinel, 5)
            elif name in ("Fault", "Unwind"):
                wanted = (sentinel, 6)
            else:
                wanted = (expected, 0)
            require(observed[name, x] == wanted, f"{label} {name}({x}) result mismatch")
    log = (out / (label + ".priority_plain.log")).read_text(encoding="utf-8")
    blocked = len(expected_blocked) * 5 if baseline else 0
    require(log.count("unsupported typed slot") == blocked, "slot refusal mismatch")
    fault = "Throw" if suite == "ListInheritance" else "Fails"
    count = 0 if baseline and suite == "ListFieldCalls" else 5
    require(log.count(f"System.InvalidOperationException [{suite}.dll!Entry.{fault}]") == count,
            "wrong user exception origin")
    if baseline:
        print(f"PASS {suite} previous slot refusals={blocked}")
    else:
        inspect_trace(out, label, suite, caller, trace, frames)


def verify(hosts, runtime, out, baseline=None, binding=None):
    images = {**IMAGES, "System.Collections.dll": COLLECTIONS}
    fx = [runtime / name for name in images]
    require(all(digest(p) == images[p.name] for p in fx), "framework drift")
    out.mkdir(parents=True)
    callers = []
    for suite, names in FAMILIES.items():
        source = Path(__file__).with_name(suite + ".cs").read_text(encoding="utf-8")
        caller, rows = reference(out, suite, source, names)
        callers.append(caller)
        if baseline:
            verify_values(baseline, fx, out, caller, suite, rows, True)
        verify_values(hosts, fx, out, caller, suite, rows)
    if binding:
        run = subprocess.run([binding, *callers], capture_output=True, timeout=180)
        (out / "binding.log").write_bytes(run.stdout + run.stderr)
        require(not run.returncode and b"20 rejected plans" in run.stdout and
                b"by-reference and other element type refused" in run.stdout, "inspect binding.log")
        print(run.stdout.decode("utf-8").strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out", "baseline", "binding"):
        parser.add_argument("--" + key, type=Path, required=key in ("hosts", "runtime", "out"))
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.baseline, args.binding)
