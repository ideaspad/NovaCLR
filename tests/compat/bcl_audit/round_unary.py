"""Check unary Round against .NET 10.0.14 x64, including nested original IL.

Run with --hosts DIR --runtime FX --out NEW. Use --replay DIR to reuse a
previously generated caller and its two reference observations.
"""

import argparse
import json
import os
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, answers, digest, invoke
from float_cases import ORACLE
from math_cases import choose
from migration import require
from round_graph import Graph, TARGETS, bitcast
from scalar_cases import framework
from sum_il import SDK, PATCH


# Keep the oracle operands as integer words, including NaN payloads and -0.
BITS = {
    32: (0, 0x80000000, 0x3F000000, 0xBF000000, 0x3FC00000,
         0xBFC00000, 0x40200000, 0xC0200000, 0x3EFFFFFF, 0x3F000001,
         1, 0x80000001, 0x4AFFFFFF, 0x4B000000, 0xCB000001,
         0x7F800000, 0xFF800000, 0x7FC12345, 0xFFA54321, 0x7F7FFFFF),
    64: (0, 0x8000000000000000, 0x3FE0000000000000, 0xBFE0000000000000, 0x3FF8000000000000,
         0xBFF8000000000000, 0x4004000000000000, 0xC004000000000000, 0x3FDFFFFFFFFFFFFF, 0x3FE0000000000001,
         1, 0x8000000000000001, 0x432FFFFFFFFFFFFF, 0x4330000000000000, 0xC330000000000001,
         0x7FF0000000000000, 0xFFF0000000000000, 0x7FF8123456789ABC, 0xFFF0000000000BAD, 0x7FEFFFFFFFFFFFFF),
}
def methods():
    for owner, (width, *_) in TARGETS.items():
        kind, cast = ("Single", "int") if width == 32 else ("Double", "long")
        for start in range(0, len(BITS[width]), len(INPUTS)):
            group = BITS[width][start:start + len(INPUTS)]
            raw = choose([f"unchecked(({cast})0x{v:X}UL)" for v in group])
            arg = f"BitConverter.Int{width}BitsTo{kind}({raw})"
            result = f"BitConverter.{kind}ToInt{width}Bits({owner}.Round(value))"
            for word in ("Lo", "Hi") if width == 64 else ("Lo",):
                name = f"{owner}_{start}_{word}"
                expr = result if word == "Lo" else f"((ulong){result} >> 32)"
                yield name, (owner, group, word), (
                    f"public static int {name}(int x) {{ var value = {arg}; return unchecked((int){expr}); }}"
                )
        small = "(x % 17) * " + ("0.5f" if width == 32 else "0.5")
        for route in ("Only", "Digits"):
            name = f"{owner}_{route}"
            extra = ", 1" if route == "Digits" else ""
            yield name, (owner, None, route), f"public static int {name}(int x) => (int){owner}.Round({small}{extra});"


def source(spec, oracle=ORACLE):
    text = ["using System;", "public static class Entry {", *(body for _, _, body in spec), oracle,
            *(f"Row(nameof({name}), {name});" for name, _, _ in spec), "}", "}"]
    return "\n".join(text) + "\n"


def prepare(runtime, out, spec, oracle=ORACLE):
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = sdk / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    caller = out / "RoundCases.dll"
    path = out / "RoundCases.cs"
    path.write_text(source(spec, oracle), encoding="utf-8", newline="\n")
    subprocess.run([dotnet, csc, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+", "-deterministic+",
                    "-warnaserror+", "-out:RoundCases.dll", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))],
                    path.name], cwd=out, check=True, timeout=120)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    caller.with_suffix(".runtimeconfig.json").write_text(json.dumps(config), encoding="utf-8")
    previous = None
    for tier in ("0", "1"):
        env = {k: v for k, v in os.environ.items()
               if k.upper() not in ("DOTNET_TIEREDCOMPILATION", "COMPLUS_TIEREDCOMPILATION")}
        env["DOTNET_TieredCompilation"] = tier
        proc = subprocess.run([dotnet, caller], env=env, cwd=out, capture_output=True, check=True, timeout=60)
        data = proc.stdout, proc.stderr
        (out / f"reference-{tier}.tsv").write_bytes(proc.stdout)
        (out / f"sites-{tier}.tsv").write_bytes(proc.stderr)
        require(previous is None or data == previous, "rounding reference mismatch")
        previous = data
    return caller


def observations(caller, spec, count=32, oracle=ORACLE):
    directory = caller.parent
    require(caller.with_suffix(".cs").read_text() == source(spec, oracle), "rounding source changed")
    lines = (directory / "reference-0.tsv").read_text().splitlines()
    require(lines == (directory / "reference-1.tsv").read_text().splitlines(), "reference mismatch")
    core, *metadata = (directory / "sites-0.tsv").read_text(encoding="utf-8").splitlines()
    require(len(lines) == len(spec) == count and digest(Path(core)) == CORE, "wrong reference")
    require((directory / "sites-0.tsv").read_bytes() == (directory / "sites-1.tsv").read_bytes(),
            "different reference sites")
    rows, sites = {}, {}
    for (name, _, _), line in zip(spec, lines):
        owner, method, *values = line.split("\t")
        require(owner == "Entry" and method == name and len(values) == len(INPUTS), "missing reference row")
        rows[name] = list(map(int, values))
        sites[name] = []
    for line in metadata:
        name, *site = line.split("\t")
        sites[name].append(site)
    return rows, sites


def audit(caller, spec, sites, dispatch, trace, bare=False):
    app = digest(caller)
    calls, expected = [], []
    for name, (owner, group, word), _ in spec:
        entry = "Entry::" + name
        width, unary, control, *_ = TARGETS[owner]
        single = width == 32
        tag = "0C" if single else "0D"
        digits = word == "Digits"
        root = control if digits else unary
        signature = ("0002" + tag + tag + "08") if digits else ("0001" + tag + tag)
        operands = [(root, "System." + owner + "::Round", signature)]
        if group:
            operands.insert(0, ("06000D4C", "System.BitConverter::Int32BitsToSingle", "00010C08") if single
                            else ("06000D4A", "System.BitConverter::Int64BitsToDouble", "00010D0A"))
            operands.append(("06000D4B", "System.BitConverter::SingleToInt32Bits", "0001080C") if single
                            else ("06000D49", "System.BitConverter::DoubleToInt64Bits", "00010A0D"))
        require([tuple(x[3:]) for x in sites[name]] == operands, "wrong original calls in " + name)
        for index in range(len(INPUTS)):
            for i, (method, at, member, target, label, _) in enumerate(sites[name]):
                calls.append([entry, at, "28", member, entry, method])
                if group and not i:
                    calls.append([entry, at, "100A3", "0000003C" if single else "0000003D", entry, method])
                elif bare:
                    calls.append([entry, at, "100E5", "000006" + tag, entry, method])
                else:
                    calls.append([label, at, "20000", target, entry, method])
                    frame = [entry, app, method, at, member, CORE, target, label]
                    if target == root:
                        body = Graph(entry, owner).children(2 if digits else 1, group[index] if group else 0)
                    else:
                        body = [bitcast(entry, target, "2B000237" if single else "2B000235")]
                    expected.extend([frame + ["enter"], *body, frame + ["return"]])
    require(calls == dispatch, "unexpected entry dispatch")
    actual = [row.split("\t") for row in trace.read_text(encoding="utf-8").splitlines()]
    require(expected == actual, "unexpected or missing CoreLib call")
    return len(calls), len(expected)


def run(hosts, runtime, out, replay=None):
    images = framework(runtime)
    spec = list(methods())
    caller = replay / "RoundCases.dll" if replay else prepare(runtime, out, spec)
    rows, sites = observations(caller, spec)
    print("RoundCases", digest(caller), "CoreLib", CORE)
    for label, dependencies in (("linked", images), ("partial", images[:1]), ("bare", [])):
        selected = spec if label == "linked" else [item for item in spec if item[1][2] == "Only"]
        wanted = {name: rows[name] for name, _, _ in selected}
        actual, dispatch, trace = invoke(hosts, out, label, dependencies, caller, wanted)
        for name, values in wanted.items():
            correct = answers(name, values, "reject") if label == "partial" else [(v, 0) for v in values]
            require([actual[name, x] for x in INPUTS] == correct, f"wrong {label} result at {name}")
        if label == "partial":
            require(not dispatch and not trace.read_bytes(), "incomplete registry executed calls")
            print(label, len(actual), "rejected")
        else:
            calls, events = audit(caller, selected, sites, dispatch, trace, label == "bare")
            print(label, len(actual), "rows", calls, "dispatch", events, "managed events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for field in ("hosts", "runtime", "out", "replay"):
        parser.add_argument("--" + field, type=Path, required=field != "replay")
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    run(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.replay and args.replay.resolve())
