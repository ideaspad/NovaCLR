"""Check exception details, rethrow identity and recovery from real Sign IL.

Use --hosts REMOVED --runtime FX --out FRESH with the two .NET 10.0.14 x64
NovaCLR hosts. Managed expectations come from a separate reference process.
The neutral exception text is measured by length and a UTF-16 checksum.
"""
import argparse
from collections import Counter
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, digest, invoke
from external_cases import build
from float_signs import SIGN, core_events
from migration import require
from priority_replay import parse_events
from scalar_cases import framework


PROBES = {
    "Length": "return ex.Message.Length;",
    "HResult": "return ex.HResult;",
    "Text": """string message = ex.Message;
        int h = 0;
        for (int i = 0; i < message.Length; i++) h = unchecked(h * 31 + message[i]);
        return h;""",
    "Identity": """try { throw; }
        catch (ArithmeticException second) { return object.ReferenceEquals(ex, second) ? 1 : 0; }""",
    "Recovered": "return TYPE.Sign((TYPE)x);",
}


def prepare(out):
    code = ["using System;", "public static class Entry {"]
    rows = []
    for kind in ("Single", "Double"):
        for probe, action in PROBES.items():
            method = kind + "_" + probe
            code.append(f"""    public static int {method}(int x) {{
        try {{ return {kind}.Sign({kind}.NaN); }}
        catch (ArithmeticException{"" if probe == "Recovered" else " ex"}) {{ {action.replace("TYPE", kind)} }}
    }}""")
            rows.append(f"        Row(nameof({method}), {method});")
    code.append(r"""    public static void Main() {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        System.Globalization.CultureInfo.CurrentUICulture = System.Globalization.CultureInfo.InvariantCulture;
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        void Row(string name, Converter<int,int> f) {
            Console.WriteLine("Entry\t" + name + "\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }""")
    caller = build(out / "caller", "SignDetails", "\n".join([*code, *rows, "    }", "}"]),
                   "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                          capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(proc.stdout)


def verify(hosts, runtime, fixture, out):
    caller = fixture / "caller/bin/Release/net10.0/SignDetails.dll"
    oracle = fixture / "oracle.tsv"
    fx = framework(runtime)
    paths = [caller, oracle, *fx, hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {p: digest(p) for p in paths}
    rows = {}
    for line in oracle.read_text(encoding="ascii").splitlines():
        owner, name, *values = line.split("\t")
        require(owner == "Entry" and name not in rows and len(values) == len(INPUTS), "invalid Sign oracle")
        rows[name] = list(map(int, values))
    require(rows.keys() == {kind + "_" + p for kind in ("Single", "Double") for p in PROBES},
            "incomplete Sign exception inventory")
    actual, dispatch, log = invoke(hosts, out, "details", fx, caller, rows)
    for name, values in rows.items():
        require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], "wrong " + name)
    counts = Counter()
    for frame in parse_events(line.split("\t") for line in log.read_text(encoding="utf8").splitlines()):
        if not hasattr(frame, "row") or frame.row[6] not in {SIGN[k][2] for k in ("Single", "Double")}:
            continue
        entry, source, _, _, _, target, token, name = frame.row
        key = entry.removeprefix("Entry::")
        kind, probe = key.split("_")
        require(key in rows and source == hashes[caller] and target == CORE and token == SIGN[kind][2] and
                name == f"System.{kind}::Sign", "wrong Sign exception identity")
        failure = probe != "Recovered" or counts[key] % 2 == 0
        require(frame.outcome == ("unwind" if failure else "return"), "unexpected Sign outcome")
        nested = [list(e.row) + [e.event] for e in frame.events()][1:-1]
        require(nested == list(core_events(entry, kind, failure)), "wrong Sign exception path")
        counts[key] += 1
    require(counts == {name: len(INPUTS) * (2 if name.endswith("_Recovered") else 1) for name in rows},
            "missing or duplicate Sign frame")
    require(all(digest(p) == h for p, h in hashes.items()), "changed Sign input")
    print("PASS Sign exception probes", len(actual), "rows", len(dispatch), "dispatches", counts.total(), "roots")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    prepare(args.out)
    verify(args.hosts, args.runtime, args.out, args.out)
