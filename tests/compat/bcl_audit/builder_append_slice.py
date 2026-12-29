"""TASK-032/041. Compare slice and line appends against a pinned CoreLib.

Run with --hosts DIR --runtime FX --out NEW. --baseline-hosts DIR is the
Z167 predecessor. Only NovaCLR executes modified dependency images.
"""

import argparse
from collections import Counter
from pathlib import Path
import shutil
import subprocess
import sys

from builder_append import digest, require, table


HERE = Path(__file__).resolve().parent
NAMES = ["Slice", "Empty", "Invalid", "Missing", "Lines", "Full"]
SLICE, LINE, TEXT, APPEND = "060047EE", "060047F2", "060047F3", "060047ED"
MEMBERS = {SLICE: "0A000007", LINE: "0A000019", TEXT: "0A000018"}
# Source method, call offset, physical target, successful returns, unwinds.
SITES = [
    ("Slice", "000F", SLICE, 5, 0), ("Slice", "0021", SLICE, 5, 0),
    ("Empty", "000A", SLICE, 5, 0), ("Empty", "001C", SLICE, 5, 0), ("Empty", "002B", SLICE, 5, 0),
    ("Invalid", "000F", SLICE, 0, 2), ("Invalid", "0023", SLICE, 0, 1),
    ("Invalid", "0033", SLICE, 0, 2), ("Invalid", "008A", SLICE, 5, 0),
    ("Missing", "000D", SLICE, 0, 5), ("Missing", "003F", SLICE, 5, 0),
    ("Lines", "0013", TEXT, 5, 0), ("Lines", "0019", LINE, 5, 0), ("Lines", "0025", TEXT, 5, 0),
    ("Full", "0012", SLICE, 0, 5), ("Full", "004D", TEXT, 0, 5), ("Full", "008E", LINE, 5, 0),
]


def prepare_fixture(out, core, fixture, stem, names, extra=()):
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = out / (stem + ".cs")
    shutil.copyfile(fixture, source)
    caller = source.with_suffix(".dll")
    references = ["/r:" + str(refs / (name + ".dll"))
                  for name in ("System.Runtime", "System.Console", "System.Collections", *extra)]
    subprocess.run([dotnet, csc, "/nologo", "/noconfig", "/nostdlib+", "/optimize+", "/deterministic+",
                    "/langversion:14", "/parallel-", "/target:exe", "/out:" + str(caller),
                    *references, source], cwd=out, check=True, timeout=180)
    source.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")
    oracle = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", caller], cwd=out,
                            capture_output=True, check=True, timeout=120)
    (out / "oracle.tsv").write_bytes(oracle.stdout)
    (out / "implementation.txt").write_bytes(oracle.stderr)
    require(digest(Path(oracle.stderr.decode("utf-8").strip())) == digest(core), "different CoreLib")
    rows = table(out / "oracle.tsv")
    require([r[1] for r in rows] == names and all(r[0] == "Entry" and len(r) == 7 for r in rows), "case drift")
    return caller, rows


def prepare(out, core):
    caller, rows = prepare_fixture(out, core, HERE / "BuilderAppendSlice.cs.in", "SliceAppend", NAMES)
    require(rows[5][2:] == ["3107", "3171", "3171", "3107", "3171"], "reference capacity recovery")
    return caller


def check_entries(dispatch, managed, caller, core, names, members, sites_to_check, lines=(), methods=None):
    source, target = digest(caller), digest(core)
    calls, frames = table(dispatch), table(managed)
    require(all(len(r) == 6 for r in calls) and all(len(r) == 9 for r in frames), "bad trace")
    expected, exits = Counter(), Counter()
    sites = set()
    for name, offset, token, passed, failed in sites_to_check:
        case, il = "Entry::" + name, "IL_" + offset
        sites.add((case, il))
        method = f"06{names.index(name) + 1:06X}"
        operation = methods[token] if methods else ("AppendLine" if token in lines else "Append")
        callee = "System.Text.StringBuilder::" + operation
        call = (case, source, method, il, members[token], target, token, callee)
        expected[call + ("enter",)] = passed + failed
        for count, event, code in ((passed, "return", "20000"), (failed, "unwind", "20001")):
            if count:
                expected[call + (event,)] = count
                exits[(callee, il, code, token, case, method)] = count
    require(Counter(tuple(r) for r in frames if r[1] == source and r[6] in members) == expected, "entry drift")
    require(Counter(tuple(r) for r in calls if r[3] in members and r[2].startswith("2")) == exits, "exit drift")
    require(not any(r[2].startswith("1") and tuple(r[:2]) in sites for r in calls), "native builder operation")
    stack, hits = [], Counter()
    for row in frames:
        case, image, parent, il, operand, dest, token, _, event = row
        if not stack and token not in members:
            continue
        require(dest == target, "foreign image")
        if event in ("enter", "throw", "service"):
            if stack:
                require(image == target and parent == stack[-1][6] and case == stack[-1][0], "wrong nesting")
            if event == "enter":
                stack.append(row[:-1])
        else:
            require(event in ("return", "unwind") and stack and stack.pop() == row[:-1], "wrong exit")
        hits[(parent, il, operand, token, event)] += 1
    require(not stack, "open append")
    return hits


def check_trace(dispatch, managed, caller, core):
    hits = check_entries(dispatch, managed, caller, core, NAMES, MEMBERS, SITES, (LINE, TEXT))
    for edge, count in {
        (SLICE, "IL_0006", "2B000032", "06000CB1", "enter"): 50,
        (SLICE, "IL_0011", "2B000032", "06000CB1", "enter"): 48,
        ("06000CB1", "IL_0001", "0A00024B", "060016BB", "enter"): 98,
        ("06000CB1", "IL_0010", "2B000214", "06000CA8", "unwind"): 3,
        (SLICE, "IL_0026", "06000C9D", "06000C9D", "unwind"): 5,
        (SLICE, "IL_0048", "00000000", SLICE, "throw"): 2,
        (SLICE, "IL_0051", "2B0001C0", "06008363", "service"): 30,
        (SLICE, "IL_0057", "06004848", "06004848", "enter"): 30,
        (TEXT, "IL_0002", APPEND, APPEND, "return"): 15,
        (TEXT, "IL_000E", APPEND, APPEND, "return"): 10,
        (TEXT, "IL_000E", APPEND, APPEND, "unwind"): 5,
        (LINE, "IL_0006", APPEND, APPEND, "return"): 10,
    }.items():
        require(hits[edge] == count, f"unexpected original edge {edge} {hits[edge]} != {count}")


def run_hosts(hosts, out, caller, facade, core, label, oracle):
    dispatch, managed = [out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed")]
    outcomes = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = [dispatch, managed] if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), "--load", facade, "--load", core, caller, oracle, *extra],
                              cwd=out, capture_output=True, timeout=180)
        (out / f"{label}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        outcomes.append((proc.returncode, proc.stdout, proc.stderr))
    require(outcomes[0] == outcomes[1], f"{label} plain/audit disagreement")
    status, stdout, stderr = outcomes[0]
    require(b"sentinel overwritten" not in stdout + stderr, "sentinel changed")
    return status, stdout, stderr, dispatch, managed


def compare(hosts, out, caller, facade, core, label, refusal=False):
    oracle = out / "oracle.tsv"
    if refusal:
        # Slice uses only positive values. An invalid unused throw path must also fail before execution.
        first = table(oracle)[0]
        oracle = out / "slice.tsv"
        oracle.write_text("\t".join(first) + "\n", encoding="ascii")
    status, stdout, stderr, dispatch, managed = run_hosts(hosts, out, caller, facade, core, label, oracle)
    if refusal:
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} expected preflight refusal")
    elif label == "baseline":
        errors = Counter(line.split()[0] for line in stderr.splitlines() if line.startswith(b"Entry::"))
        expected = {b"Entry::" + name.encode(): 5 for name in ("Empty", "Invalid", "Missing", "Full")}
        require(status == 1 and errors == expected and not any(r[6] in MEMBERS for r in table(managed)),
                "baseline drift")
    else:
        require(not status and not stderr and b"methods=6 rows=30 exceptions=0" in stdout, "append differential")
        check_trace(dispatch, managed, caller, core)
    result = "5 refused" if refusal else "20 known mismatches" if status else "30 matched"
    print(f"{label} {result} per host", flush=True)


def main():
    parser = argparse.ArgumentParser()
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    parser.add_argument("--baseline-hosts", type=Path)
    options = parser.parse_args()
    sys.path.insert(0, str(options.source.resolve() / "tests/compat/bcl_audit"))
    from scalar_cases import framework

    facade, core = framework(options.runtime.resolve())
    out = options.out.resolve()
    caller = prepare(out, core)
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, facade, core, "baseline")
    hosts = options.hosts.resolve()
    compare(hosts, out, caller, facade, core, "linked")
    original = core.read_bytes()
    for label, blob, before, after in (
        ("guard", "02FE162B00001B284B02000A2C070203281402002B2A", "2B00001B", "6000001B"),
        ("box", "03028C2B00001B287A21000603028C2B00001B28581F000673A20C00067A", "2B00001B", "6000001B"),
    ):
        code = bytes.fromhex(blob)
        require(original.count(code) == 1 and before in blob, f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(code, bytes.fromhex(blob.replace(before, after, 1))))
        compare(hosts, out, caller, facade, altered, label, refusal=True)


if __name__ == "__main__":
    main()
