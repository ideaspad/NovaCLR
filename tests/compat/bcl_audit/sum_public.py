"""Differential probe of public Enumerable.Sum via C11 ABI v1.

From the source root in MSVC x64 Developer PowerShell run
python -B tests/compat/bcl_audit/sum_public.py --build RELEASE --runtime FX --out NEW
with novaclr.lib, SDK 10.0.403 and Windows x64 .NET 10.0.14 on AVX2.
Full and restored calls require default parity unless --policy portable
selects the four-lane software profile explicitly. Without System.Linq.dll
the old fallback is compared to software. Both differences are always kept.
Exit 1 for mismatches. This probe makes no claim about internal routes.
"""
import argparse
from collections import Counter
import csv
import json
import os
from pathlib import Path
import re
import subprocess

from external_cases import build
from migration import require
from sum_cases import digest
from sum_il import SDK, PATCH
from sum_trace import checked_images


HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -2147483648, 2147483647, 2)
LENGTHS = (7, 8, 9, 15, 16, 17, 23, 24, 25, 31, 32, 33, 39, 40, 41, 63, 64, 65)
OTHER = ("Filtered", "ReadOnly", "Opaque", "Cleanup", "NullSource", "CatchNull",
         "RecoverNull", "RecoverOverflow")
EXCEPTIONS = {"System.OverflowException": -2146233066, "System.ArgumentNullException": -2147467261}


def source():
    methods = {}
    for length in LENGTHS:
        # Shift the nonzero lane at each boundary. Opposite signs let both
        # signed extremes reach cancellation before or after overflow.
        first = min(6, (length - 1) % 8) if length >= 16 else 0
        last = min(length - 1, first + 8)
        for family, step in (("Up", 1), ("Down", -1)):
            for kind in ("Array", "List"):
                name = f"{kind}{family}{length}"
                setup = (f"var a = new int[{length}];" if kind == "Array" else
                         f"var a = new List<int>();\n        for (int i = 0; i < {length}; ++i) a.Add(0);")
                methods[name] = f"""public static int {name}(int x)
    {{
        {setup}
        a[{first}] = x;
        a[{first + 1}] = {step};
        a[{last}] = {-step};
        return Enumerable.Sum(a);
    }}"""
    names = [*methods, *OTHER]
    template = (HERE / "SumPublic.cs.in").read_text(encoding="utf-8")
    calls = "\n        ".join(f"Probe(nameof({n}), {n});" for n in names)
    code = template.replace("/* GENERATED METHODS */", "\n\n    ".join(methods.values()))
    return code.replace("/* GENERATED CALLS */", calls), names


def capture(out, label, command, **kwargs):
    p = subprocess.run(command, cwd=out, capture_output=True, timeout=300, **kwargs)
    (out / f"{label}.out").write_bytes(p.stdout)
    (out / f"{label}.err").write_bytes(p.stderr)
    require(p.returncode == 0, f"{label} exit {p.returncode}, see {out}")
    return p.stdout.decode("utf-8").splitlines(), p.stderr.decode("utf-8").splitlines()


def reference(out, dll, names, runtime, mode):
    env = dict(os.environ)
    if mode == "software":
        env["DOTNET_EnableHWIntrinsic"] = "0"
    rows, info = capture(out, mode, ["dotnet", "exec", "--fx-version", PATCH, dll], env=env)
    flags = "True 8 True" if mode == "default" else "False 4 False"
    require(len(info) == 3 and info[0] == f"{PATCH} {flags}" and
            Path(info[1]).samefile(runtime / "System.Linq.dll") and
            Path(info[2]).samefile(runtime / "System.Private.CoreLib.dll"), info)
    result = {n: [] for n in names}
    for (method, x), row in zip(((n, v) for n in names for v in INPUTS), rows, strict=True):
        name, raw, kind, value = row.split("\t")
        require(name == method and int(raw) == x, row)
        require(kind == "ok" or EXCEPTIONS.get(kind) == int(value), row)
        result[name].append((kind, int(value)))
    for name in names:
        if name.startswith("Array"):
            require(result[name] == result[name.replace("Array", "List")], name)
    return result


def observe(out, exe, dll, images, names, delay):
    linq = next(p for p in images if p.name == "System.Linq.dll")
    commands = [exe, linq if delay else "full", dll, *(p for p in images if not delay or p != linq)]
    phases = ("missing", "restored") if delay else ("full",)
    rows, errors = capture(out, phases[0], commands, input=("\n".join(names) + "\n").encode("ascii"))
    require(not errors, errors)
    actions = [*(("single", i) for i in range(len(INPUTS))), ("batch", -1), ("retry", 0)]
    sequence = ((phase, name, kind, i) for phase in phases for name in names for kind, i in actions)
    for (phase, name, kind, i), line in zip(sequence, rows, strict=True):
        p, n, k, row, status, data, diag = line.split("\t", 6)
        require((p, n, k, int(row)) == (phase, name, kind, i), line)
        values = list(map(int, data.split(",")))
        require(len(values) == (len(INPUTS) if kind == "batch" else 1), line)
        require(bool(diag) == (int(status) != 0), line)
        yield phase, name, kind, i, int(status), values, diag


def match(expected, status, values, diagnostic, batch):
    for index, (kind, _) in enumerate(expected):
        if kind != "ok":
            rows = re.findall(r"\brow=(\d+)\b", diagnostic)
            return (status == 6 and re.search(rf"\b{re.escape(kind)}\b", diagnostic) is not None
                    and re.search(r"\bIL_[0-9a-fA-F]+\b", diagnostic) is not None
                    and rows == ([str(index)] if batch else []))
    return status == 0 and values == [v for _, v in expected]


def compare(out, records, refs, hashes, policy="default"):
    require(policy in ("default", "portable"), "unknown hardware policy")
    checks = Counter()
    failures = Counter()
    default_diffs = Counter()
    software_diffs = Counter()
    seen = {}
    with (out / "comparison.tsv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("phase", "method", "action", "input", "default", "software",
                         "status", "output", "diagnostic", "default_match", "software_match",
                         "consistent", "pass"))
        for phase, name, action, i, status, values, diag in records:
            batch = action == "batch"
            default, software = [r[name] if batch else [r[name][i]] for r in refs]
            checks[phase, action] += 1
            matches_default = match(default, status, values, diag, batch)
            matches_software = match(software, status, values, diag, batch)
            default_diffs[phase, action] += int(not matches_default)
            software_diffs[phase, action] += int(not matches_software)
            current = (status, values, diag)
            consistent = True
            if action == "retry":
                consistent = current == seen[phase, name, "single", 0]
            if phase == "restored":
                consistent &= current == seen["full", name, action, i]
            seen[phase, name, action, i] = current
            # Missing LINQ may still execute the existing native subset. This
            # observation is intentionally separate from both loaded runs.
            use_software = phase == "missing" or policy == "portable"
            ok = consistent and (matches_software if use_software else matches_default)
            if not ok:
                failures[phase, action] += 1
            writer.writerow((phase, name, action, "all" if batch else INPUTS[i], default, software,
                             status, values, diag, int(matches_default), int(matches_software),
                             int(consistent), int(ok)))
    summary = {f"{p}.{a}": dict(checks=checks[p, a], failures=failures[p, a],
                                reference="software" if p == "missing" or policy == "portable" else "default",
                                default_differences=default_diffs[p, a],
                                software_differences=software_diffs[p, a])
               for p, a in checks}
    print(json.dumps(summary))
    (out / "summary.json").write_text(json.dumps(dict(summary=summary, sha256=hashes, policy=policy), indent=2),
                                      encoding="utf-8")
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("build", "runtime", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--policy", choices=("default", "portable"), default="default")
    args = parser.parse_args()
    out, runtime = args.out.resolve(), args.runtime.resolve()
    out.mkdir(parents=True)
    require(not any(k.upper() in ("DOTNET_ENABLEHWINTRINSIC", "COMPLUS_ENABLEHWINTRINSIC")
                    for k in os.environ), "unset hardware overrides")
    images = checked_images(runtime)
    lib = args.build.resolve() / "novaclr.lib"
    exe = out / "sum_public.exe"
    original = digest(lib)
    subprocess.run(["cl", "/nologo", "/std:c11", "/W4", "/WX", "/MD", "/Idocs/contracts",
                    f"/Fo{out / 'sum_public.obj'}", f"/Fe{exe}", HERE / "sum_public.c", lib],
                   check=True, timeout=240)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    code, names = source()
    dll = build(out / "caller", "SumPublic", code,
                "<OutputType>Exe</OutputType><LangVersion>14</LangVersion></PropertyGroup>")
    files = [*images, dll, exe, lib]
    hashes = {p.name: digest(p) for p in files}
    require(hashes[lib.name] == original, "library changed during build")
    refs = [reference(out, dll, names, runtime, mode) for mode in ("default", "software")]
    for name in names:
        for x, hardware, software in zip(INPUTS, refs[0][name], refs[1][name], strict=True):
            boundary = re.fullmatch(r"(Array|List)(Up|Down)(\d+)", name)
            differs = bool(boundary and int(boundary[3]) >= 32 and x in (-2147483648, 2147483647))
            require((hardware != software) == differs, f"unexpected reference shape {name}({x})")
    records = list(observe(out, exe, dll, images, names, False))
    # A direct call is the first external LINQ operation in every dependency probe.
    delayed = ["ArrayUp31", "ListDown31", "ArrayUp32", "ListDown32", "ArrayDown33",
               "ListUp33", "NullSource", "CatchNull", "RecoverNull", "RecoverOverflow"]
    records.extend(observe(out, exe, dll, images, delayed, True))
    require(hashes == {p.name: digest(p) for p in files}, "input drift")
    return compare(out, records, refs, hashes, args.policy)


if __name__ == "__main__":
    raise SystemExit(main())
