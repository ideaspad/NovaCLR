"""Compare .NET 10.0.14 exception behavior with both NovaCLR interpreter hosts.

From the repository root, use python -B tests/compat/bcl_audit/exception_cases.py
--hosts <priority bin> --runtime <10.0.14> --out <new directory>.
The .NET 10 SDK builds the same three images for all runs. Exit zero means
all checks passed. Use --baseline only to reproduce the phase-two failures.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess

from external_cases import build
from migration import require
from scalar_cases import args, framework, reference


TAIL = """
using System;
namespace Third;

public static class Calc
{
    public static int Abs(int x) => Math.Abs(x);
    public static int Clamp(int x) => Math.Clamp(9, x, 0);
}
"""

MIDDLE = """
using System;
namespace Second;

public static class Calc
{
    public static int Abs(int x) => Third.Calc.Abs(x);
    public static int Clamp(int x) => Third.Calc.Clamp(x);

    public static int Handle(int x)
    {
        int result = 1;
        try { result = Third.Calc.Abs(x); }
        catch (ArgumentException) { result = -7; }
        catch (OverflowException) { result = 41; }
        finally { result = unchecked(result * 11 + 3); }
        return result;
    }

    public static int Rethrow(int x)
    {
        try { return Third.Calc.Clamp(x); }
        catch (ArgumentException) { throw; }
    }
}
"""

# The oracle serializes one row for every method in each group. The C host
# runs all five invocations per row in a single context, even after a fault.
CAUGHT = ("DirectAbs", "DirectClamp", "ChainAbs", "ChainClamp", "FilterOrder",
          "RethrowIdentity", "Recover", "MiddleCatch", "MiddleRethrow")
ESCAPES = ("EscapeAbs", "EscapeClamp", "ReadEffects", "AfterFailure")
CALLER = r"""
using System;
using System.Globalization;
using Second;

public static class Entry
{
    private static int Observe(Exception error)
    {
        if (error.InnerException != null || error.GetBaseException() != error) return -1;
        string text = error.Message;
        int hash = error.HResult;
        for (int i = 0; i < text.Length; i++) hash = unchecked(hash * 31 + text[i]);
        return hash;
    }

    public static int DirectAbs(int x)
    {
        try { return Math.Abs(x); }
        catch (OverflowException error) { return Observe(error); }
    }

    public static int DirectClamp(int x)
    {
        try { return Math.Clamp(9, x, 0); }
        catch (ArgumentOutOfRangeException) { return -2; }
        catch (ArgumentException error) { return error.ParamName == null ? Observe(error) : -3; }
    }

    public static int ChainAbs(int x)
    {
        try { return Calc.Abs(x); }
        catch (OverflowException error) { return Observe(error); }
    }

    public static int ChainClamp(int x)
    {
        try { return Calc.Clamp(x); }
        catch (ArgumentOutOfRangeException) { return -2; }
        catch (ArgumentException error) { return error.ParamName == null ? Observe(error) : -3; }
    }

    public static int FilterOrder(int x)
    {
        int order = 1;
        try
        {
            try { order += Calc.Clamp(x); }
            finally { order = order * 10 + 3; }
        }
        catch (ArgumentException) when ((order = order * 10 + 2) > 0 && x == 1)
        {
            order = order * 10 + 4;
        }
        catch (ArgumentException) { order = order * 10 + 5; }
        return order;
    }

    public static int RethrowIdentity(int x)
    {
        Exception original = null;
        try
        {
            try { return Calc.Abs(x); }
            catch (OverflowException error)
            {
                original = error;
                throw;
            }
        }
        catch (ArithmeticException error) { return error == original ? Observe(error) : -4; }
    }

    public static int Recover(int x)
    {
        try { return Calc.Abs(x); }
        catch (OverflowException) { return Calc.Abs(-42); }
    }

    public static int MiddleCatch(int x) => Calc.Handle(x);

    public static int MiddleRethrow(int x)
    {
        try { return Calc.Rethrow(x); }
        catch (ArgumentException error) { return Observe(error); }
    }

    private static int effects;

    public static int EscapeAbs(int x)
    {
        effects++;
        try { return unchecked(Calc.Abs(x) + effects); }
        finally { effects += 10; }
    }

    public static int EscapeClamp(int x)
    {
        effects++;
        try { return unchecked(Calc.Clamp(x) + effects); }
        finally { effects += 10; }
    }

    public static int ReadEffects(int x) => effects;
    public static int AfterFailure(int x) => Calc.Abs(x == int.MinValue ? -1 : x);

    private static void Write(string name, Converter<int, int> method)
    {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.Write("Entry\t" + name);
        foreach (int x in inputs)
        {
            try { Console.Write("\t" + method(x)); }
            catch (Exception error)
            {
                Console.Error.WriteLine($"{name}\t{x}\t{error.GetType().FullName}");
                Console.Write("\t0");
            }
        }
        Console.WriteLine();
    }

    public static void Main()
    {
        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
        CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
"""

EXPECTED = [
    ("EscapeAbs", "-2147483648", "System.OverflowException"),
    ("EscapeClamp", "1", "System.ArgumentException"),
    ("EscapeClamp", "2147483647", "System.ArgumentException"),
]
# Caller.dll in this fixture uses call to Middle.dll after incrementing effects.
# The host invokes individual rows, so there is no batch row prefix.
CALL_SITE = {
    "EscapeAbs": "0x0600000B IL_000D",
    "EscapeClamp": "0x0600000C IL_000D",
}
# The method and throw offset belong to the exact CoreLib locked by framework().
ORIGIN = {
    "System.OverflowException": ("0x06000639 IL_000A", "ThrowNegateTwosCompOverflow"),
    "System.ArgumentException": ("0x06000693 IL_001B", "ThrowMinMaxException"),
}


def prepare(out):
    out.mkdir(parents=True)
    properties = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType></PropertyGroup>"
    tail = build(out / "tail", "Tail", TAIL, properties)
    middle = build(out / "middle", "Middle", MIDDLE, properties + reference("Tail", "tail"))
    writer = "".join(f"        Write(nameof({name}), {name});\n" for name in CAUGHT + ESCAPES)
    caller = build(out / "caller", "Caller", CALLER + writer + "    }\n}\n",
                   "<OutputType>Exe</OutputType>" + properties + reference("Middle", "middle"))
    sdk = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                         capture_output=True, check=True, timeout=60)
    (out / "oracle-errors.tsv").write_bytes(sdk.stderr)
    failures = [tuple(s.split("\t")) for s in sdk.stderr.decode("utf-8").splitlines()]
    require(failures == EXPECTED, failures)
    rows = sdk.stdout.splitlines(keepends=True)
    require(tuple(s.decode().split("\t")[1] for s in rows) == CAUGHT + ESCAPES, rows)
    (out / "cases.tsv").write_bytes(b"".join(rows[:len(CAUGHT)]))
    (out / "escapes.tsv").write_bytes(b"".join(rows[len(CAUGHT):]))
    return caller, middle, tail


def invoke(host, images, caller, out, group):
    stem = host.stem + "-" + group
    traces = []
    if host.stem == "bcl_audit_host":
        traces = [out / (stem + "-" + suffix + ".tsv") for suffix in ("raw", "managed")]
    result = subprocess.run([host, *args(images), caller, out / (group + ".tsv"), *traces],
                            capture_output=True, timeout=120)
    raw = result.stdout + result.stderr
    (out / (stem + ".log")).write_bytes(raw)
    return result.returncode, raw.decode("utf-8")


def check_baseline(group, status, log):
    # Phase two accepted direct Int32 intrinsics but reported generic messages.
    # External handlers were rejected before execution and wrote no effects.
    names = CAUGHT if group == "cases" else ESCAPES
    require(status == 1 and f"methods={len(names)} rows={len(names) * 5} exceptions=0" in log, log)
    rejected = re.findall(r"^Entry::(\w+) input=-?\d+ .* status=5", log, flags=re.MULTILINE)
    external = [name for name in names if not name.startswith("Direct") and name != "ReadEffects"]
    require(rejected == [name for name in external for _ in range(5)], log)
    mismatch = re.findall(r"^Entry::(\w+) input=(-?\d+) .* actual=(-?\d+) status=0", log, flags=re.MULTILINE)
    if group == "cases":
        require([(name, x) for name, x, _ in mismatch] == [
            ("DirectAbs", "-2147483648"), ("DirectClamp", "1"), ("DirectClamp", "2147483647")], log)
    else:
        require(len(mismatch) == 5 and all(name == "ReadEffects" and value == "0"
                                          for name, _, value in mismatch), log)
    require(log.count("status=") == len(rejected) + len(mismatch), log)


def check_escapes(status, log):
    require(status == 1 and f"methods={len(ESCAPES)} rows={5 * len(ESCAPES)} exceptions=3" in log, log)
    # A thrown call uses the oracle's zero placeholder, so the C host must
    # leave its INT32_MIN sentinel and report both module-qualified sites.
    errors = re.findall(r"^Entry::(\w+) input=(-?\d+) expected=0 actual=-2147483648 status=6\r?\n"
                        r"  invoke: ([^\r\n]+)", log, flags=re.MULTILINE)
    expected = []
    for name, x, reason in EXPECTED:
        site, helper = ORIGIN[reason]
        expected.append((name, x, f"{CALL_SITE[name]}: {reason} [Caller.dll!Entry.{name}] "
                                  f"origin={site} [System.Private.CoreLib.dll!System.Math.{helper}]"))
    require(errors == expected and log.count("status=") == len(expected), log)
    require("PASS Entry::ReadEffects 5" in log and "PASS Entry::AfterFailure 5" in log, log)


def verify(hosts, runtime, out, baseline):
    fx = framework(runtime)
    caller, middle, tail = prepare(out)
    images = [middle, tail, *fx]
    binaries = [hosts / name for name in ("priority_plain.exe", "bcl_audit_host.exe")]
    manifest = [caller, *images, *binaries, out / "cases.tsv", out / "escapes.tsv", out / "oracle-errors.tsv"]
    (out / "inputs.sha256").write_text("".join(
        f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in manifest), encoding="utf-8")
    results = {group: [invoke(host, images, caller, out, group) for host in binaries]
               for group in ("cases", "escapes")}
    for group, (plain, audit) in results.items():
        require(plain == audit, f"plain and audit differ for {group}")
        status, log = plain
        require("sentinel overwritten" not in log, log)
        if baseline:
            check_baseline(group, status, log)
        elif group == "cases":
            require(status == 0 and f"methods={len(CAUGHT)} rows={5 * len(CAUGHT)} exceptions=0" in log, log)
        else:
            check_escapes(status, log)
        print("PASS", "phase-two baseline" if baseline else ".NET 10.0.14 differential", group)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(), options.baseline)
