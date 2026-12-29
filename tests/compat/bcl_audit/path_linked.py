"""TASK-044/054. Differential and managed IL audit for System.IO.Path pure string/span helpers.

python -B tests/compat/bcl_audit/path_linked.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
if not (ROOT / "tests/compat/bcl_audit/decimal_cases.py").exists():
    ROOT = Path("F:/NovaCLR")
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))

from decimal_cases import CORE, INPUTS, digest
from migration import require

RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
MEMORY_SHA = "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b"
SDK = "10.0.403"
PATCH = "10.0.14"

CASES = (
    "FileNames", "Extensions", "ChangeExt", "Directories", "LongNormalized",
    "RootsAndTrims", "CombineOverloads", "JoinOverloads", "TryJoinCases",
    "NullExceptions", "NullArrayExceptions", "RecoveryAndGC",
)

DRIVER = r"""
using System;
using System.Reflection;

public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("wrong runtime");
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (string name in new[] {
            "FileNames", "Extensions", "ChangeExt", "Directories", "LongNormalized",
            "RootsAndTrims", "CombineOverloads", "JoinOverloads", "TryJoinCases",
            "NullExceptions", "NullArrayExceptions", "RecoveryAndGC"
        })
        {
            var m = typeof(PathLinkedCases).GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
            var f = m.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"PathLinkedCases\t{name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }
    }
}
"""


def read_tsv(path):
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.reader(f, delimiter="\t"))


def compile_caller(dotnet, source, out):
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    src_copy = out / "PathLinkedCases.cs"
    src_copy.write_bytes(source.read_bytes())
    (out / "Oracle.cs").write_text(DRIVER, encoding="utf-8")
    dll = out / "PathLinkedCases.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    subprocess.run([str(dotnet), str(csc), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-optimize+", "-deterministic+", "-warnaserror+", "-out:" + str(dll),
                    *["-r:" + str(r) for r in sorted(refs.glob("*.dll"))],
                    str(src_copy), str(out / "Oracle.cs")],
                   cwd=out, check=True, timeout=150)
    oracle_bytes = subprocess.check_output([str(dotnet), "--fx-version", PATCH, str(dll)],
                                           cwd=out, timeout=90)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(oracle_bytes)
    rows = read_tsv(oracle)
    require(tuple(r[1] for r in rows) == CASES and all(len(r) == 7 and r[0] == "PathLinkedCases" for r in rows),
            "incomplete PathLinkedCases oracle")
    return dll, rows


def run_hosts(hosts, images, caller, out, label, rows, rejected=False, expected_status=5):
    cases = out / (label + ".tsv")
    cases.write_text("".join("\t".join(r) + "\n" for r in rows), encoding="ascii")
    disp = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    loads = [x for img in images for x in ("--load", str(img))]
    outputs = []
    for name, extra in (("priority_plain", []), ("bcl_audit_host", [str(disp), str(managed)])):
        proc = subprocess.run([str(hosts / (name + ".exe")), *loads, str(caller), str(cases), *extra],
                              cwd=out, capture_output=True, timeout=120)
        combined = proc.stdout + proc.stderr
        (out / f"{label}.{name}.log").write_bytes(combined)
        require(proc.returncode == (1 if rejected else 0),
                f"{label} {name} rc={proc.returncode}\n{combined.decode('utf-8', errors='replace')[:1000]}")
        outputs.append(combined.decode("utf-8", errors="replace").splitlines())
    require(outputs[0] == outputs[1], label + " dual-host output mismatch")
    n = len(rows)
    counts = f"NovaCLR priority methods={n} rows={n * 5} exceptions=0"
    if rejected:
        require(not disp.read_bytes() and not managed.read_bytes(), label + " unexpectedly executed")
        observed = [line for line in outputs[0] if not line.startswith("  ")]
        expected_lines = [counts] + [
            f"{r[0]}::{r[1]} input={x} expected={v} actual=-2147483648 status={expected_status}"
            for r in rows for x, v in zip(INPUTS, r[2:])
        ]
        require(observed == expected_lines, f"{label} wrong refusal: {observed[:6]}")
        return [], []
    passed = [f"PASS {r[0]}::{r[1]} 5" for r in rows]
    require(outputs[0] == [*passed, counts], label + " mismatched pass rows")
    return read_tsv(disp), read_tsv(managed)


def patch_bytes(out, label, source, pattern_hex, offset, value):
    data = bytearray(source.read_bytes())
    pat = bytes.fromhex(pattern_hex)
    pos = data.find(pat)
    require(pos >= 0 and data.find(pat, pos + 1) < 0, f"non-unique patch pattern for {label}")
    require(data[pos + offset] != value, f"no-op patch for {label}")
    data[pos + offset] = value
    dest = out / (label + source.suffix)
    dest.write_bytes(data)
    return dest


def check_evidence(caller, dispatch, events):
    client = digest(caller)
    require(all(row[2] != "100F0" for row in dispatch), "legacy PathValue 100F0 dispatch observed")
    stack = []
    roots = []
    counts = Counter()
    names = Counter()
    for row in events:
        require(len(row) == 9, "bad managed event column count")
        entry, src, parent, il, operand, target, token, sym, ev = row
        if not stack and not sym.startswith("System.IO.Path::"):
            continue
        require(target == CORE and entry.startswith("PathLinkedCases::"), f"unexpected target/entry {row}")
        if ev == "enter":
            if not stack:
                require(src == client and operand.startswith("0A") and sym.startswith("System.IO.Path::"),
                        f"bad root path enter {row}")
            else:
                require(src == CORE and parent == stack[-1][6], f"bad nested parent {row} vs {stack[-1]}")
            stack.append(row)
        elif ev in ("return", "unwind"):
            require(stack and stack[-1][:8] == row[:8], f"unpaired exit {row}")
            stack.pop()
            if not stack:
                roots.append((entry, parent, il, operand, token, "20001" if ev == "unwind" else "20000"))
        else:
            require(stack and ev in ("service", "throw") and src == CORE and parent == stack[-1][6],
                    f"bad service/throw {row}")
        counts[token, ev] += 1
        names[sym, ev] += 1
    require(not stack, "unclosed Path managed call stack")

    # Verify dispatch.tsv pairs 1:1 with every System.IO.Path root enter/exit
    # (nested LinkedByteMove calls may emit SpanHelpers::Memmove rows in between).
    disp_roots = []
    last_app = {}
    for sym, il, op, token, entry, method in dispatch:
        if sym.startswith("PathLinkedCases::") and op == "28" and token.startswith("0A"):
            last_app[(il, entry, method)] = token
            continue
        if not sym.startswith("System.IO.Path::") or op not in ("20000", "20001"):
            continue
        p_tok = last_app.get((il, entry, method))
        require(p_tok is not None, f"unpaired path dispatch {(sym, il, op, token, entry, method)}")
        disp_roots.append((entry, method, il, p_tok, token, op))
    require(disp_roots == roots and len(roots) >= 200, f"root mismatch disp={len(disp_roots)} managed={len(roots)}")

    # Verify key CoreLib IL methods executed across all 36 overloads & internals
    must_enter = (
        "System.IO.Path::GetFileName",
        "System.IO.Path::GetFileNameWithoutExtension",
        "System.IO.Path::GetExtension",
        "System.IO.Path::HasExtension",
        "System.IO.Path::ChangeExtension",
        "System.IO.Path::GetDirectoryName",
        "System.IO.Path::GetDirectoryNameOffset",
        "System.IO.Path::GetPathRoot",
        "System.IO.Path::IsPathRooted",
        "System.IO.Path::IsPathFullyQualified",
        "System.IO.Path::EndsInDirectorySeparator",
        "System.IO.Path::TrimEndingDirectorySeparator",
        "System.IO.Path::Combine",
        "System.IO.Path::CombineInternal",
        "System.IO.Path::Join",
        "System.IO.Path::JoinInternal",
        "System.IO.Path::TryJoin",
        "System.IO.Path+<>c::<JoinInternal>b__42_0",
        "System.IO.PathInternal::GetRootLength",
        "System.IO.PathInternal::NormalizeDirectorySeparators",
        "System.IO.PathInternal::IsPartiallyQualified",
        "System.IO.PathInternal::IsDevice",
        "System.IO.PathInternal::IsExtended",
        "System.Text.ValueStringBuilder::Grow",
        "System.Text.ValueStringBuilder::ToString",
        "System.Text.ValueStringBuilder::Dispose",
        "System.MemoryExtensions::LastIndexOf",
        "System.MemoryExtensions::LastIndexOfAny",
        "System.SpanHelpers::LastIndexOfValueType",
        "System.SpanHelpers::LastIndexOfAnyValueType",
        "System.SpanHelpers::Memmove",
        "System.String::Concat",
        "System.String::Create",
        "System.String::Substring",
        "System.ArgumentNullException::ThrowIfNull",
        "System.ArgumentNullException::Throw",
        "System.ArgumentNullException::.ctor",
        "System.SR::get_ArgumentNull_Generic",
        "System.Buffers.ArrayPool`1::get_Shared",
        "System.Buffers.SharedArrayPool`1::Rent",
        "System.Buffers.SharedArrayPool`1::Return",
    )
    for sym in must_enter:
        require(names[sym, "enter"] > 0, f"missing CoreLib IL enter for {sym}")
    require(names["System.ArgumentNullException::Throw", "throw"] == 20,
            f"unexpected ArgumentNullException throw count: {names['System.ArgumentNullException::Throw', 'throw']}")
    require(names["System.SR::GetResourceString", "service"] == 20, "missing SR.GetResourceString service")
    require(names["System.String::FastAllocateString", "service"] > 0, "missing FastAllocateString service")
    require(names["System.String::.ctor", "service"] > 0, "missing String(ROS<char>) service")
    return len(roots), len(events)


def verify(hosts, runtime, out, source):
    dotnet = Path(shutil.which("dotnet")).resolve()
    facade = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    memory = runtime / "System.Memory.dll"
    require(digest(facade) == RUNTIME_SHA and digest(core) == CORE and digest(memory) == MEMORY_SHA,
            "unexpected .NET 10.0.14 runtime image digests")
    out.mkdir(parents=True)
    caller, rows = compile_caller(dotnet, source, out)

    forward = run_hosts(hosts, [facade, core, memory], caller, out, "forward", rows)
    root_count, ev_count = check_evidence(caller, *forward)

    reverse = run_hosts(hosts, [memory, core, facade], caller, out, "reverse", rows)
    require(reverse[1] == forward[1], "reverse load order changed managed trace")
    non_memmove = lambda disp: [r for r in disp if r[0] != "System.SpanHelpers::Memmove"]
    require(non_memmove(reverse[0]) == non_memmove(forward[0]), "reverse load order changed dispatch trace")

    probes = rows[:2]
    for label, images in (
        ("bare-load", []),
        ("no-core", [facade, memory]),
        ("no-facade", [core, memory]),
        ("duplicate-core", [facade, core, core, memory]),
    ):
        run_hosts(hosts, images, caller, out, label, probes, rejected=True, expected_status=5)

    # Tamper caller System.Runtime public key token (b03f5f7f11d50a3a -> b03f5f7f11d50a3b)
    wrong_key = patch_bytes(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    run_hosts(hosts, [facade, core, memory], wrong_key, out, "wrong-key", probes, rejected=True, expected_status=5)

    # Tamper CoreLib Path.GetFileName(string) IL (06009456: replace call 0600194D with invalid opcode 0x01 break)
    # 06009456 IL starts: 02 2d 02 14 2a 02 28 4d 19 00 06 28 57 94 00 06
    tampered_core = patch_bytes(out, "tampered-core", core, "022D02142A02284D1900062857940006", 6, 0x01)
    run_hosts(hosts, [facade, tampered_core, memory], caller, out, "tampered-core", [rows[0]],
              rejected=True, expected_status=5)

    print(f"PASS PathLinkedCases 60 rows per host, {root_count} root Path IL calls, {ev_count} managed events, "
          f"0 legacy 100F0, 6 negative refusals, forward==reverse")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("PathLinkedCases.cs.in"))
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.source.resolve())
