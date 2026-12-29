"""Capture .NET 10.0.14 x64 Clamp words, exceptions and actual dispatch, independent of migration state.

python -B tests/compat/bcl_audit/decimal_scale.py --hosts HOSTS --runtime FX --out NEW [--strict]
Requires Python 3.11+, .NET 10 SDK and both priority hosts. Output must not exist.
Default exit 0 means complete capture, including mismatches. --strict also requires zero mismatches.
plan.tsv describes paths implied by the locked IL. Only checked events count as runtime hits.
In coverage.tsv, x=0 at D10PosL and D28NegR exercises 2 or 4 alignment rounds in CoreLib
with a final table index of 1. D09 and D18 require BigMul but no table. D28 with x=MinValue
overflows before the lookup. Counts of zero mean no matching IL/service event was observed.
"""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
from pathlib import Path
import re
import subprocess
import sys

from external_cases import build
from math_cases import choose
from migration import ROOT, require
from scalar_cases import args

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from linked_events import LinkedFrame, parse_events

CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)
GAPS = (0, 1, 8, 9, 10, 18, 28)
LIMIT = (1 << 96) - 1
CHARACTERS = 65


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def table(path, header, rows):
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(header.split())
        writer.writerows(rows)


def decimal(value, scale, negative):
    require(0 <= value <= LIMIT and 0 <= scale <= 28, "invalid decimal parts")
    words = [(value >> shift) & 0xffffffff for shift in (0, 32, 64)]
    parts = ",".join(str(n if n < 1 << 31 else n - (1 << 32)) for n in words)
    return f"new decimal({parts},{str(negative).lower()},{scale})"


def plan(coefficient, difference):
    # Forecast only. VarDecCmpSub IL_0051 consumes 9 digits at a time, using
    # a table for a shorter final step. IL_008F exits on >96-bit magnitude.
    rounds, table_index = 0, 0
    while difference:
        step = min(9, difference)
        rounds += 1
        if step < 9:
            table_index = step
        coefficient *= 10 ** step
        if coefficient > LIMIT:
            return rounds, table_index, rounds
        difference -= step
    return rounds, table_index, 0


def matrix():
    for gap in GAPS:
        power = 10 ** gap
        valid = LIMIT // power - 1
        # x=0 is tied even when the encodings differ. +/-1 perturb one coefficient unit.
        # MinValue overflows on step one, MaxValue on the final step if gap > 0.
        pairs = [(valid, valid * power + i) for i in (0, 1, -1)]
        pairs += [(LIMIT, 1), (LIMIT // power + 1, LIMIT)] if gap else [(LIMIT, 1), (1, LIMIT)]
        for negative in (False, True):
            for coarse_first in (True, False):
                label = f"D{gap:02}" + ("Neg" if negative else "Pos") + ("L" if coarse_first else "R")
                for x, (coarse, fine) in zip(INPUTS, pairs):
                    a, b = (coarse, 0), (fine, gap)
                    left, right = (a, b) if coarse_first else (b, a)
                    value = decimal(*left, negative)
                    bound = decimal(*right, negative)
                    # The opposite bound is zero. Exactly one comparison is between
                    # nonzero same-sign operands at Math.Clamp IL_0012 or IL_001D.
                    lo, hi = (bound, "0m") if negative else ("0m", bound)
                    yield label, x, (value, lo, hi), ("IL_0012" if negative else "IL_001D",
                          gap, "L" if coarse_first else "R", "-" if negative else "+", *plan(coarse, gap))
    negative, positive = decimal(0, 28, True), decimal(0, 4, False)
    for x, triple in zip(INPUTS, [(negative, positive, positive), (positive, negative, negative),
                                  (negative, "-1m", "1m"), ("-1m", negative, positive),
                                  ("1m", negative, positive)]):
        yield "Zeros", x, triple, ("zero", "", "", "", 0, 0, 0)


def cases(out):
    groups = defaultdict(list)
    paths = []
    for label, x, triple, proof in matrix():
        groups[label].append(triple)
        paths.append((label, x, *triple, *proof))
    table(out / "plan.tsv", "case input value minimum maximum compare_il scale_gap coarse_side "
          "sign predicted_bigmul_pairs predicted_table_index overflow_round", paths)
    for owner in ("decimal", "Math"):
        for label, triples in groups.items():
            arguments = ", ".join(choose(values) for values in zip(*triples))
            for word in range(4):
                name = owner + label + "Word" + str(word)
                body = f"return decimal.GetBits({owner}.Clamp({arguments}))[{word}];"
                yield name, "scale", owner, body
        # Sign reversal is a short comparison. Same-sign bounds need an 8-digit power.
        for group, bounds in (("Sign", "1.0000m, -0.50m"), ("Scaled", "1.0000000000m, 0.50m")):
            name = owner + group
            prefix = "try { return decimal.GetBits(" + owner + ".Clamp(0m, " + bounds + "))[0]; } "
            prefix += "catch (ArgumentException e) { "
            yield name + "HResult", "reverse", owner, prefix + "return e.HResult; }"
            yield name + "Param", "reverse", owner, prefix + "return e.ParamName == null ? -1 : e.ParamName.Length; }"
            yield name + "Length", "reverse", owner, prefix + "return e.Message.Length; }"
            for i in range(0, CHARACTERS, 5):
                offset = choose([str(pos) for pos in range(i, i + 5)])
                code = prefix + f"int k = {offset}; string s = e.Message; return k < s.Length ? s[k] : -1; }}"
                yield name + "Char" + str(i), "reverse", owner, code
    # A separately reported positive control keeps Int32 service frames out of Decimal totals.
    yield "Control", "control", "Math", ("try { return Math.Clamp(x, 1, -1); } "
                                          "catch (ArgumentException e) { return e.HResult; }")


ORACLE = r"""
    private static void Write(string method, Converter<int,int> test, Type owner)
    {
        int[] values = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("Entry\t" + method + "\t" + string.Join("\t", Array.ConvertAll(values, test)));
        var caller = typeof(Entry).GetMethod(method);
        var il = caller.GetMethodBody().GetILAsByteArray();
        var number = method == "Control" ? typeof(int) : typeof(decimal);
        int count = 0;
        for (int i = 0; i + 4 < il.Length; i++)
        {
            if (il[i] != 0x28 || il[i + 4] != 0x0A) continue;
            int raw = BitConverter.ToInt32(il, i + 1);
            var callee = caller.Module.ResolveMethod(raw) as System.Reflection.MethodInfo;
            if (callee == null || callee.DeclaringType != owner || callee.Name != "Clamp") continue;
            if (callee.ReturnType != number || callee.GetParameters().Length != 3) throw new Exception(method);
            foreach (var p in callee.GetParameters()) if (p.ParameterType != number) throw new Exception(method);
            Console.Error.WriteLine($"{method}\t{caller.MetadataToken:X8}\tIL_{i:X4}\t{raw:X8}\t" +
                                    $"{callee.MetadataToken:X8}\t{owner.FullName}::Clamp");
            count++;
        }
        if (count != 1) throw new Exception(method);
    }

    private static void VerifySites(string path)
    {
        // Validate actual observed target definitions and caller IL, not a guessed service list.
        foreach (var line in System.IO.File.ReadLines(path))
        {
            var f = line.Split('\t');
            var module = f[0] == "entry" ? typeof(Entry).Module : typeof(object).Module;
            var method = module.ResolveMethod(Convert.ToInt32(f[1], 16));
            var il = method.GetMethodBody().GetILAsByteArray();
            int index = Convert.ToInt32(f[2].Substring(3), 16);
            if (il[index] != 0x28 && il[index] != 0x6f && il[index] != 0x73) throw new Exception(line);
            int raw = BitConverter.ToInt32(il, index + 1);
            if (raw != Convert.ToInt32(f[3], 16)) throw new Exception(line);
            var target = module.ResolveMethod(raw, method.DeclaringType.GetGenericArguments(),
                                              method.IsGenericMethod ? method.GetGenericArguments() : null);
            if (target.Module != typeof(object).Module || target.MetadataToken != Convert.ToInt32(f[4], 16))
                throw new Exception(line);
            Type owner = target.DeclaringType;
            if (owner.IsGenericType) owner = owner.GetGenericTypeDefinition();
            Console.WriteLine($"{line}\t{owner.FullName}::{target.Name}\t{il[index]:X2}");
        }
    }

    public static void Main(string[] args)
    {
        if (IntPtr.Size != 8 || Environment.Version.ToString() != "10.0.14") throw new Exception();
        if (args.Length != 0) { VerifySites(args[0]); return; }
        Console.Error.WriteLine(typeof(object).Assembly.Location);
"""


def prepare(out):
    groups = defaultdict(list)
    code, checks = ["using System;", "public static class Entry {"], []
    for name, group, owner, body in cases(out):
        groups[group].append(name)
        code.append(f"    public static int {name}(int x) {{ {body} }}")
        checks.append(f"        Write(nameof({name}), {name}, typeof({owner}));")
    source = "\n".join([*code, ORACLE, *checks, "    }", "}"])
    caller = build(out / "caller", "DecimalScale", source, "<OutputType>Exe</OutputType><LangVersion>14</LangVersion>"
                   "<PathMap>$(MSBuildProjectDirectory)=/_</PathMap></PropertyGroup>")
    command = ["dotnet", "exec", "--fx-version", "10.0.14", caller]
    proc = subprocess.run(command, capture_output=True, check=True, timeout=180)
    core, *lines = proc.stderr.decode("utf-8").splitlines()
    require(digest(Path(core)) == CORE, "wrong oracle CoreLib")
    (out / "oracle.tsv").write_bytes(proc.stdout)
    (out / "sites.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8")
    sites = {name: row for name, *row in (line.split("\t") for line in lines)}
    rows = [line.split("\t") for line in proc.stdout.decode("ascii").splitlines()]
    names = [name for items in groups.values() for name in items]
    require(len(sites) == len(lines) == len(rows) == len(names) == 297 and
            all(len(row) == 7 and row[0] == "Entry" for row in rows) and
            set(sites) == set(names) == {row[1] for row in rows}, "oracle inventory")
    return caller, command, groups, sites, {row[1]: list(map(int, row[2:])) for row in rows}


def capture(hosts, fx, out, caller, group, names, oracle, *, virtual_calls=(), activations=(),
            constrained_calls=(), deferred_calls=()):
    cases = out / (group + ".tsv")
    cases.write_text("".join(f"Entry\t{name}\t" + "\t".join(map(str, oracle[name])) + "\n"
                             for name in names), encoding="ascii")
    dispatch = out / (group + ".dispatch.tsv")
    managed = out / (group + ".managed.tsv")
    results = []
    for host in ("priority_plain", "bcl_audit_host"):
        traces = [dispatch, managed] if host == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (host + ".exe"), *args(fx), caller, cases, *traces],
                              capture_output=True, timeout=240)
        log = proc.stdout + proc.stderr
        (out / (group + "." + host + ".log")).write_bytes(log)
        results.append((proc.returncode, log))
    require(results[0] == results[1], group + " host discrepancy, inspect raw logs")
    status, data = results[0]
    log = data.decode("utf-8")
    require("sentinel overwritten" not in log and f"methods={len(names)} rows={len(names) * 5} " in log,
            group + " incomplete replay or output corruption")
    # The C host reports every failure, then a PASS line only for fully matching methods.
    actual = {(n, x): (v, 0) for n in names for x, v in zip(INPUTS, oracle[n])}
    failures = set()
    pattern = r"Entry::(\w+) input=(-?\d+) expected=(-?\d+) actual=(-?\d+) status=(\d+)"
    for method, x, wanted, got, code in re.findall(pattern, log):
        key = method, int(x)
        require(key not in failures and actual[key] == (int(wanted), 0), "unexpected mismatch row")
        failures.add(key)
        actual[key] = int(got), int(code)
    passed = [n for n in names if not any((n, x) in failures for x in INPUTS)]
    require(status == int(bool(failures)) and re.findall(r"PASS Entry::(\w+) 5", log) == passed,
            group + " bad host counters")
    print(f"{group} rows={len(actual)} mismatches={len(failures)} host_exit={status}", flush=True)
    traces = [line.split("\t") for line in dispatch.read_text(encoding="utf-8").splitlines()]
    frames = list(parse_events((line.split("\t") for line in managed.read_text(encoding="utf-8").splitlines()),
                               virtual_calls=virtual_calls, activations=activations,
                               constrained_calls=constrained_calls, deferred_calls=deferred_calls))
    return actual, traces, frames


def dispatches(traces, names, sites):
    calls = defaultdict(list)
    for i, trace in enumerate(traces):
        if trace[2] != "28" or not trace[0].startswith("Entry::"):
            continue
        method = trace[0][7:]
        token, offset, operand, target, owner = sites[method]
        if trace != ["Entry::" + method, offset, "28", operand, "Entry::" + method, token]:
            continue
        after = traces[i + 1] if i + 1 < len(traces) else []
        if len(after) == 6 and after[1] == offset and after[4:] == trace[4:]:
            calls[method].append((after[2], after[3]))
        else:
            calls[method].append(("unpaired", ""))
    for name in names:
        yield name, calls[name]


def verified_events(out, command, client, frames, sites):
    # Use image hashes, IL operands and actual MethodDefs. A service event is not an IL frame.
    checks, records = set(), []
    for group, roots in frames.items():
        previous = None
        for frame in roots:
            require(isinstance(frame, LinkedFrame), "expected typed events")
            name = frame.row[0].removeprefix("Entry::")
            if frame.row[6] == "060009E2":
                # A separate observer runs after the Clamp exception reaches its caller.
                require(group == "reverse" and (name.endswith("Length") or "Char" in name)
                        and frame.outcome == "return" and not frame.children
                        and frame.row == ("Entry::" + name, client, sites[name][0], frame.row[3],
                                          "0A000015", CORE, "060009E2", "System.String::get_Length"),
                        "wrong message length observer " + name)
            elif frame.row[6] == "060009E1":
                # The guarded character read belongs to the same caller as the
                # preceding length check. Never count it as a Clamp child.
                require(group == "reverse" and "Char" in name and previous is not None
                        and previous.row[0] == frame.row[0] and previous.row[6] == "060009E2",
                        "unpaired message character observer " + name)
                pc = int(previous.row[3][3:], 16) + 12
                expected = ("Entry::" + name, client, sites[name][0], f"IL_{pc:04X}",
                            "0A000017", CORE, "060009E1", "System.String::get_Chars")
                add = (expected[0], CORE, expected[6], "IL_0016", "2B0001BF", CORE,
                       "06008364", "System.Runtime.CompilerServices.Unsafe::Add")
                require([(e.row, e.event) for e in frame.events()] ==
                        [(expected, "enter"), (add, "service"), (expected, "return")],
                        "wrong message character observer " + name)
            else:
                require(frame.row == ("Entry::" + name, client, *sites[name][:3], CORE, *sites[name][3:]),
                        "wrong root frame " + name)
            previous = frame
            for event in frame.events():
                if event.event not in ("enter", "service"):
                    continue
                _, source, token, il, raw, target, callee, display = event.row
                require(source in (CORE, client) and target == CORE, "unrecognized source or target")
                edge = ("entry" if source == client else "core", token, il, raw, callee)
                checks.add(edge)
                records.append((group, name, event.event, edge, display))
    inputs = out / "observed-edges.tsv"
    inputs.write_text("".join("\t".join(row) + "\n" for row in sorted(checks)), encoding="utf-8")
    proc = subprocess.run([*command, inputs], capture_output=True, timeout=90)
    (out / "checked-edges.tsv").write_bytes(proc.stdout)
    (out / "edge-check.log").write_bytes(proc.stderr)
    require(proc.returncode == 0, "IL verification failed, see edge-check.log")
    rows = [line.split("\t") for line in proc.stdout.decode("utf-8").splitlines()]
    verified = {tuple(r[:5]): r[5] for r in rows}
    require(verified.keys() == checks, "incomplete IL verification")
    hits = Counter()
    for group, name, kind, edge, display in records:
        require(display == verified[edge], "target name mismatch " + display)
        hits[group, name, kind, edge[-1], display] += 1
    table(out / "verified-events.tsv", "group entry event MethodDef target count",
          ((*key, count) for key, count in sorted(hits.items())))
    return hits


def exception_observations(oracle, observed):
    for api in ("decimal", "Math"):
        for group in ("Sign", "Scaled"):
            prefix = api + group
            for source in ("oracle", "NovaCLR"):
                def values(suffix):
                    name = prefix + suffix
                    if source == "oracle":
                        return oracle[name]
                    return [v if status == 0 else None for v, status in (observed[name, x] for x in INPUTS)]

                def scalar(suffix):
                    numbers = values(suffix)
                    return numbers[0] if len(set(numbers)) == 1 else None

                hr, param, size = (scalar(suffix) for suffix in ("HResult", "Param", "Length"))
                codes = [n for i in range(0, CHARACTERS, 5) for n in values("Char" + str(i))]
                complete = (size is not None and 0 <= size < CHARACTERS and
                            all(c is not None and 0 <= c <= 65535 for c in codes[:size]) and
                            codes[size:] == [-1] * (CHARACTERS - size))
                if source == "oracle":
                    require(complete and param == -1 and hr is not None, "incomplete exception oracle")
                message = "".join(map(chr, codes[:size])) if complete else "<incomplete>"
                yield api, group, source, hr, "null" if param == -1 else param, size, message


# These are witness labels from 10.0.14, not required runtime implementation choices.
# A service and an IL execution are deliberately counted in different columns.
WITNESSES = {
    "cmp_sub": "06000474", "powers": "0600045C", "span_item": "06001CD9",
    "create_span": "0600812F", "unsafe_add": "06008364", "bigmul64x32": "0600063C",
    "bigmul32": "0600063A", "software": "06000699", "bmi2_supported": "060077FE",
}


def coverage(out, frames, records):
    """Join a verified call tree to the input only when all five root calls were observed."""
    roots = defaultdict(list)
    for frame in frames:
        roots[frame.row[0][7:]].append(frame)
    planned = {(label, x): proof for label, x, _, proof in matrix()}
    observed, words = [], defaultdict(dict)
    for group, name, x, expected, got, status, outcome, *detail in records:
        if group != "scale":
            continue
        case, word = name.rsplit("Word", 1)
        label = case.removeprefix("Math").removeprefix("decimal")
        words[case, x][int(word)] = (expected, got, status)
        hits = Counter()
        trees = roots[name]
        if len(trees) == 5:
            for event in trees[INPUTS.index(x)].events():
                hits[event.row[6], event.event] += 1
        counts = [hits[token, kind] if len(trees) in (0, 5) else "unknown"
                  for token in WITNESSES.values() for kind in ("enter", "service")]
        observed.append([name, x, *planned[label, x], *detail[-2:], len(trees), *counts])
    columns = " ".join(key + suffix for key in WITNESSES for suffix in ("_enter", "_service"))
    table(out / "coverage.tsv", "entry input compare_il scale_gap coarse_side sign predicted_bigmul_pairs "
          "predicted_table_index overflow_round dispatch operation roots_per_five " + columns, observed)
    bits = []
    for (name, x), data in words.items():
        require(set(data) == set(range(4)), "missing decimal word")
        expected = [f"{data[i][0] & 0xffffffff:08X}" for i in range(4)]
        actual = [f"status={data[i][2]}" if data[i][2] else f"{data[i][1] & 0xffffffff:08X}" for i in range(4)]
        bits.append([name, x, *expected, *actual])
    table(out / "bits.tsv", "case input oracle_lo oracle_mid oracle_hi oracle_flags "
          "nova_lo nova_mid nova_hi nova_flags", bits)


def verify(hosts, runtime, out):
    fx = [runtime / "System.Runtime.dll", runtime / "System.Private.CoreLib.dll"]
    require([digest(path) for path in fx] == [FACADE, CORE], "expected locked .NET 10.0.14 x64 images")
    out.mkdir(parents=True)
    caller, command, groups, sites, oracle = prepare(out)
    inputs = [Path(__file__), *fx, caller, out / "oracle.tsv", out / "sites.tsv", out / "plan.tsv",
              hosts / "priority_plain.exe", hosts / "bcl_audit_host.exe"]
    hashes = {path: digest(path) for path in inputs}
    (out / "inputs.sha256").write_text("".join(f"{h}  {path}\n" for path, h in hashes.items()), encoding="utf-8")
    captures, records, counters = {}, [], Counter()
    for group, names in groups.items():
        observed, traces, captures[group] = capture(hosts, fx, out, caller, group, names, oracle)
        if group == "reverse":
            table(out / "exceptions.tsv", "owner group source HResult ParamName_or_length length message",
                  exception_observations(oracle, observed))
        for name, calls in dispatches(traces, names, sites):
            for i, (x, expected) in enumerate(zip(INPUTS, oracle[name])):
                got, code = observed[name, x]
                kind, operand = calls[i] if len(calls) == 5 else ("unknown", "")
                outcome = "status" if code else ("match" if got == expected else "mismatch")
                records.append((group, name, x, expected, got, code, outcome, *sites[name], kind, operand))
                counters[group, sites[name][-2], kind, operand, outcome] += 1
    header = ("group entry input expected actual_or_sentinel abi_status result caller site MemberRef "
              "target_MethodDef target dispatch operation")
    differences = [row for row in records if row[6] != "match"]
    table(out / "results.tsv", header, records)
    table(out / "mismatches.tsv", header, differences)
    table(out / "summary.tsv", "group target_MethodDef dispatch operation result rows_per_host",
          ((*key, count) for key, count in sorted(counters.items())))
    hits = verified_events(out, command, hashes[caller], captures, sites)
    coverage(out, captures["scale"], records)
    for group in groups:
        totals = Counter()
        for (label, _, event, token, _), count in hits.items():
            if label == group:
                totals[event] += count
        print(f"{group} verified IL entries={totals['enter']} services={totals['service']}")
    require(all(digest(p) == h for p, h in hashes.items()), "input changed during replay")
    print(f"CAPTURED {len(records)} rows per host, {len(differences)} mismatches, see {out}")
    return len(differences)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--strict", action="store_true", help="return 1 after capturing any differences")
    options = parser.parse_args()
    differences = verify(options.hosts.resolve(), options.runtime.resolve(), options.out.resolve())
    sys.exit(1 if options.strict and differences else 0)

