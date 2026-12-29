"""Exercise Decimal.Create in closed methods and generic owners.

Run decimal_create_integer.py first and pass its output via --reference.
This reuses the physical CoreLib bodies and MethodSpec resolutions decoded by
that test. The caller DLL is independent and has five generic call sites.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, IMAGES, INPUTS, PROJECT, answers, digest, invoke
from decimal_create_integer import KINDS, MODES, frames, inspect
from external_cases import build
from migration import require


# The argument ring exercises two different closures in each caller, including
# signed and unsigned inputs of the same width. The last two columns identify
# the CLR overload and constructor in the locked Windows x64 CoreLib.
SOURCES = {
    "byte": ("Byte", "060003D0", "06000389"),
    "sbyte": ("SByte", "060003D1", "06000388"),
    "char": ("Char", "060003D4", "06000389"),
    "short": ("Int16", "060003D2", "06000388"),
    "ushort": ("UInt16", "060003D3", "06000389"),
    "int": ("Int32", "060003D5", "06000388"),
    "uint": ("UInt32", "060003D6", "06000389"),
    "long": ("Int64", "060003D7", "0600038A"),
    "ulong": ("UInt64", "060003D8", "0600038B"),
    "nint": ("IntPtr", "060003D7", "0600038A"),
    "nuint": ("UIntPtr", "060003D8", "0600038B"),
}


def generate():
    code = ["using System;", "using System.Numerics;", "public static class Entry {"]
    modes = [mode.removeprefix("Create") for mode in MODES]
    for op in modes:
        code.append(f"public static int {op}<T>(T x,int n) where T: INumberBase<T>"
                    f" => decimal.GetBits(decimal.Create{op}<T>(x))[n];")
    code.append("""public static class Cell<T> where T: INumberBase<T> {
 public static int Pair<U>(T x,U y) where U: INumberBase<U> {
   var a=decimal.CreateChecked<T>(x);
   var b=decimal.CreateSaturating<U>(y);
   return decimal.GetBits(a)[0] ^ decimal.GetBits(b)[0] ^ decimal.GetBits(a)[3] ^ decimal.GetBits(b)[3];
 }
}""")
    cases = {}
    tags = list(SOURCES)
    for tag, other in zip(tags, tags[1:] + tags[:1]):
        for op in modes:
            name = op + tag
            cases[name] = [(op, tag), (op, other)]
            code.append(f"public static int {name}(int x) => {op}(({tag})x,0) ^ {op}(({other})x,3);")
        name = "Pair" + tag
        cases[name] = [("Checked", tag), ("Saturating", other)]
        code.append(f"public static int {name}(int x) => Cell<{tag}>.Pair(({tag})x,({other})x);")
    code.append(r"""static void Emit(string name,Converter<int,int> method){
  int[] x=[0,1,-1,int.MinValue,int.MaxValue];
  Console.WriteLine("Entry\t"+name+"\t"+string.Join("\t",Array.ConvertAll(x,method)));
}
public static void Main(){""")
    code.extend(f'Emit("{name}",{name});' for name in cases)
    code.append("}}")
    return "\n".join(code), cases


def prepare(out, code):
    caller = build(out / "caller", "DecimalScopes", code, "<OutputType>Exe</OutputType>" + PROJECT)
    oracle = subprocess.check_output(["dotnet", "exec", "--fx-version", "10.0.14", caller], timeout=90)
    (out / "oracle.tsv").write_bytes(oracle)
    return caller


def check(out, hosts, label, images, caller, rows, cases, reference, previous):
    actual, dispatch, path = invoke(hosts, out, label, images, caller, rows)
    for name, values in rows.items():
        expected = [(n, 0) for n in values]
        if previous:
            expected = [(sentinel, 3) for sentinel, _ in answers(name, values, "reject")]
        require([actual[name, x] for x in INPUTS] == expected, f"{label}/{name} wrong result or sentinel")
    if previous:
        require(not dispatch and not path.stat().st_size, "rejected closure has events")
        return

    _, sites, bodies, specs = reference
    events = [row.split("\t") for row in path.read_text().splitlines()]
    history = iter(events)
    hits = Counter()
    client = digest(caller)
    observed = []
    for i, row in enumerate(dispatch):
        if row[2] == "20000":
            require(i and len(row) == 6, "missing original caller")
            observed.append((dispatch[i - 1], row))
    routes = iter(observed)
    closed = {}
    operators = iter([row[6] for row in events if row[8] == "enter" and
                      row[7] in ("System.Decimal::op_Implicit", "System.Decimal::.ctor")])
    for name, pair in cases.items():
        for _ in INPUTS:
            for op, tag in pair:
                source, overload, ctor = SOURCES[tag]
                mode = "Create" + op
                raw, route = next(routes)
                owner = "Entry+Cell`1::Pair" if name.startswith("Pair") else "Entry::" + op
                _, offset, opcode, member, entry, method = raw
                _, _, _, target, callee, _ = sites[mode + source + "Word0"]
                require(raw[0] == owner and opcode == "28" and member.startswith("2B") and
                        entry == "Entry::" + name and method.startswith("06"), "wrong generic caller")
                require(route == [callee, offset, "20000", target, entry, method], "wrong closed route")
                closed.setdefault((owner, op), set()).add((method, offset, member))
                site = method, offset, member, target, callee, None
                frames(name, (mode, source), site, history, client, CORE, bodies, specs, hits)
                require((next(operators), next(operators)) == (overload, ctor), "wrong closed overload")
    require(len(closed) == 5 and all(len(locations) == 1 for locations in closed.values()),
            "physical call site changed")
    require(next(history, None) is None and next(routes, None) is None and next(operators, None) is None,
            "unexpected extra Decimal.Create event")
    print(f"{label} methods={len(cases)} rows={len(actual)} roots={len(observed)} enters={hits.total()}")


def verify(hosts, runtime, reference, out, before):
    out.mkdir(parents=True)
    images = [runtime / name for name in IMAGES]
    require(all(digest(p) == IMAGES[p.name] for p in images), "wrong implementation images")
    direct = {f"{mode}{kind}Word{i}": (mode, kind) for kind in KINDS for mode in MODES for i in range(4)}
    decoded = inspect(reference, direct)
    code, cases = generate()
    caller = prepare(out, code)
    oracle = [line.split("\t") for line in (out / "oracle.tsv").read_text().splitlines()]
    rows = {name: list(map(int, values)) for _, name, *values in oracle}
    require(list(rows) == list(cases) and len(oracle) == len(rows) and
            all(len(r) == 7 and r[0] == "Entry" for r in oracle), "wrong Decimal.Create reference rows")
    if before:
        check(out, before, "before", images, caller, rows, cases, decoded, True)
    check(out, hosts, "normal", images, caller, rows, cases, decoded, False)
    check(out, hosts, "reverse", list(reversed(images)), caller, rows, cases, decoded, False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "reference", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    verify(**vars(parser.parse_args()))
