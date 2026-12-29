"""TASK-026/031. Differential for array stack joins on Windows x64, SDK 10.0.403.
python -B tests/compat/bcl_audit/array_joins.py --runtime FX --hosts HOSTS --out NEW
Optional --before HOSTS reproduces the old refusal on exactly the same DLL.
Build priority_plain and bcl_audit_host into HOSTS. FX must be the installed
Microsoft.NETCore.App/10.0.14 directory. Exit 0 requires both hosts to agree
with the oracle and to reject invalid joins without changing the output slot.
Check the original CoreLib dimension methods for rectangular reference and
numeric arrays and the two index clamps in Cells.
"""
import argparse
import json
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, digest, invoke
from decimal_scale import parse_events
from matrix_shape_linked import GET, LOWER, QUERIES, SHAPE, UPPER, check_dimensions
from migration import require
from scalar_cases import framework


METHODS = ("Rank", "Reverse", "Vector", "ThreeWay", "Cells", "RefWrite", "Bounds", "InvalidCast",
           "InvalidIndex", "StackRoot", "Empty", "Null", "Same")


def prepare(runtime, out):
    root = runtime.parents[2]
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    dll = out / "ArrayJoins.dll"
    cs = dll.with_suffix(".cs")
    cs.write_bytes(Path(__file__).with_name("ArrayJoins.cs.in").read_bytes())
    subprocess.run([root / "dotnet.exe", csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-optimize+", "-deterministic+", "-warnaserror+", "-out:" + str(dll),
                    "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll"), cs],
                   cwd=out, check=True, timeout=180)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                 "framework": {"name": "Microsoft.NETCore.App", "version": runtime.name}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="ascii")
    oracle = subprocess.run([root / "dotnet.exe", "exec", "--fx-version", runtime.name, dll],
                            cwd=out, capture_output=True, check=True, timeout=180)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "methods.tsv").write_bytes(oracle.stderr)
    rows, code = {}, {}
    for line in oracle.stdout.decode("ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), line)
        rows[name] = list(map(int, values))
    for line in oracle.stderr.decode("ascii").splitlines():
        name, token, il = line.split("\t")
        require(token.startswith("06") and name not in code, line)
        code[name] = token, bytes.fromhex(il)
    require(tuple(rows) == tuple(code) == METHODS, "oracle inventory")
    return dll, rows, code


def check_rows(results, rows, refused):
    for name, values in rows.items():
        for x, value in zip(INPUTS, values):
            sentinel = 2147483647 if value == -2147483648 else -2147483648
            expected = (sentinel, 3) if name in refused else (value, 0)
            require(results[name, x] == expected, (name, x, results[name, x], expected))


def joined_queries(partial):
    expected = []
    for name in (("Same", "Cells") if partial else METHODS):
        for x in INPUTS:
            calls = ()
            if name in {"Rank", "Reverse", "InvalidIndex"}:
                calls = SHAPE
            elif (name == "Vector" and x >= 0) or (name == "ThreeWay" and x != 0):
                calls = SHAPE
            elif name == "Cells":
                calls = (LOWER, UPPER, LOWER, LOWER if x < 0 else UPPER)
            elif (name == "RefWrite" and x < 0) or name == "Same":
                calls = (LOWER,)
            elif name == "Bounds":
                calls = (UPPER, GET) if 0 <= x < 2 else (UPPER, "!" + GET, GET, LOWER)
            elif name == "InvalidCast" and x >= 0:
                calls = (GET, UPPER)
            elif (name == "Empty" and x != 1) or (name == "Null" and x != 0):
                calls = SHAPE
            expected.extend(("Entry::" + name, token) for token in calls)
    return expected


def check_clamp(dll, code, trace, managed, partial=False):
    caller, il = code["Cells"]
    image = digest(dll)
    records = list(parse_events(line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()))
    queries = check_dimensions(image, trace, records, joined_queries(partial))
    events = [record for record in records if isinstance(record, tuple)]
    require(len(events) + len(queries) == len(records), "unclassified managed call")
    calls = [i for i, row in enumerate(trace) if row[2] == "20000" and row[3] not in QUERIES]
    require(len(calls) == len(events) == 2 * len(INPUTS), "managed call count")
    targets = [("06000675", "System.Math::Min"), ("06000667", "System.Math::Max")]
    for i, event, (token, name) in zip(calls, events, targets * len(INPUTS)):
        entry, source, owner, site, operand, target, method, label = event
        require((entry, source, owner, target, method, label) == ("Entry::Cells", image, caller,
                                                                 CORE, token, name), event)
        offset = int(site.removeprefix("IL_"), 16)
        require(operand.startswith("0A") and il[offset:offset+5] == b"\x28" + bytes.fromhex(operand)[::-1], event)
        require(i > 0 and trace[i-1] == [entry, site, "28", operand, entry, caller]
                and trace[i] == [name, site, "20000", token, entry, caller], event)


def invalid_caller(out, dll, code):
    # Replace only call operands. Never run the malformed image under the oracle.
    image = dll.read_bytes()
    exact = code["Same"][1][-6:-1]
    shape = code["Rank"][1][-6:-1]
    grid = code["Rank"][1][-11:-6]
    scalar = b"\x28" + bytes.fromhex(code["Same"][0])[::-1]
    require(len({exact, shape, grid, scalar}) == 4 and all(call[0] == 0x28 and call[4] == 6
            for call in (exact, shape, grid, scalar)), "review local MethodDef calls")
    for name in ("Rank", "Reverse", "Vector", "ThreeWay"):
        body = code[name][1]
        # Both incoming orders must require a cast to int[,]. The third-way
        # selection additionally rejects a scalar in place of the grid.
        old, new = (grid, scalar) if name == "ThreeWay" else (shape, exact)
        require(image.count(body) == 1 and body.count(old) == 1, "review IL for " + name)
        image = image.replace(body, body.replace(old, new))
    patched = out / "Invalid.dll"
    patched.write_bytes(image)
    return patched


def verify(runtime, hosts, out, before):
    require(runtime.name == "10.0.14", "runtime patch")
    images = framework(runtime)
    out.mkdir(parents=True)
    dll, rows, code = prepare(runtime, out)
    if before:
        old, _, prior = invoke(before, out, "before", images, dll, rows)
        check_rows(old, rows, set(METHODS) - {"Same"})
        log = (out / "before.priority_plain.log").read_text(encoding="utf-8")
        require(log.count("incompatible stack types at join") == (len(rows) - 1) * len(INPUTS)
                and not prior.stat().st_size,
                "baseline refusal")
    actual, trace, managed = invoke(hosts, out, "joined", images, dll, rows)
    check_rows(actual, rows, set())
    check_clamp(dll, code, trace, managed)
    bad = invalid_caller(out, dll, code)
    rejected = ("Rank", "Reverse", "Vector", "ThreeWay")
    selection = {name: rows[name] for name in (*rejected, "Same", "Cells")}
    actual, trace, managed = invoke(hosts, out, "invalid", images, bad, selection)
    check_rows(actual, selection, rejected)
    log = (out / "invalid.priority_plain.log").read_text(encoding="utf-8")
    for name in rejected:
        token, body = code[name]
        site = f"0x{token} IL_{len(body) - 6:04X}: operand type mismatch"
        require(log.count(site) == len(INPUTS), "wrong refusal site for " + name)
    require(not any(row[4].split("::")[-1] in rejected for row in trace), "executed invalid IL")
    check_clamp(bad, code, trace, managed, partial=True)
    print(f"PASS {digest(dll)} with {len(rows) * len(INPUTS)} matches, "
          f"{len(rejected) * len(INPUTS)} refusals and {2 * len(INPUTS)} recovery rows per host")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out", "before"):
        parser.add_argument("--" + option, type=Path, required=option != "before")
    options = parser.parse_args()
    verify(options.runtime.resolve(), options.hosts.resolve(), options.out.resolve(),
           options.before.resolve() if options.before else None)
