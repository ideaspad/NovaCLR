"""Vary one original field, signature or instruction per image; never run those variants on the CLR."""
from dataclasses import dataclass
from fixture import DLL, INPUTS, require, rows, run


@dataclass(frozen=True)
class Rejection:
    label: str
    entry: str
    image: bytes
    method: str
    offset: int
    status: int = 3
    reason: str = "operand type mismatch"


def variants(data):
    def capture(entry, field):
        return data.one(data.method(entry), 0x7d, "::" + field)

    def replace(site, other):
        previous = int(site.operand, 16).to_bytes(4, "little")
        updated = int(other.operand, 16).to_bytes(4, "little")
        return data.change(data.bodies[site.token], site.offset + 1, previous, updated)

    action = capture("Run", "action")
    source = capture("Run", "source")
    value = capture("RunValue", "action")
    pair = capture("Pair", "action")
    report = capture("Pair", "report")
    require(data.fields[action.operand][-1] == data.fields[value.operand][-1] and
            data.fields[action.operand][0] != data.fields[value.operand][0], "Missing same type, different owner")
    require(data.fields[pair.operand][0] == data.fields[report.operand][0] and
            data.fields[pair.operand][-1] != data.fields[report.operand][-1], "Expected two delegate families")
    yield Rejection("wrong-kind", "Suspended", replace(action, source), action.token, action.offset)
    yield Rejection("wrong-owner", "Suspended", replace(action, value), action.token, action.offset)
    yield Rejection("wrong-family", "TwoDelegates", replace(pair, report), pair.token, pair.offset)

    load = data.one(data.move("Run"), 0x7b, "::action")
    invoke = data.one(load.token, 0x6f, "::Invoke")
    yield Rejection("wrong-read", "Suspended", replace(load, source), load.token, invoke.offset)
    address = data.change(data.bodies[load.token], load.offset, b"\x7b", b"\x7c")
    yield Rejection("address", "Suspended", address, load.token, load.offset, 5, "unsupported machine field address")

    # A later stfld null is a legal reference clear, so change only the
    # initial store into the private spill, where a delegate is on the stack.
    sig = data.fields[action.operand][-1]
    spills = [s for s in data.sites.values() if s.token == data.move("Spilled") and s.opcode == 0x7d
              and data.fields[s.operand][2:] == (1, sig)]
    initial = [s for s in spills if data.bodies[s.token][s.offset - 1] != 0x14]
    require(len(spills) == 3 and len(initial) == 1, f"Unexpected compiler spill sites {spills}")
    store = initial[0]
    yield Rejection("wrong-spill", "PrivateSpill", replace(store, capture("Spilled", "source")),
                    store.token, store.offset)

    # Both closed TypeSpecs exist. Alter only the return argument Int32 to
    # Object, first on the kickoff MethodDef, then separately on the field.
    other = data.fields[capture("ObjectCallback", "action").operand][-1]
    require(sig[0] == 6 and sig[:-1] == other[:-1] and sig[-1] == 8 and other[-1] == 28,
            "Expected distinct Func<Int32,T> result signatures")
    entry = data.signatures[action.token]
    modified = data.change(entry, len(entry) - len(sig) + 1, sig[1:], other[1:])
    reason = "unsupported TypeDef layout or hierarchy"
    yield Rejection("method-result", "Suspended", modified, action.token, 0, 5, reason)
    # Include the small blob length to distinguish the identical suffix
    # of the TypeSpec itself. No change is made to either TypeSpec.
    modified = data.change(bytes([len(sig)]) + sig, 1, sig, other)
    yield Rejection("field-result", "Suspended", modified, action.token, 0, 5, reason)


def check_failures(data, entry, method, offset, status, reason, errors):
    expected = data.cases[entry].split("\t")[2:]
    diagnostic = (f"  invoke: 0x{method} IL_{offset:04X}: {reason} "
                  f"[{DLL}!{data.names[method].replace('::', '.')}]")
    lines = []
    for value, reference in zip(INPUTS, expected):
        sentinel = 2147483647 if int(reference) == -2147483648 else -2147483648
        lines += [f"Listeners::{entry} input={value} expected={reference} actual={sentinel} status={status}",
                  diagnostic]
    require(errors == lines, f"Unexpected {entry} refusal, output sentinel or diagnostic {errors}")


def check_rejections(data, hosts):
    count = 0
    for case in variants(data):
        folder = data.work / case.label
        folder.mkdir()
        (folder / DLL).write_bytes(case.image)
        text = data.cases[case.entry] + "\n" + data.cases["Control"] + "\n"
        (folder / "cases.tsv").write_text(text, encoding="ascii")
        for mode, exe in hosts.items():
            trace = mode + ".tsv"
            out, err = run(folder, mode, exe, DLL, "cases.tsv", trace, expected=1)
            require(out == ["PASS Listeners::Control 5", "NovaCLR priority methods=2 rows=10 exceptions=0"],
                    f"Missing same-context recovery {mode} {case.label} {out}")
            check_failures(data, case.entry, case.method, case.offset, case.status, case.reason, err)
            events = rows(folder / trace)
            require(bool(events) == (mode != "plain") and all(len(row) == 6 and row[4] == "Listeners::Control"
                                                              for row in events),
                    f"Rejected method reached execution {mode} {case.label}")
        count += len(INPUTS)
    require(count == 8 * len(INPUTS), "Incomplete negative suite")
    return count
