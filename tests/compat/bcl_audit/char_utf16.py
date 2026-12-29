"""TASK-032. Compare a Char predicate on all 65536 UTF-16 units.

python -B tests/compat/bcl_audit/char_utf16.py --hosts DIR --runtime FX --out NEW
Use --predicate IsDigit, IsUpper or IsLower for the category predicates and
--audit to repeat on the audit host without tracing. Run char_whitespace.py
or char_categories.py separately to verify the exact linked dispatch and trace.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest
from external_cases import build
from math_cases import choose
from migration import require
from scalar_cases import args, framework


PREDICATES = ("IsWhiteSpace", "IsDigit", "IsLower", "IsUpper", "IsLetter", "IsLetterOrDigit",
              "IsNumber", "IsPunctuation", "IsSeparator", "IsSymbol")


def fixture(out, predicate="IsWhiteSpace"):
    require(predicate in PREDICATES, "unsupported Char predicate")
    # Packing is lossless. The final two groups repeat the first 64 code units
    # because the host tests five inputs for each entry.
    methods, names, calls = [], [], []
    for i in range(0, 2048, len(INPUTS)):
        firsts = [32 * ((i + k) % 2048) for k in range(len(INPUTS))]
        name = f"Bits{i}"
        names.append(name)
        methods.append(f"""
    public static int {name}(int x) {{
        int start = {choose(list(map(str, firsts)))};
        int result = 0;
        for (int j = 0; j < 32; ++j) {{
            if (char.{predicate}((char)(start + j))) result |= 1 << j;
        }}
        return result;
    }}
""")
        calls.append(f"        Row(nameof({name}), {name});")
    code = "using System;\npublic static class Entry {\n" + "".join(methods) + r"""
    static void Row(string name, Converter<int, int> fn) {
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, fn)));
    }

    public static void Main() {
        Console.Error.WriteLine(typeof(object).Assembly.Location);
""" + "\n".join(calls) + "\n    }\n}\n"
    caller = build(out / "caller", "CharSweep", code, "<OutputType>Exe</OutputType>" + PROJECT)
    return caller, names


def verify(hosts, runtime, out, predicate="IsWhiteSpace", audit=False):
    fx = framework(runtime)
    out.mkdir(parents=True)
    caller, names = fixture(out, predicate)
    programs = {"plain": hosts / "priority_plain.exe"}
    if audit:
        programs["audit"] = hosts / "bcl_audit_host.exe"
    paths = [caller, *programs.values(), *fx, Path(__file__)]
    hashes = {p: digest(p) for p in paths}
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            capture_output=True, timeout=180, check=True)
    require(digest(Path(oracle.stderr.decode("utf8").strip())) == CORE, "reference CoreLib mismatch")
    words = []
    for name, line in zip(names, oracle.stdout.decode("ascii").splitlines(), strict=True):
        owner, method, *values = line.split("\t")
        require((owner, method) == ("Entry", name) and len(values) == len(INPUTS), "reference rows")
        words.extend(int(value) & 0xffffffff for value in values)
    require(len(words) == 2050 and words[2048:] == words[:2], "incomplete code unit groups")
    cases = out / "cases.tsv"
    cases.write_bytes(oracle.stdout)
    hashes[cases] = digest(cases)
    expected = [f"PASS Entry::{name} 5" for name in names]
    expected.append("NovaCLR priority methods=410 rows=2050 exceptions=0")
    for label, host in programs.items():
        run = subprocess.run([host, *args(fx), caller, cases], capture_output=True, timeout=480)
        (out / (label + ".log")).write_bytes(run.stdout + run.stderr)
        lines = run.stdout.decode("utf8").splitlines()
        require(run.returncode == 0 and not run.stderr and lines == expected,
                f"{predicate} code unit mismatch, see {label}.log")
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.name}\n" for p, h in hashes.items()), encoding="ascii")
    print("PASS 65536 UTF-16 units and two repeated 32-unit groups",
          predicate, "+".join(programs), "positive", sum(word.bit_count() for word in words[:2048]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--predicate", choices=PREDICATES, default="IsWhiteSpace")
    parser.add_argument("--audit", action="store_true")
    options = parser.parse_args()
    verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve(),
           options.predicate, options.audit)
