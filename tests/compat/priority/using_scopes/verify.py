"""C# 14 synchronous using scopes, receiver identity and recovery after invalid IL."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FX = "10.0.14"
SDK = "10.0.403"
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
METHODS = ("Values", "Mixed", "Unwind", "CopyAndAddress", "ClosedValue", "LoopExit", "Virtual", "Subscribe")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def run(work, *command, expected=0):
    env = {k: v for k, v in os.environ.items() if k.upper() not in {"LIB", "PLATFORM"}}
    result = subprocess.run(command, cwd=work, env=env, capture_output=True, timeout=300)
    output = result.stdout.decode("utf-8", errors="replace").splitlines()
    errors = result.stderr.decode("utf-8", errors="replace").splitlines()
    require(result.returncode == expected, f"{command[0]} exit {result.returncode}\n{output}\n{errors}")
    return output, errors


def prepare(work):
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    libraries = ("System.Runtime", "System.Console", "System.Collections", "System.Collections.Immutable",
                 "System.Reflection.Metadata", "System.Runtime.Extensions", "System.IO", "System.IO.FileSystem")
    run(work, dotnet, csc, "-noconfig", "-nostdlib+", "-nologo", "-langversion:14", "-warnaserror+",
        "-optimize+", "-deterministic+", "-target:exe", "-out:Priority.dll",
        *(f"-r:{refs / (lib + '.dll')}" for lib in libraries),
        HERE / "UsingScopes.cs", HERE.parent / "ObserverCases.cs", HERE / "Observe.cs")
    framework = {"name": "Microsoft.NETCore.App", "version": FX}
    config = {"runtimeOptions": {"tfm": "net10.0", "framework": framework}}
    (work / "Priority.runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    sites, errors = run(work, dotnet, "--fx-version", FX, "Priority.dll")
    require(not errors, errors)
    rows = {}
    for name, line in zip(METHODS, (work / "cases.tsv").read_text(encoding="utf-8-sig").splitlines(), strict=True):
        owner, method, *values = line.split("\t")
        expected = {"Virtual": "VirtualScopeCases", "Subscribe": "ObserverCases"}.get(name, "UsingScopeCases")
        require(method == name and owner == expected and len(values) == len(INPUTS), line)
        rows[name] = line
    return (work / "Priority.dll").read_bytes(), rows, sites


def mutations(image, sites):
    index, bodies = {}, {}
    for row in sites:
        kind, key, *fields = row.split()
        if kind == "BODY":
            bodies[key] = bytes.fromhex(fields.pop())
        index[kind, key] = tuple(map(int, fields))

    def edit(at, before, after, width=2):
        require(before != after and image[at:at + width] == before.to_bytes(width, "little"), f"bad site {at}")
        return image[:at] + after.to_bytes(width, "little") + image[at + width:]

    work = bodies["UsingScopeCases.Work"]
    require(image.count(work) == 1, "non-unique Work body")
    prefix = bytes.fromhex("FE16")
    offset = work.index(prefix)
    slot = work[offset + 6:offset + 11]
    require(len(slot) == 5 and slot[0] == 0x6F and slot[-1] == 10, "missing constrained callvirt MemberRef")
    old, new = (0x02000000 | index["TYPE", name][0] for name in ("Ticket", "Failing"))
    wrong_type = edit(image.index(work) + offset + 2, old, new, 4)
    yield wrong_type, "Values", "ClosedValue", "UsingScopeCases.Work", offset, "operand type mismatch"

    pos, face = index["FACE", "Ticket"]
    require(face == index["REF", "IDisposable"][0], "wrong interface")
    wrong_face = edit(pos + 2, 4 * face + 1, 4 * index["REF", "Object"][0] + 1)
    yield wrong_face, "Values", "ClosedValue", "UsingScopeCases.Work", offset, "dispatch: missing imported interface"

    pos, body = index["MAP", "ExplicitTicket"]
    enter = "UsingScopeCases.Enter"
    for target, error in (("Ticket.Dispose", "invalid value interface body"),
                          ("ExplicitTicket.Dispose", "expected instance virtual")):
        wrong_body = edit(pos + 2, 2 * body, 2 * index["BODY", target][0])
        yield wrong_body, "Mixed", "Values", enter, bodies[enter].index(prefix), "dispatch: " + error

    pos, body = index["MAP", "Rebound"]
    invalid = edit(pos + 2, 2 * body, 2 * index["BODY", "BaseLease.Dispose"][0])
    inside = "VirtualScopeCases.Inside"
    yield invalid, "Virtual", "Values", inside, bodies[inside].index(slot), "observer: invalid implementation signature"


def execute(folder, host, image, rows, entries, trace=False, rejection=None):
    folder.mkdir()
    (folder / "Priority.dll").write_bytes(image)
    cases = "".join(rows[name] + "\n" for name in entries)
    (folder / "cases.tsv").write_text(cases, encoding="utf-8")
    args = ["trace.tsv"] if trace else []
    output, errors = run(folder, host, "Priority.dll", "cases.tsv", *args, expected=int(bool(rejection)))
    names = ["::".join(rows[name].split("\t")[:2]) for name in entries]
    passes = names[int(bool(rejection)):]
    expected = [f"PASS {name} 5" for name in passes]
    expected.append(f"NovaCLR priority methods={len(names)} rows={len(names) * 5} exceptions=0")
    require(output == expected, (output, errors))
    if rejection:
        source, offset, error = rejection
        marks = []
        for value, answer in zip(INPUTS, rows[entries[0]].split("\t")[2:], strict=True):
            sentinel = 2147483647 if int(answer) == -2147483648 else -2147483648
            marks.append(f"{names[0]} input={value} expected={answer} actual={sentinel} status=3")
        reason = f"IL_{offset:04X}: {error} [Priority.dll!{source}]"
        require(len(errors) == 10 and errors[::2] == marks and all(reason in s for s in errors[1::2]), errors)
    else:
        require(not errors, errors)
    if not trace:
        return
    events = [line.split("\t") for line in (folder / "trace.tsv").read_text(encoding="utf-8").splitlines()]
    require({event[4] for event in events} == set(passes), "trace contains an invalid entry or misses a valid one")
    if not rejection:
        # Each selected body calls Record once. Ignore the external GC.Collect MemberRef.
        calls = [event[0] for event in events if event[4] == "UsingScopeCases::Mixed" and event[2] == "28"
                 and event[0].endswith("Dispose") and event[3].startswith("06")]
        inner = "UsingScopeCases+ExplicitTicket::System.IDisposable.Dispose"
        lease, outer = "UsingScopeCases+Lease::Dispose", "UsingScopeCases+Ticket::Dispose"
        require(calls == [inner, outer] + [inner, lease, outer] * 4, f"wrong Dispose bodies {calls}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="using-scopes-") as path:
        work = Path(path)
        image, rows, sites = prepare(work)
        execute(work / "plain", args.plain.resolve(), image, rows, METHODS)
        trace = args.native.resolve()
        execute(work / "trace", trace, image, rows, METHODS, trace=True)
        count = 0
        for i, (data, bad, recovery, *failure) in enumerate(mutations(image, sites)):
            execute(work / str(i), trace, data, rows, (bad, recovery), trace=True, rejection=failure)
            count += len(INPUTS)
        require(count == 25, "incomplete mutation set")
        print(f"PASS using scopes {len(METHODS) * len(INPUTS)} comparisons per host, "
              f"{count} rejections, {count} recoveries")


if __name__ == "__main__":
    main()
