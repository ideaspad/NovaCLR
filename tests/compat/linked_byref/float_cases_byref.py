"""Check float and double by-reference parameters across two application libraries.

Run with --hosts DIR --runtime FX --out NEW. Use --source DIR for an external
fixture directory and --replay DIR to reuse the pinned caller and both oracle runs.
"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "bcl_audit"))
from decimal_cases import CORE, INPUTS, answers, digest, invoke
from migration import require
from scalar_cases import framework
from sum_il import SDK, PATCH


MEMBERS = ("Edit32", "Edit64", "Mixed", "Overlap", "Owned", "Raw32", "Raw64",
           "TrigBits32", "TrigBits64", "Trig32", "Trig64")


def build(runtime, source, directory):
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = sdk / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    common = [dotnet, csc, "-nologo", "-nostdlib+", "-langversion:14", "-optimize+", "-deterministic+",
              "-warnaserror+", *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]]
    references = []
    for name in ("FloatLeaf", "FloatBridge", "FloatEntry"):
        code = (source / (name + ".cs")).read_text(encoding="utf8")
        target = "library"
        if name == "FloatEntry":
            target = "exe"
            code += "\nclass Oracle { static void Main() {\n"
            code += "int[] inputs = new int[] {" + ", ".join(map(str, INPUTS)) + "};\n"
            for key in MEMBERS:
                code += f'Console.WriteLine("{key}\\t" + string.Join("\\t", Array.ConvertAll(inputs, Entry.{key})));\n'
            code += "} }\n"
        path = directory / (name + ".cs")
        path.write_text(code, encoding="utf8", newline="\n")
        output = name + ".dll"
        subprocess.run([*common, "-target:" + target, "-out:" + output, *references, path.name], cwd=directory,
                       capture_output=False, check=True, timeout=120)
        references.append("-r:" + output)
    config = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (directory / "FloatEntry.runtimeconfig.json").write_text(json.dumps(config), encoding="utf8")
    for tier in ("0", "1"):
        env = {k: v for k, v in os.environ.items()
               if k.upper() not in ("DOTNET_TIEREDCOMPILATION", "COMPLUS_TIEREDCOMPILATION")}
        env["DOTNET_TieredCompilation"] = tier
        proc = subprocess.run([dotnet, "FloatEntry.dll"], cwd=directory, env=env, capture_output=True,
                              timeout=60, check=True)
        (directory / ("oracle-" + tier + ".tsv")).write_bytes(proc.stdout)


def observations(out):
    require((out / "oracle-0.tsv").read_bytes() == (out / "oracle-1.tsv").read_bytes(), "oracle differs")
    rows = {}
    for row in (out / "oracle-0.tsv").read_text().splitlines():
        name, *values = row.split("\t")
        require(len(values) == len(INPUTS) and name not in rows, "bad row")
        rows[name] = list(map(int, values))
    require(tuple(rows) == MEMBERS, "wrong cases")
    return rows


# Only the NovaCLR hosts open these private variants. Prefix each unique IL
# or signature sequence with enough context to identify the intended overload.
# label, entry, image, old, byte offset, replacement, expected status
INVALID = (
    ("read-r8-as-r4", "Edit64", "FloatLeaf", "03024f5702024f", 2, "4e", 3),
    ("store-r4-as-r8", "Edit32", "FloatLeaf", "03024e5602024e", 3, "57", 3),
    ("readonly-write", "Edit32", "FloatLeaf", "03024e5602024e", 4, "04", 3),
    ("read-out", "Edit64", "FloatLeaf", "03024f5702024f", 1, "03", 3),
    ("unassigned-out", "Edit32", "FloatLeaf", "03024e5602024e", 0, "02", 3),
    ("forward-readonly", "Edit64", "FloatBridge", "020304280800000a2a", 0, "04", 3),
    ("forward-out-as-ref", "Edit32", "FloatBridge", "020304280700000a2a", 0, "03", 3),
    ("same-width-int", "Edit64", "FloatEntry", "0900030d100d100d100d", 5, "0a", 5),
    ("different-width", "Edit32", "FloatLeaf", "0900030c100c100c100c", 5, "0d", 5),
    ("pointer", "Edit64", "FloatLeaf", "0900030d100d100d100d", 4, "0f", 5),
    ("mismatched-tuple", "Trig32", "FloatEntry", "09000115111d020c0c0c", 5, "09", 5),
)


def guards(hosts, out, inputs, rows, libraries):
    for label, key, assembly, prefix, offset, replacement, status in INVALID:
        images = {name: inputs / (name + ".dll") for name in ("FloatEntry", "FloatBridge", "FloatLeaf")}
        original = images[assembly].read_bytes()
        prefix = bytes.fromhex(prefix)
        replacement = bytes.fromhex(replacement)
        require(original.count(prefix) == 1 and offset + len(replacement) <= len(prefix), label + " moved")
        index = original.index(prefix) + offset
        target = out / label / images[assembly].name
        target.parent.mkdir()
        target.write_bytes(original[:index] + replacement + original[index + len(replacement):])
        images[assembly] = target
        deps = [images["FloatBridge"], images["FloatLeaf"]]
        if key.startswith("Trig"):
            deps.extend(libraries)
        actual, calls, trace = invoke(hosts, out, label, deps, images["FloatEntry"], {key: rows[key]})
        wanted = [(sentinel, status) for sentinel, _ in answers(key, rows[key], "reject")]
        require([actual[key, x] for x in INPUTS] == wanted, label + " rejected differently")
        require(not calls and not trace.stat().st_size, label + " unexpected execution")


def expected_calls(key):
    """Expected target identities per input. Execution order and nesting are checked separately."""
    wide = key.endswith("64")
    if key.startswith("Trig"):
        trig = "System.Math::SinCos" if wide else "System.MathF::SinCos"
        yield trig, 0x629 if wide else 0x6AE, "enter"
        yield "System.Runtime.CompilerServices.RuntimeHelpers::IsKnownConstant", 0x8133, "enter"
        yield trig, 0x62F if wide else 0x6B4, "service"
        yield "System.ValueTuple`2::.ctor", 0x2A7F, "enter"
    elif key.startswith("Raw"):
        for name, target in (("Assign", 5), ("Read", 7)):
            yield "Borrow.FloatBridge::" + name, target + wide + 1, "enter"
            yield "Borrow.FloatLeaf::" + name, target + wide, "enter"
    elif key == "Owned":
        yield "Borrow.FloatBridge::Owned", 5, "enter"
        yield "Borrow.FloatLeaf::Edit", 2, "enter"
        yield "Borrow.FloatLeaf::Edit", 1, "enter"
    else:
        target = ("Edit32", "Edit64", "Mixed", "Overlap").index(key) + 1
        for owner in ("FloatBridge", "FloatLeaf"):
            yield "Borrow." + owner + "::" + key.removesuffix("32").removesuffix("64"), target, "enter"
    if key.startswith(("Raw", "TrigBits")):
        method = "DoubleToInt64Bits" if wide else "SingleToInt32Bits"
        yield "System.BitConverter::" + method, 0xD49 if wide else 0xD4B, "enter"
        yield "System.Runtime.CompilerServices.Unsafe::BitCast", 0x8369, "service"


def validate(inputs, rows, actual, dispatch, trace):
    roots = {"Entry::" + name: "06%06X" % i for i, name in enumerate(rows, 1)}
    caller = digest(inputs / "FloatEntry.dll")
    bridge = digest(inputs / "FloatBridge.dll")
    leaf = digest(inputs / "FloatLeaf.dll")
    events = {name: [] for name in roots}
    stack = []
    for line in trace.read_text().splitlines():
        entry, owner, token, site, operand, target, method, callee, mode = line.split("\t")
        require(entry in roots and re.fullmatch(r"IL_[0-9A-F]+", site), "wrong root or IL")
        edge = (entry, owner, token, site, operand, target, method, callee)
        if mode == "return":
            require(stack and stack.pop() == edge, "unmatched return")
            continue
        parent = stack[-1][5:7] if stack else (caller, roots[entry])
        require((owner, token) == parent and (not stack or entry == stack[-1][0]), "wrong caller")
        library = (bridge if callee.startswith("Borrow.FloatBridge::") else
                   leaf if callee.startswith("Borrow.FloatLeaf::") else CORE)
        require(target == library and method.startswith("06"), "wrong callee image")
        if library == leaf:
            require(owner == bridge, "forwarding bypassed")
        if mode == "enter":
            stack.append(edge)
        else:
            require(mode == "service" and owner == CORE, "unexpected service")
        events[entry].append((callee, int(method, 16) - 0x06000000, mode))
    require(not stack, "unfinished calls")
    for key, expected in rows.items():
        entry = "Entry::" + key
        require([actual[key, x] for x in INPUTS] == [(value, 0) for value in expected], key + " result")
        require(events[entry] == list(expected_calls(key)) * len(INPUTS), key + " wrong IL calls")
        sites = [row for row in dispatch if row[4] == entry]
        require(not any(row[2] == "100E5" for row in sites), key + " legacy MathScalar")
        root = next(expected_calls(key))
        require(sum(row[0] == root[0] and row[2:4] == ["20000", "06%06X" % root[1]]
                    for row in sites) == len(INPUTS), key + " missing linked dispatch")


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    runtime, hosts, out = (p.resolve() for p in (args.runtime, args.hosts, args.out))
    libraries = framework(runtime)
    out.mkdir(parents=True)
    inputs = args.replay.resolve() if args.replay else out
    if not args.replay:
        build(runtime, args.source, inputs)
    rows = observations(inputs)
    images = [inputs / "FloatBridge.dll", inputs / "FloatLeaf.dll", *libraries]
    actual, calls, trace = invoke(hosts, out, "positive", images, inputs / "FloatEntry.dll", rows)
    validate(inputs, rows, actual, calls, trace)
    guards(hosts, out, inputs, rows, libraries)
    print(f"{len(actual)} positive, {len(INVALID) * len(INPUTS)} rejected, "
          f"{len(calls)} dispatch rows, {len(trace.read_text().splitlines())} managed events per audit run")


if __name__ == "__main__":
    main()
