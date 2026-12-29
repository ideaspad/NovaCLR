"""Independent Web projections for local-zone guards and synchronous waits."""

import csv
from functools import lru_cache

from check_pair import require
from wasm import COMPAT


WAIT = "synchronous timed task waits are unsupported on Web"
TIMER = "WorkerTimer32Cases::"
# Only the blocking calls can report this diagnostic. GroupTimeout and
# Replaced each have two waits. A timer can expire before either wait.
SITES = {
    "AsyncDelay": (("0014", "28"),),
    "CancelDelay": (("0027", "28"),),
    "CanceledWait": (("001B", "6F"),),
    "Deadline": (("0022", "28"),),
    "GroupTimeout": (("0021", "28"), ("0029", "28")),
    "Race": (("001C", "28"),),
    "Replaced": (("0024", "6F"), ("0054", "28")),
    "SingleTimeout": (("000D", "6F"),),
    "WaitAll": (("0020", "28"),),
}
WINDOWS = {
    "TimeZone32Cases": ("Current", "Changes", "Conversion", "Invalid"),
    "TimeProvider32Cases": ("Local", "Lookup", "Dst", "Cache", "Conversion"),
}


def web_flags(folder):
    path = folder / "cases.tsv"
    if path.is_file() and any(row.startswith(b"WorkerTimer32Cases\t") for row in path.read_bytes().splitlines()):
        return ("-DNOVACLR_PRIORITY_WEB_STATUS=1",)
    return ()


def site_rows(entries):
    path = COMPAT / "coverage/priority-sites.csv"
    stat = path.stat()
    return _read_sites(path, stat.st_mtime_ns, stat.st_size, frozenset(entries))


@lru_cache(maxsize=4)
def _read_sites(path, modified, size, entries):
    with path.open(encoding="utf-8-sig") as stream:
        return [row for row in csv.reader(stream) if row and row[0] in entries]


def local_methods(order):
    result = set()
    for owner, methods in WINDOWS.items():
        prefix = owner + "::Windows"
        if any(key.startswith(prefix) for key in order):
            group = {prefix + name for name in methods}
            require(group.issubset(order), "incomplete Windows zone group")
            result.update(group)
    return result


def timer_methods(order):
    if not any(key.startswith(TIMER) for key in order):
        return set()
    methods = {TIMER + name for name in SITES}
    require(methods.issubset(order), "incomplete timer group")
    return methods


def local_events(locals_, values, inputs):
    # Four reference tables use Windows hosts. On Web the fixtures' explicit
    # non-Windows branch returns the argument without accessing local time.
    for method in locals_:
        require(len(values.get(method, [])) == len(inputs), method)
        for x, value in zip(inputs, values[method]):
            if x != int(value):
                yield (f"{method} input={x} expected={value} actual={x} status=0", None)


def timer_events(timers, values, inputs, sites, observed):
    allowed = {}
    for method in timers:
        locations = set()
        for offset, opcode in SITES[method.split("::")[1]]:
            key = [method, "IL_" + offset, opcode]
            match = [r for r in sites if r[:3] == key and r[4] == method]
            require(len(match) == 1, method + " wait site " + offset)
            locations.add(f"  invoke: 0x{match[0][5]} IL_{offset}: {WAIT} [Priority.dll!{method.replace('::', '.')}]")
        require(len(values.get(method, [])) == len(inputs), method)
        for i, (x, value) in enumerate(zip(inputs, values[method])):
            sentinel = 2147483647 if int(value) == -2147483648 else -2147483648
            item = f"{method} input={x} expected={value} actual={sentinel} status=5"
            allowed[item] = (i, locations)
    previous = {}
    for index, row in enumerate(observed):
        if not row.startswith(TIMER):
            continue
        require(row in allowed and index + 1 < len(observed), "unexpected timer refusal")
        position, locations = allowed[row]
        method = row.split()[0]
        location = observed[index + 1]
        require(position > previous.get(method, -1) and location in locations, method + " wait detail")
        previous[method] = position
        yield row, location


def web_stdout(lines, diagnostics, inputs):
    # Every missing timer result must be certified by an independent bit
    # from the C client's return-code stream, even on partially failed rows.
    declined = {}
    for line in diagnostics:
        if line.startswith("  "):
            continue
        method, argument, *_ = line.split()
        mask = declined.setdefault(method, 0)
        if line.endswith(" status=5"):
            x = int(argument.removeprefix("input="))
            declined[method] = mask | (1 << inputs.index(x))
    enabled = any(line.startswith("PASS " + TIMER) for line in lines)
    output = []
    for line in lines:
        entry = line.split()[1]
        if entry not in declined:
            output.append(line)
        elif enabled and declined[entry]:
            output.append(f"UNSUPPORTED {entry} {declined[entry]}")
    return output


def report_counts(diagnostics):
    return {
        "differences": sum(line.endswith(" status=0") for line in diagnostics),
        "unsupported": sum(line.endswith(" status=5") for line in diagnostics),
        "timed_waits": sum(line.startswith(TIMER) and line.endswith(" status=5") for line in diagnostics),
    }
