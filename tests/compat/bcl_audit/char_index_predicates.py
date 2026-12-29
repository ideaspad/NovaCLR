"""Check exact argument names for five indexed predicates on Windows .NET 10.0.14.

python -B tests/compat/bcl_audit/char_index_predicates.py --hosts HOSTS --runtime FX --out NEW
Add --before PRIOR to reproduce the 25 prior argument-name mismatches. The
positive and end-of-string paths are covered by char_cases.py's neighbors.
"""
import argparse
from pathlib import Path
import subprocess

from char_cases import INDEXED as OPS, TARGETS, indexed_predicate_events
from decimal_cases import INPUTS, PROJECT
from external_cases import build
from migration import require
from string_char_edges import CORE_SHA, MVID, digest, framework, invoke

PREFIX = "022D071F11287324000603026FE209000637071F152875240006"
SCALAR = "02036FE109000628"
PAIR = "031758026FE2090006341602036FE1090006020317586FE109000628"
ERRORS = ("null", "range", "null", "range", "range")


def code():
    methods = []
    for op in OPS:
        methods.append(f"""
    public static int {op}(int x)
    {{
        try {{ return char.{op}(Text(x), Index(x)) ? 1 : 0; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "s" ? -10 : -90; }}
        catch (ArgumentOutOfRangeException e) {{ return e.ParamName == "index" ? -11 : -91; }}
    }}""")
    return r"""using System;
using System.Reflection;

public static class Entry
{
    private static string Text(int x) => x == 0 || x == -1 ? null : x == 1 ? "" : "\uD800\uDC00";
    private static int Index(int x) => x == 0 || x == 1 ? 0 : x;
""" + "\n".join(methods) + """
    private static void Show(MethodInfo method)
    {
        var body = method.GetMethodBody();
        Console.Error.WriteLine(string.Join(" ", method.DeclaringType.FullName + "::" + method.Name,
            method.MetadataToken.ToString("X8"),
            Convert.ToHexString(method.Module.ResolveSignature(method.MetadataToken)),
            method.Attributes.ToString("D"), method.MethodImplementationFlags.ToString("D"),
            body.LocalSignatureMetadataToken == 0 ? "-" :
                Convert.ToHexString(method.Module.ResolveSignature(body.LocalSignatureMetadataToken)),
            Convert.ToHexString(body.GetILAsByteArray())));
    }

    public static void Main()
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        var c = typeof(char);
        Console.Error.WriteLine(c.Assembly.Location);
        Console.Error.WriteLine(c.Module.ModuleVersionId);
        foreach (var f in new Converter<int, int>[] { """ + ", ".join(OPS) + """ })
        {
            string op = f.Method.Name;
            Show(f.Method);
            Show(c.GetMethod(op, [typeof(string), typeof(int)]));
            Show(c.GetMethod(op, op == "IsSurrogatePair" ? [c, c] : [c]));
            Console.WriteLine("Entry\\t" + op + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, f)));
        }
    }
}
"""


def prepare(out):
    caller = build(out / "caller", "IndexNames", code(), "<OutputType>Exe</OutputType>" + PROJECT)
    run = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller], cwd=out,
                         check=True, capture_output=True, timeout=90)
    (out / "metadata.txt").write_bytes(run.stderr)
    (out / "oracle.tsv").write_bytes(run.stdout)
    return caller


def metadata(out, core):
    path, mvid, *records = (out / "metadata.txt").read_text(encoding="utf8").splitlines()
    require(digest(Path(path)) == digest(core) == CORE_SHA and mvid == MVID, "wrong CoreLib")
    oracle = (out / "oracle.tsv").read_text(encoding="ascii").splitlines()
    require(oracle == [f"Entry\t{op}\t-10\t-11\t-10\t-11\t-11" for op in OPS], "wrong reference")
    require(len(records) == 3 * len(OPS), "incomplete graph")
    leaves = {
        "IsControl": "021758207FFFFFFF5F1F20FE0316FE012A",
        "IsHighSurrogate": "022000D8000020FFDB000028350E00062A",
        "IsLowSurrogate": "022000DC000020FFDF000028350E00062A",
        "IsSurrogate": "022000D8000020FFDF000028350E00062A",
        "IsSurrogatePair": "022000D8000059032000DC0000590A066020FF030000FE0316FE012A",
    }
    owners = {}
    for i, (op, root) in enumerate(OPS.items()):
        local, indexed, primitive = records[3 * i:3 * i + 3]
        entry, token, sig, flags, impl, loc, body = local.split()
        require((entry, sig, flags, impl, loc) == ("Entry::" + op, "00010808", "150", "0", "070108"),
                "wrong caller definition")
        pair = op == "IsSurrogatePair"
        child = TARGETS[op][0]
        operand = int(child, 16).to_bytes(4, "little").hex().upper()
        expected = PREFIX + (PAIR if pair else SCALAR) + operand + ("2A162A" if pair else "2A")
        require(indexed == f"System.Char::{op} {root} 0002020E08 150 0 - {expected}", "wrong indexed IL")
        signature, locals_ = ("0002020303", "070109") if pair else ("00010203", "-")
        require(primitive == f"System.Char::{op} {child} {signature} 150 0 {locals_} {leaves[op]}",
                "wrong primitive IL")
        owners[op] = token, bytes.fromhex(body)
    return owners


def expected_traces(caller, owners, before):
    dispatch, events = [], []
    for op, root in OPS.items():
        entry = "Entry::" + op
        token, il = owners[op]

        def call(offset, opcode="28"):
            raw = f"{int.from_bytes(il[offset + 1:offset + 5], 'little'):08X}"
            require(il[offset] == int(opcode, 16) and raw[:2] == ("06" if offset < 12 else "0A"),
                    f"wrong caller instruction {op}/{offset}")
            dispatch.append([entry, f"IL_{offset:04X}", opcode, raw, entry, token])
            return raw

        for error in ERRORS:
            call(1)
            call(7)
            raw = call(12)
            if before:
                dispatch.append([entry, "IL_000C", "1005E", f"{TARGETS[op][1]:08X}", entry, token])
            else:
                dispatch.append(["System.Char::" + op, "IL_000C", "20001", root, entry, token])
                events.extend(indexed_predicate_events(entry, token, "IL_000C", raw, digest(caller), op,
                                                       error=error))
            caught = 0x17 if error == "null" else 0x31
            call(caught, "6F")
            dispatch.append([entry, f"IL_{caught:04X}", "10089", "0000000A", entry, token])
            call(caught + 10)
            dispatch.append([entry, f"IL_{caught + 10:04X}", "1000F", "00000000", entry, token])
    return dispatch, events


def compare(hosts, out, caller, owners, images, label, before=False):
    result = invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    check_result(caller, owners, label, before, *result)


def check_result(caller, owners, label, before, rc, stdout, stderr, traces):
    passed = [] if before else [f"PASS Entry::{op} 5" for op in OPS]
    failures = []
    if before:
        for op in OPS:
            for x, error in zip(INPUTS, ERRORS, strict=True):
                want, got = (-10, -90) if error == "null" else (-11, -91)
                failures.append(f"Entry::{op} input={x} expected={want} actual={got} status=0")
    require(rc == int(before) and stderr.decode().splitlines() == failures and
            stdout.decode().splitlines() == passed + ["NovaCLR priority methods=5 rows=25 exceptions=0"],
            label + " wrong exception type or ParamName")
    dispatch, events = expected_traces(caller, owners, before)
    for path, expected in zip(traces, (dispatch, events), strict=True):
        actual = [line.split("\t") for line in path.read_text(encoding="ascii").splitlines()]
        require(actual == expected, path.name + " wrong opcode, identity, service, throw or unwind")
    print(label, "25 mismatches reproduced" if before else "25 exact names matched",
          len(dispatch), "dispatch", len(events), "events", flush=True)


def verify(hosts, runtime, out, before=None):
    out.mkdir(parents=True)
    fx = framework(runtime)
    caller = prepare(out)
    owners = metadata(out, fx[1])
    paths = [caller, *fx, out / "metadata.txt", out / "oracle.tsv", Path(__file__)]
    for root in (before, hosts):
        if root:
            paths.extend(root / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p}\n" for p, h in hashes.items()), encoding="utf8")
    if before:
        compare(before, out, caller, owners, fx, "before", True)
    compare(hosts, out, caller, owners, fx, "candidate")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during verification")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(),
           args.before.resolve() if args.before else None)
