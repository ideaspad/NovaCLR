"""Check TASK-028/031 value arrays with the Windows x64 .NET 10.0.14 images.

Run python -B value_array_linked.py --hosts HOSTS
--runtime FRAMEWORK --out NEW. Optional --baseline HOSTS checks the old route.
The same generated DLL runs under the reference and both independent C hosts.
"""

import argparse
from collections import Counter
from pathlib import Path

from decimal_cases import CORE, IMAGES, INPUTS, digest
from list_add_linked import reference, run
from migration import require


# Root sequence per invocation. A zero or a negative case still executes its
# full scalar oracle, even if there is no original-method entry to observe.
COPY = "0600027E"
MOVE = "0600027F"
CLEAR = "06000286"
RANGE = "06000287"
ROOTS = {
    "Prefix": (COPY,),
    "Shift": (MOVE, MOVE, MOVE, MOVE),
    "Erased": (MOVE, RANGE),
    "Zero": (RANGE, CLEAR),
    "Empty": (COPY, MOVE, CLEAR, RANGE),
    "ByteWidths": (MOVE, RANGE, RANGE, RANGE, RANGE),
    "Large": (COPY, RANGE, RANGE),
    "Errors": (),
    "WrongType": (),
    "ReferencesStayTyped": (MOVE, RANGE),
    "Recover": (MOVE, RANGE),
}


def program(source, owner="NestedArrayCases", roots=ROOTS):
    wrappers = "".join(
        f"    public static int {name}(int x) => {owner}.{name}(x);\n"
        for name in roots
    )
    return source.read_text(encoding="utf-8") + """
public static class Entry
{
""" + wrappers + """
    public static void Main()
    {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (var run in new Converter<int, int>[] { """ + ", ".join(roots) + """ })
            Console.WriteLine($"Entry\\t{run.Method.Name}\\t" + string.Join("\\t", Array.ConvertAll(inputs, run)));
    }
}
"""


def native(trace):
    # Associate the handler with its actual caller, including Transfer(Array,...).
    return Counter((row[4], row[5], row[1], row[2]) for row in trace if row[2] in {"10024", "10025"})


def verify_frames(caller, trace, frames, missing):
    expected = [("Entry::" + name, token) for name, bodies in ROOTS.items() for _ in INPUTS for token in bodies]
    require([(frame.row[0], frame.row[6]) for frame in frames] == expected, "unexpected value-array roots")
    caller_hash = digest(caller)
    selected = Counter()
    services = Counter()
    for frame in frames:
        row = frame.row
        copy = row[6] in {COPY, MOVE}
        name = "System.Array::Copy" if copy else "System.Array::Clear"
        require(row[1] == caller_hash and row[4].startswith("0A") and row[5] == CORE and row[7] == name,
                "unverified array call site")
        selected[row[0], row[2], row[3], "10024" if copy else "10025"] += 1
        events = list(frame.events())
        require(events[0].event == "enter" and events[-1].event == "return", "incomplete original method")
        children = events[1:-1]
        require(all(event.row[1] == CORE and event.row[5] == CORE and
                    event.event in {"enter", "return", "service"} for event in children), "wrong dependency")
        entered = Counter(e.row[6] for e in children if e.event == "enter" and e.row[2] == row[6])
        if row[0] == "Entry::ReferencesStayTyped":
            require(entered["0600036C" if copy else "06001EB7"] == 1, "missing tracked transfer")
            require(not (entered["06001EAB"] or entered["06001EAC"]), "raw access to GC slots")
        else:
            require(entered["06001EAB" if copy else "06001EAC"] == 1, "missing SpanHelpers body")
            require(not (entered["0600036C"] or entered["06001EB7"]), "wrong GC layout projection")
        require(entered["06008143"] == 1 and entered["06000269"] == (2 if copy else 1), "missing array checks")
        require(entered["06007BAA"] == int(row[6] == CLEAR), "bad array data projection")
        services.update(e.row[6] for e in children if e.event == "service")
    require(services["0600035E"] == len(INPUTS), "missing Buffer_Clear import")
    handlers = native(trace)
    require(not (handlers & selected) and handlers + selected == missing, "native replay or missing array site")
    require(sum(handlers.values()) == 12 * len(INPUTS), "unexpected exception route")


def verify(args):
    args.out.mkdir(parents=True)
    fx = [args.runtime / name for name in IMAGES]
    require(all(digest(path) == IMAGES[path.name] for path in fx), "unexpected runtime images")
    caller, rows = reference(args.out, "ValueArray", program(args.source), tuple(ROOTS))
    trace, frames = run(args.hosts, fx[:1], args.out, caller, "without-core", rows)
    missing = native(trace)
    require(not frames and sum(missing.values()) == 37 * len(INPUTS), "wrong missing-dependency route")
    if args.baseline:
        trace, frames = run(args.baseline, fx, args.out, caller, "before", rows)
        require(not frames and native(trace) == missing, "unexpected baseline")
    for group, images in (("forward", fx), ("reverse", fx[::-1])):
        trace, frames = run(args.hosts, images, args.out, caller, group, rows)
        verify_frames(caller, trace, frames, missing)
    print("PASS nested value arrays, exception order, GC layout selection and original Copy/Clear frames")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path,
                        default=Path(__file__).resolve().parent / "array_input/NestedArrayCases.cs.in",
                        help="use a replacement C# fixture (default: %(default)s)")
    for key in ("runtime", "hosts", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    verify(parser.parse_args())
