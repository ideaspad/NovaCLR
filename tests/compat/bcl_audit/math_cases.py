"""TASK-054 x64 numeric differential, independent of dispatch trace encoding.

python -B tests/compat/bcl_audit/math_cases.py --hosts HOSTS --runtime FX --out NEW
Requires the .NET 10 SDK, locked 10.0.14 runtime and both priority hosts.
Exit 0 requires matching oracle results and rejection of incomplete dependencies.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework


SIGNED = {"sbyte": 8, "short": 16, "int": 32, "long": 64, "nint": 64}
UNSIGNED = {"byte": 8, "ushort": 16, "uint": 32, "ulong": 64, "nuint": 64}
REAL = {"float": 32, "double": 64}
TYPES = SIGNED | UNSIGNED | REAL
INPUTS = ("0", "1", "-1", "int.MinValue", "int.MaxValue")


def choose(values):
    require(len(values) == len(INPUTS), "five input values required")
    return "".join(f"x == {key} ? {value} : " for key, value in zip(INPUTS, values[:-1])) + values[-1]


def cast(kind, number):
    return f"unchecked(({kind})({number}))"


def integer_cases(owner, operation, kind):
    width = TYPES[kind]
    if kind in SIGNED:
        limit = 1 << (width - 1)
        values = [0, 1, -1, -limit, limit - 1]
        bounds = (-2, 3)
    else:
        limit = 1 << (width - 1)
        values = [0, 1, 2 * limit - 1, limit, limit - 1]
        bounds = (1, limit + 17)
    value = choose([cast(kind, number) for number in values])
    target = f"{owner}.{operation}"
    if operation == "Abs":
        yield "Limits", f"{target}({value})", "OverflowException"
        yield "InRange", f"{target}({cast(kind, 'x % 97')})", None
    elif operation == "CopySign":
        # Only the positive sign should overflow for the most negative magnitude.
        yield "Positive", f"{target}({value}, {cast(kind, 1)})", "OverflowException"
        yield "Negative", f"{target}({value}, {cast(kind, -1)})", None
    else:
        low, high = [cast(kind, n) for n in bounds]
        yield "Limits", f"{target}({value}, {low}, {high})", None
        yield "Equal", f"{target}({value}, {high}, {high})", None
        yield "Reversed", f"{target}({value}, {high}, {low})", "ArgumentException"


def real_cases(owner, operation, kind):
    # Avoid numeric casts of NaNs. Both the 52-bit and 23-bit fractions are observed.
    if kind == "float":
        convert, bits = "Int32BitsToSingle", "int"
        signaling = 0x7F800123
        samples = [[0, 0x80000000, 0xFFC12345, 0xFF800000, 0x7F800000],
                   [0x7FC54321, 0x80000001, 0xC0490FDB, 0x40490FDB, 0x3F800000]]
    else:
        convert, bits = "Int64BitsToDouble", "long"
        signaling = 0x7FF0000000000123
        samples = [[0, 0x8000000000000000, 0xFFF81234ABCD5678, 0xFFF0000000000000, 0x7FF0000000000000],
                   [0x7FF8DEAD00000001, 0x8000000000000001, 0xC00921FB54442D18, 0x400921FB54442D18,
                    0x3FF0000000000000]]

    def number(patterns):
        raw = choose([cast(bits, f"0x{n:X}UL") for n in patterns])
        return f"BitConverter.{convert}({raw})"

    target = f"{owner}.{operation}"
    for i, patterns in enumerate(samples):
        if i and operation == "CopySign":
            patterns = [*patterns[:2], signaling, *patterns[3:]]
        value = number(patterns)
        if operation == "Abs":
            yield f"Bits{i}", f"{target}({value})", None
        elif operation == "CopySign":
            sign = number([samples[0][n] for n in (1, 0, 2 if i else 4, 0, 2)])
            yield f"Bits{i}", f"{target}({value}, {sign})", None
        else:
            # Math.Clamp(-0, +0, 2) retains -0. Single/Double.Clamp instead yield +0.
            yield f"Bits{i}", f"{target}({value}, {-2 if i else 0}, 2)", None
    if operation == "Clamp":
        value = number(samples[1])
        yield "NaNMinimum", f"{target}({value}, {kind}.NaN, 2)", None
        yield "NaNMaximum", f"{target}({value}, -2, {kind}.NaN)", None
        yield "Reversed", f"{target}({value}, 2, -2)", "ArgumentException"


def targets(group):
    for kind in TYPES:
        if group != "primitives":
            yield "Math", "Clamp", kind
            if kind not in UNSIGNED:
                yield "Math", "Abs", kind
            if kind == "float":
                yield "MathF", "Abs", kind
                yield "MathF", "CopySign", kind
            if kind == "double":
                yield "Math", "CopySign", kind
        if group in ("all", "main" if kind == "int" else "primitives"):
            yield kind, "Clamp", kind
            if kind not in UNSIGNED:
                yield kind, "Abs", kind
                yield kind, "CopySign", kind


def methods(selected):
    for owner, operation, kind in selected:
        cases = real_cases if kind in REAL else integer_cases
        for label, expression, error in cases(owner, operation, kind):
            if kind in REAL:
                # Observe the returned payload without calling the migrated signed bit conversions.
                expression = f"BitConverter.ToInt{REAL[kind]}(BitConverter.GetBytes({expression}), 0)"
            # Each i32 entry observes a complete word. A folded checksum could hide sign loss.
            words = [("Low", expression)]
            if TYPES[kind] == 64:
                words.append(("High", f"((ulong){expression} >> 32)"))
            for word, value in words:
                name = f"{owner}_{operation}_{kind}_{label}_{word}"
                body = f"return unchecked((int){value});"
                if error:
                    body = f"try {{ {body} }} catch ({error} e) {{ return e.HResult; }}"
                yield name, f"    public static int {name}(int x) {{ {body} }}"


def prepare(fx, out, selected):
    generated = list(methods(selected))
    entries = dict(generated)
    require(len(entries) == len(generated), "duplicate caller name")
    source = "\n".join(entries.values())
    writer = "\n".join(f"        Write(nameof({name}), {name});" for name in entries)
    caller = build(out / "caller", "MathCases", """using System;
public static class Entry
{
""" + source + """
    private static void Write(string name, Converter<int, int> method)
    {
        int[] inputs = [""" + ", ".join(INPUTS) + """];
        Console.WriteLine("Entry\\t" + name + "\\t" + string.Join("\\t", Array.ConvertAll(inputs, method)));
    }
    public static void Main()
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14")
            throw new InvalidOperationException("Expected .NET 10.0.14 x64");
        Console.Error.WriteLine(typeof(object).Assembly.Location);
""" + writer + """
    }
}""", "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
           "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>")
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=60, check=True)
    core = Path(oracle.stderr.decode("utf-8").strip())
    require(hashlib.sha256(core.read_bytes()).digest() == hashlib.sha256(fx[1].read_bytes()).digest(),
            "oracle CoreLib differs from loaded CoreLib")
    cases = out / "cases.tsv"
    cases.write_bytes(oracle.stdout)
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    require([r[1] for r in rows if len(r) == 7 and r[0] == "Entry"] == list(entries)
            and len(rows) == len(entries), "incomplete .NET oracle")
    return caller, cases, len(rows)


def verify(hosts, runtime, out, group):
    fx = framework(runtime)
    out.mkdir(parents=True)
    selected = list(targets(group))
    require(len(set(selected)) == len(selected) == {"main": 25, "primitives": 23, "all": 48}[group],
            "overload list drift")
    caller, cases, count = prepare(fx, out, selected)
    print(f"Oracle {group}: {len(selected)} overloads, {count} entries, {count * 5} input rows")

    def invoke(host, label, images, *traces):
        proc = subprocess.run([hosts / (host + ".exe"), *args(images), caller, cases, *traces],
                              capture_output=True, timeout=180)
        log = proc.stdout + proc.stderr
        (out / (label + ".log")).write_bytes(log)
        require(b"sentinel overwritten" not in log, f"{label}: output corrupted")
        return proc.returncode, log

    plain = invoke("priority_plain", "plain", fx)
    audit = invoke("bcl_audit_host", "audit", fx, out / "dispatch.tsv", out / "managed.tsv")
    # Keep the missing-dependency evidence even when an old host disagrees with the oracle.
    controls = {name: invoke("priority_plain", name, deps)
                for name, deps in (("absent", []), ("no-core", fx[:1]), ("no-facade", fx[1:]))}
    require(plain == audit, f"host outputs differ, see {out}")
    require(plain[0] == 0 and f"methods={count} rows={count * 5} exceptions=0".encode() in plain[1],
            f"numeric differential failed, see {out / 'plain.log'}")
    print("PASS signed and unsigned limits, exception catches, floating point raw bits on both hosts")
    for name, (status, log) in controls.items():
        refused = log.count(b"status=5")
        require(status == 1 and refused == count * 5, f"{name}: rejected {refused}/{count * 5} rows")
    print("PASS all migrated callers refused missing dependencies without fallback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--group", choices=("main", "primitives", "all"), default="all")
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.group)
