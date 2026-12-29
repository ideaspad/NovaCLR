"""TASK-028/031  local narrow enum vectors on the public i32 entry.

Run with --runtime Microsoft.NETCore.App/10.0.14 --native priority_plain.exe [--out NEW].
Only the unmodified C# fixture runs on the reference VM. Additional images check
the verifier's exact local type and opcode contract using the same consumer.
"""

import argparse
from contextlib import ExitStack
from pathlib import Path
import json
import subprocess
import tempfile


OWNER = "NarrowEnumArrayCases"
METHODS = ("AliasAndCopy", "Bounds", "NullAndEmpty", "PassAndReturn", "PlainControl",
           "SameWidth", "SignedByte", "SignedShort", "UnsignedByte", "UnsignedShort")
ORACLE = r"""
using System;
using System.Reflection;

int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
var fixture = typeof(NarrowEnumArrayCases);
foreach (string name in args)
{
    var method = fixture.GetMethod(name, BindingFlags.Public | BindingFlags.Static);
    var call = method.CreateDelegate<Converter<int, int>>();
    Console.WriteLine($"{fixture.Name}\t{name}\t" + string.Join("\t", Array.ConvertAll(inputs, call)));
    Console.Error.WriteLine($"{name} {method.MetadataToken:X8} " +
                            Convert.ToHexString(method.GetMethodBody().GetILAsByteArray()));
}
"""


def require(valid, message):
    if not valid:
        raise ValueError(message)


def prepare(runtime, out, source):
    require(runtime.name == "10.0.14", "expected the pinned Microsoft.NETCore.App patch")
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / "NarrowEnumArrays.dll"
    oracle = out / "Oracle.cs"
    oracle.write_text(ORACLE, encoding="utf-8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-parallel-", "-langversion:14",
                    "-deterministic+", "-optimize+", "-warnaserror+", "-out:" + str(dll),
                    "-r:" + str(refs / "System.Runtime.dll"), "-r:" + str(refs / "System.Console.dll"),
                    source, oracle], cwd=out, check=True, timeout=180)
    framework = {"name": "Microsoft.NETCore.App", "version": runtime.name}
    options = {"tfm": "net10.0", "rollForward": "Disable", "framework": framework}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps({"runtimeOptions": options}), encoding="ascii")
    run = subprocess.run([dotnet, "--fx-version", runtime.name, dll, *METHODS], cwd=out,
                         check=True, capture_output=True, timeout=180)
    (out / "cases.tsv").write_bytes(run.stdout)
    (out / "methods.txt").write_bytes(run.stderr)
    code = {}
    for row in run.stderr.decode("ascii").splitlines():
        name, token, body = row.split()
        require(name not in code and token.startswith("06"), "invalid oracle method")
        code[name] = token, bytes.fromhex(body)
    require(tuple(code) == METHODS, "missing method bodies")
    return dll, code


def reject_inputs(dll, code):
    image = dll.read_bytes()
    invalid = {}
    # Both overloads accept a byte-backed enum vector. Substitute the other
    # MethodDef and keep the array allocation, argument and stack depth intact.
    body = code["SameWidth"][1]
    left = body[-16:-11]
    right = body[-7:-2]
    require(left != right and all(call[0] == 0x28 and call[4] == 6 for call in (left, right)),
            "review the Select overload call sites")
    for name, old, new, reason in [
        ("SameWidth", left, right, "operand type mismatch"),
        ("SignedByte", bytes.fromhex("90 28"), bytes.fromhex("91 28"), "wrong narrow enum element opcode"),
        ("UnsignedShort", bytes.fromhex("d1 9d"), bytes.fromhex("d1 9c"), "wrong narrow enum element opcode"),
    ]:
        token, body = code[name]
        require(image.count(body) == 1 and body.count(old) == 1, "review IL for " + name)
        offset = body.index(old) + (1 if name == "UnsignedShort" else 0)
        invalid[name] = f"0x{token} IL_{offset:04X}: {reason}"
        image = image.replace(body, body.replace(old, new))
    patched = dll.with_name("Invalid.dll")
    patched.write_bytes(image)
    return patched, invalid


def replay(runtime, native, dll, rejected):
    out = dll.parent
    loads = [arg for name in ("System.Runtime.dll", "System.Private.CoreLib.dll") for arg in ("--load", runtime / name)]
    result = subprocess.run([native, *loads, dll, out / "cases.tsv"], cwd=out, capture_output=True, timeout=180)
    (out / (dll.stem + ".log")).write_bytes(result.stderr + result.stdout)
    normal = [f"PASS {OWNER}::{name} 5" for name in METHODS if name not in rejected]
    normal.append(f"NovaCLR priority methods={len(METHODS)} rows={5 * len(METHODS)} exceptions=0")
    require(result.returncode == int(bool(rejected)) and result.stdout.decode("ascii").splitlines() == normal,
            f"unexpected output, inspect {dll.stem}.log")
    errors = result.stderr.decode("utf-8")
    require(errors.count("status=3") == len(rejected) * 5 and "sentinel overwritten" not in errors,
            "unexpected status or changed sentinel")
    for name, site in rejected.items():
        require(errors.count(f"{OWNER}::{name} input=") == 5 and errors.count(site) == 5, "wrong refusal for " + name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path)
    for key in ("native", "runtime"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("NarrowEnumArrays.cs"))
    options = parser.parse_args()
    root = options.runtime.resolve()
    host = options.native.resolve()
    with ExitStack() as stack:
        if options.out is None:
            workdir = stack.enter_context(tempfile.TemporaryDirectory())
            options.out = Path(workdir) / "run"
        options.out.mkdir(parents=True)
        assembly, methods = prepare(root, options.out.resolve(), options.source.resolve())
        replay(root, host, assembly, {})
        damaged, failures = reject_inputs(assembly, methods)
        replay(root, host, damaged, failures)
        print(f"PASS {len(methods) * 5} matches, {len(failures) * 5} refusals, "
              f"{(len(methods) - len(failures)) * 5} unaffected rows")
