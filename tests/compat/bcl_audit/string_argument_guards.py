"""Replay ArgumentException string guards on .NET 10.0.14 with the original String and Char IL.

python -B string_argument_guards.py --source StringGuards.cs.in --hosts HOSTS --runtime FX --out NEW
Add --before OLD_HOSTS to check native bindings or --preferred HOSTS to check the IL-first hosts.
Link string_search_recovery.c and pass --recovery if its executable is outside HOSTS.
"""
import argparse
from pathlib import Path
import subprocess

from string_whitespace import EMPTY, WHITE, tree
from external_cases import build
from migration import require
from scalar_cases import framework
from string_char_edges import CORE_SHA, digest, invoke, patch, reject
from joint_pe import Image


TEXTS = (None, "", "\u2003\x85", " \u200b", "\t\u3000")
VALUES = {
    "Empty": [-2146975608, -2133259581, 1, 1, 1],
    "White": [-2146975608, -2133259546, -2133259546, 1, -2133259546],
    "Caller": [-2146975608, -2133259546, -2133259546, 1, -2133259546],
    "NoName": [-2146975630, -2133259603, 1, 1, 1],
}
BODIES = {
    "06000C90": ("ThrowIfNullOrEmpty", "0228BC0900062C07020328920C00062A"),
    "06000C91": ("ThrowIfNullOrWhiteSpace", "0228BD0900062C07020328930C00062A"),
    "06000C92": ("ThrowNullOrEmptyException", "020328990C000628AC23000603738A0C00067A"),
    "06000C93": ("ThrowNullOrWhiteSpaceException", "020328990C000628AD23000603738A0C00067A"),
}


def reference(out, source):
    out.mkdir(parents=True)
    caller = build(out / "caller", "StringGuards", source.read_text(encoding="utf8"),
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         cwd=out, capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(run.stdout)
    (out / "metadata.txt").write_bytes(run.stderr)
    expected = ["\t".join(["Entry", name, *map(str, values)]) for name, values in VALUES.items()]
    require(run.stdout.decode("ascii").splitlines() == expected, "reference results changed")
    return caller


def expected(caller, core, legacy):
    for token, (name, body) in BODIES.items():
        method = core.method(token)
        require(method.owner == "System.ArgumentException" and method.name == name and method.ordinary_il() and
                method.flags == (0x96 if name.startswith("ThrowIf") else 0x91) and
                method.signature.hex() == "0002010e0e" and method.code == bytes.fromhex(body), token)
    dispatch, events = [], []
    for index, (name, values) in enumerate(VALUES.items(), 3):
        entry, owner = "Entry::" + name, f"06{index:06X}"
        white = name in ("White", "Caller")
        root, helper = ("06000C91", "06000C93") if white else ("06000C90", "06000C92")
        key, member = (WHITE, "0A000013") if white else (EMPTY, "0A000012")
        site = "IL_0007" if name == "NoName" else "IL_000B"
        require(caller.method(owner).full_name == entry, entry)
        caller.site(owner, site, member)

        def frame(parent, il, target, action, raw=None, source=CORE_SHA):
            raw = raw or target
            method = core.method(target)
            if action == "throw":
                require(parent == target and method.code[il] == 0x7a, target)
                raw = "00000000"
            elif source == CORE_SHA:
                core.site(parent, f"IL_{il:04X}", raw)
            if action == "enter":
                require(method.ordinary_il(), method.full_name)
            events.append([entry, source, parent, f"IL_{il:04X}", raw, CORE_SHA, target, method.full_name, action])

        for value, text in zip(values, TEXTS, strict=True):
            throws = value != 1
            dispatch.append([entry, "IL_0001", "28", "06000001", entry, owner])
            dispatch.append([entry, site, "28", member, entry, owner])
            if legacy:
                dispatch.append([entry, site, "10075", "00000002" if white else "00000001", entry, owner])
            else:
                dispatch.append([core.method(root).full_name, site, "20001" if throws else "20000", root, entry, owner])
                frame(owner, int(site[3:], 16), root, "enter", member, caller.sha)
                events.extend(tree(entry, root, "IL_0001", key, CORE_SHA, key, text))
                if throws:
                    frame(root, 10, helper, "enter")
                    frame(helper, 2, "06000C99", "enter")
                    if text is None:
                        frame("06000C99", 4, "06000C9D", "enter")
                        frame("06000C9D", 1, "06000C95", "service")
                        frame("06000C9D", 6, "06000C9D", "throw")
                        frame("06000C99", 4, "06000C9D", "unwind")
                        frame(helper, 2, "06000C99", "unwind")
                    else:
                        frame(helper, 2, "06000C99", "return")
                        getter = "060023AD" if white else "060023AC"
                        frame(helper, 7, getter, "enter")
                        frame(getter, 5, "06001F56", "service")
                        frame(helper, 7, getter, "return")
                        frame(helper, 13, "06000C8A", "service")
                        frame(helper, 18, helper, "throw")
                    frame(root, 10, helper, "unwind")
                frame(owner, int(site[3:], 16), root, "unwind" if throws else "return", member, caller.sha)
            if throws:
                call = "IL_000F" if name == "NoName" else "IL_0017"
                dispatch.append([entry, call, "28", "06000002", entry, owner])
                for offset, opcode, token in (
                    (1, "6F", "0A00000D"), (1, "10089", "0000000A"), (7, "28", "0A00000E"),
                    (7, "20000", "0600098A"), (18, "6F", "0A00000F"), (18, "1004A", "00000000"),
                    (27, "6F", "0A000010"), (27, "10048", "00000000"), (32, "6F", "0A000011"),
                    (32, "20000", "060009E2"),
                ):
                    label = core.method(token).full_name if opcode == "20000" else "Entry::Observe"
                    dispatch.append([label, f"IL_{offset:04X}", opcode, token, entry, "06000002"])
                frame("06000002", 7, "0600098A", "enter", "0A00000E", caller.sha)
                frame("0600098A", 2, "06000987", "enter")
                frame("0600098A", 2, "06000987", "return")
                frame("06000002", 7, "0600098A", "return", "0A00000E", caller.sha)
                for action in ("enter", "return"):
                    frame("06000002", 32, "060009E2", action, "0A000011", caller.sha)
    return dispatch, events


def compare(hosts, out, caller, inputs, name, oracle):
    code, stdout, stderr, files = invoke(hosts, out, caller, inputs, name, out / "oracle.tsv")
    require(code == 0 and not stderr and stdout.decode("ascii").splitlines() ==
            [f"PASS Entry::{entry} 5" for entry in VALUES] + ["NovaCLR priority methods=4 rows=20 exceptions=0"],
            f"{name} guard outcomes changed")
    for file, rows in zip(files, oracle, strict=True):
        actual = [line.split("\t") for line in file.read_text(encoding="utf8").splitlines()]
        require(actual == rows, f"{file.name} changed, expected {len(rows)} rows, got {len(actual)}")
    print(name, "20 values,", len(oracle[0]), "dispatches,", len(oracle[1]), "managed events", flush=True)


def unbound(hosts, out, caller, images, label):
    code, stdout, stderr, files = invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    require(code == 1 and stdout.splitlines() == [b"NovaCLR priority methods=4 rows=20 exceptions=0"],
            f"{label} unexpectedly succeeded")
    failures = []
    for index, (name, values) in enumerate(VALUES.items(), 3):
        site = "IL_0007" if name == "NoName" else "IL_000B"
        for arg, value in zip((0, 1, -1, -2147483648, 2147483647), values, strict=True):
            failures.append(f"Entry::{name} input={arg} expected={value} actual=-2147483648 status=5")
            failures.append(f"  invoke: 0x06{index:06X} {site}: unbound external method [{caller.name}!Entry.{name}]")
    require(stderr.decode("ascii").splitlines() == failures, f"{label} unexpected diagnostic")
    require(all(path.stat().st_size == 0 for path in files), f"{label} dispatched before rejection")
    print(label, "20 pre-execution refusals per host", flush=True)


def recovery(out, driver, dll, facade, core):
    for name, token in (("Empty", "06000003"), ("White", "06000004")):
        result = subprocess.run([driver, dll, facade, core, dll.name, name, token, "IL_000B",
                                 *map(str, VALUES[name]), "unbound external method"],
                                cwd=out, capture_output=True, timeout=180)
        (out / f"recovery.{name}.log").write_bytes(result.stdout + result.stderr)
        require(result.returncode == 0 and not result.stderr and
                result.stdout.splitlines()[-1:] == [b"PASS accepted=12 rejected=36 stale=1"], name + " recovery")
    print("same handles recovered in both orders for Empty and White", flush=True)


def validate(hosts, out, dll, facade, core, before, preferred, driver):
    app = Image(dll, digest(dll))
    library = Image(core, CORE_SHA)
    try:
        if before:
            compare(before, out, dll, [facade, core], "before", expected(app, library, True))
        trace = expected(app, library, False)
    finally:
        library.close()
        app.close()
    if preferred:
        compare(preferred, out, dll, [facade, core], "preferred", trace)
    compare(hosts, out, dll, [facade, core], "linked", trace)
    compare(hosts, out, dll, [core, facade], "reverse", trace)
    unbound(hosts, out, dll, [], "absent")
    unbound(hosts, out, dll, [core], "no-facade")
    recovery(out, driver or hosts / "string_search_recovery.exe", dll, facade, core)
    site = "0x06000003 IL_000B"
    reject(hosts, out, dll, [facade], "missing-core", "Empty", 5, site)
    reject(hosts, out, dll, [facade, core, core], "duplicate-core", "Empty", 5, site)
    bad = patch(out, "object-name", dll, "050002010E0E", 5, 0x1C)
    reject(hosts, out, bad, [facade, core], "object-name", "Empty", 5, site)
    for label, body, offset, value in (
        ("wrong-predicate", "06000C90", 2, 0xBD),
        ("wrong-helper", "06000C90", 11, 0x93),
        ("wrong-resource", "06000C92", 8, 0xAD),
    ):
        bad = patch(out, label, core, BODIES[body][1], offset, value)
        reject(hosts, out, dll, [facade, bad], label, "Empty", 5, site)
    compare(hosts, out, dll, [facade, core], "restored", trace)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "source", "runtime", "out"):
        parser.add_argument("--" + key, required=True, type=Path)
    parser.add_argument("--before", type=Path)
    parser.add_argument("--preferred", type=Path)
    parser.add_argument("--recovery", type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    facade, core = framework(args.runtime.resolve())
    dll = reference(out, args.source.resolve())
    validate(args.hosts.resolve(), out, dll, facade, core, args.before.resolve() if args.before else None,
             args.preferred.resolve() if args.preferred else None, args.recovery.resolve() if args.recovery else None)


if __name__ == "__main__":
    main()
