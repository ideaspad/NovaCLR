"""TASK-032/041 differential checks for original StringBuilder.Append(Char) IL.

Run with --hosts DIR --runtime FX --out NEW. The optional --baseline-hosts DIR
expects the pre-migration ParamName discrepancy. Only NovaCLR receives mutated
copies. An independent .NET 10.0.14 process supplies the unmodified oracle.
"""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent
NAMES = ["Tail", "Chain", "Large", "Full", "Maybe", "Threshold", "InPlace", "Other"]
OWNER = "System.Text.StringBuilder::"
APPEND = OWNER + "Append"
ROOT = "060047FA"
MEMBER = "0A000007"
# These raw call sites are specific to the compiler and implementation under test.
SITES = [
    ("Tail", "000A", 5), ("Tail", "0012", 5), ("Tail", "001C", 5),
    ("Chain", "000A", 5), ("Chain", "0014", 5), ("Chain", "001E", 5), ("Chain", "0036", 165),
    ("Large", "001C", 5),
    ("Full", "000B", 5), ("Full", "0012", 5), ("Full", "001B", 5), ("Full", "0078", 5),
    ("Maybe", "0011", 2), ("Threshold", "002F", 5),
    ("InPlace", "0016", 5), ("InPlace", "001C", 5), ("InPlace", "0026", 5),
]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out, core):
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = out / "Entry.cs"
    shutil.copyfile(HERE / "BuilderAppend.cs.in", source)
    caller = out / "Entry.dll"
    references = ["/r:" + str(ref / (x + ".dll")) for x in ("System.Runtime", "System.Console", "System.Collections")]
    subprocess.run([dotnet, csc, "/nologo", "/noconfig", "/nostdlib+", "/optimize+", "/deterministic+",
                    "/langversion:14", "/parallel-", "/target:exe", "/out:" + str(caller),
                    *references, source], cwd=out, check=True, timeout=180)
    (out / "Entry.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")
    reference = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", caller], cwd=out,
                               capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(reference.stdout)
    (out / "metadata.txt").write_bytes(reference.stderr)
    path, = reference.stderr.decode("utf-8").splitlines()
    require(digest(Path(path)) == digest(core), "reference process loaded a different CoreLib")
    rows = [r.split("\t") for r in reference.stdout.decode("ascii").splitlines()]
    require([row[1] for row in rows] == NAMES and all(len(row) == 7 and row[0] == "Entry" for row in rows),
            "reference case set")
    require(rows[3][2:] == ["125"] * 5, "reference capacity recovery")
    require(rows[7][2:] == ["1604", "1635", "1807", "1604", "1807"],
            "the UInt16 overload must remain distinct from Char")
    return caller


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8").splitlines()]


def check_trace(dispatch, managed, caller, core, legacy):
    source, target = digest(caller), digest(core)
    rows, frames = table(dispatch), table(managed)
    require(all(len(row) == 6 for row in rows) and all(len(row) == 9 for row in frames), "record shape")
    expected, returned, native, invoked = (Counter() for _ in range(4))
    for name, offset, hits in SITES:
        method = f"06{NAMES.index(name) + 1:06X}"
        entry, il = "Entry::" + name, "IL_" + offset
        if legacy and (name, offset) == ("Full", "0078"):
            continue
        invoked[(entry, il, "6F", MEMBER, entry, method)] += 5 if name == "Maybe" else hits
        if legacy:
            native[(entry, il, "10081", "0000002B", entry, method)] += hits
            continue
        failure = (name, offset) == ("Full", "001B")
        frame = (entry, source, method, il, MEMBER, target, ROOT, APPEND)
        expected[frame + ("enter",)] += hits
        expected[frame + ("unwind" if failure else "return",)] += hits
        returned[(APPEND, il, "20001" if failure else "20000", ROOT, entry, method)] += hits

    sites = {("Entry::" + name, "IL_" + il) for name, il, _ in SITES}
    require(Counter(tuple(row) for row in rows if row[2] in ("28", "6F") and row[3] == MEMBER) == invoked,
            "unexpected caller operand or null-receiver behavior")
    require(Counter(tuple(row) for row in rows if row[0] == APPEND and row[3] == ROOT) == returned, "unexpected root exits")
    require(Counter(tuple(row) for row in rows if row[2].startswith("1") and (row[0], row[1]) in sites) == native,
            "unexpected native Append route")
    require(Counter(tuple(row) for row in frames if row[7] == APPEND and row[6] == ROOT) == expected, "unexpected root events")
    if legacy:
        return

    # Reconstruct nested frames for every Append. Assert source image, caller
    # MethodDef, destination image and balanced normal/exceptional exits.
    stack = []
    events = Counter()
    for row in frames:
        case, image, parent, il, operand, owner, token, name, action = row
        if not stack and (name != APPEND or token != ROOT):
            continue
        require(owner == target, "unexpected helper image")
        if stack and action not in ("return", "unwind"):
            require(image == target and parent == stack[-1][6] and case == stack[-1][0], "nested append identity")
        events[(token, action)] += 1
        if action == "enter":
            stack.append(row[:-1])
        elif action in ("return", "unwind"):
            require(stack and stack.pop() == row[:-1], "mismatched append exit")
        elif action == "throw":
            require((token, il, operand) == ("06004851", "IL_002A", "00000000"), "unexpected throw")
        else:
            require(action == "service", "unknown nested event")
    require(not stack, "unclosed append frame")
    entered = {
        ROOT: 242, "060047FB": 55, "06004851": 55, "060047E5": 155,
        "06000675": 50, "06000667": 50, "06004852": 50, "060006ED": 50,
        "06000606": 50, "06000615": 8, "06000A81": 8, "060008C0": 8, "06000706": 8,
        "060006FD": 8, "06000705": 8, "060083B6": 8, "060083B5": 8, "0600216E": 5,
    }
    wanted = Counter()
    for token, count in entered.items():
        errors = 5 if token in (ROOT, "060047FB", "06004851") else 0
        wanted[(token, "enter")] = count
        wanted[(token, "return")] = count - errors
        wanted[(token, "unwind")] = errors
    wanted[("06004851", "throw")] = 5
    for token, count in {"06008134": 50, "0600835F": 8, "060005CB": 8, "06001F56": 5, "06000CA0": 5}.items():
        wanted[(token, "service")] = count
    require(events == wanted, f"unexpected helpers {events - wanted} / {wanted - events}")


def compare(hosts, out, caller, core, deps, tag, legacy=False, refusal=None, synthetic=None,
            blocked=None, control_core=None):
    dispatch, managed = [out / f"{tag}.{item}.tsv" for item in ("dispatch", "managed")]
    oracle = synthetic or out / "oracle.tsv"
    if refusal:
        reduced = out / f"{tag}.oracle.tsv"
        picked = [row for row in table(oracle) if row[1] in refusal]
        require(len(picked) == len(refusal), tag)
        reduced.write_text("".join("\t".join(row) + "\n" for row in picked), encoding="ascii")
        oracle = reduced
    runs = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = [dispatch, managed] if name == "bcl_audit_host" else []
        loads = [entry for path in deps for entry in ("--load", path)]
        proc = subprocess.run([hosts / (name + ".exe"), *loads, caller, oracle, *extra],
                              cwd=out, capture_output=True, timeout=180)
        (out / f"{tag}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        runs.append((proc.returncode, proc.stdout, proc.stderr))
    require(runs[0] == runs[1], f"{tag} plain/audit disagree")
    status, stdout, stderr = runs[0]
    require(b"sentinel overwritten" not in stderr and b"sentinel overwritten" not in stdout, tag)
    names = refusal or NAMES
    expected = [f"NovaCLR priority methods={len(names)} rows={len(names)*5} exceptions=0"]
    if refusal:
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == len(names) * 5 and
                all(stderr.count(f"Entry::{name} input=".encode("ascii")) == 5 for name in names),
                f"{tag} refusal status or sentinel")
        require(dispatch.stat().st_size == 0 and managed.stat().st_size == 0,
                f"{tag} started execution before validation finished")
    elif blocked:
        # Dependency checks run before execution, including any earlier Append
        # in the same method. All other entries must have the same complete
        # traces as their already validated control (including nested helpers).
        inputs = (0, 1, -1, -2147483648, 2147483647)
        messages = []
        if legacy:
            messages.extend(f"Entry::Full input={x} expected=125 actual=-1 status=0" for x in inputs)
        for _, name, *values in table(oracle):
            if name in blocked:
                location, reason = blocked[name]
                for x, value in zip(inputs, values, strict=True):
                    messages.extend([
                        f"Entry::{name} input={x} expected={value} actual=-2147483648 status=5",
                        f"  invoke: {location}: {reason} [Entry.dll!Entry.{name}]",
                    ])
        require(status == 1 and stderr.decode("ascii").splitlines() == messages,
                f"{tag} wrong pre-execution diagnostics")
        expected = [f"PASS Entry::{name} 5" for name in NAMES
                    if name not in blocked and not (legacy and name == "Full")] + expected
        excluded = {"Entry::" + name for name in blocked}
        baseline = "absent" if legacy else "linked"
        reference, actual = digest(control_core), digest(core)
        for path, stream, case_column in ((dispatch, "dispatch", 4), (managed, "managed", 0)):
            wanted = []
            for row in table(out / f"{baseline}.{stream}.tsv"):
                if row[case_column] in excluded:
                    continue
                # Only the synthetic CoreLib digest may differ. Preserve all
                # call sites, roots, load identities, event counts and ordering.
                if stream == "managed":
                    for col in (1, 5):
                        if row[col] == reference:
                            row[col] = actual
                wanted.append(row)
            require(table(path) == wanted, f"{tag} wrong {stream} or refused method started")
    else:
        # Deliberately preserve the pre-migration mismatch in hosts or dependency
        # sets still using the legacy handler. Never use it to generate oracle.tsv.
        if legacy:
            require(status == 1 and stderr.count(b"Entry::Full input=") == 5 and
                    stderr.count(b"expected=125 actual=-1 status=0") == 5, f"{tag} legacy behavior changed")
        else:
            require(status == 0 and not stderr, f"{tag} returned errors")
        expected = [f"PASS Entry::{name} 5" for name in NAMES if not legacy or name != "Full"] + expected
        check_trace(dispatch, managed, caller, core, legacy)
    require(stdout.decode("ascii").splitlines() == expected, f"{tag} host output")
    outcome = "pre-execution refusal" if refusal else "5 known ParamName mismatches" if legacy else "matched"
    if blocked:
        outcome = ("5 known ParamName mismatches, " if legacy else "other inputs matched, ") + (
            f"{len(blocked) * 5} dependency refusals")
    print(f"{tag} {len(names) * 5} rows per host, {outcome}", flush=True)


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
    hosts = options.hosts.resolve()
    if options.baseline_hosts:
        compare(options.baseline_hosts.resolve(), out, caller, core, [facade, core], "baseline", legacy=True)
    compare(hosts, out, caller, core, [facade, core], "linked")
    compare(hosts, out, caller, core, [core, facade], "reverse")
    compare(hosts, out, caller, core, [], "absent", legacy=True)
    # InPlace reads ReadOnlyMemory<char>.Length for StringBuilder chunks.
    # Selecting CoreLib without the facade cannot fall back to the native view.
    compare(hosts, out, caller, core, [core], "no-facade", legacy=True, control_core=core,
            blocked={"InPlace": ("0x06000007 IL_004E", "incomplete view dependencies")})
    compare(hosts, out, caller, core, [facade], "missing-core", refusal=["Tail"])
    compare(hosts, out, caller, core, [facade, core, core], "duplicate-core", refusal=["Tail"])

    def mutation(path, tag, before, after):
        data = path.read_bytes()
        require(data.count(before) == 1 and len(before) == len(after), f"{tag} mutation drift")
        altered = out / tag / path.name
        altered.parent.mkdir()
        altered.write_bytes(data.replace(before, after))
        return altered

    # Tail has enough space. Invalid dependencies in the expansion path must
    # still fail before the first instruction in the application is executed.
    for tag, before, after in (
        ("layout", b"m_ChunkPrevious\0", b"m_ChunkPreviouX\0"),
        ("worker-local", bytes.fromhex("07021182641D1E00"), bytes.fromhex("07021182641D1D03")),
        ("field-store", bytes.fromhex("000417587DA01000042B07"), bytes.fromhex("000417587DA21000042B07")),
        ("gc-element", bytes.fromhex("030A01030B20021511"), bytes.fromhex("030A01070B20021511")),
        ("worker-handle", bytes.fromhex("1F100A032C05061F40600A140BD03500001B28810A0006"),
         bytes.fromhex("1F100A032C05061F40600A140BD02B00001B28810A0006")),
        ("gc-import", b"GCInterface_AllocateNewArray\0", b"GCInterface_AllocateNewArraX\0"),
    ):
        altered = mutation(core, tag, before, after)
        compare(hosts, out, caller, core, [facade, altered], tag, refusal=["Tail"])
    for tag, encoded, replacement in (
        ("caller-owner", "052001121D03", "052001121903"),
        ("caller-key", "08B03F5F7F11D50A3A", "08B03F5F7F11D50A3B"),
    ):
        altered = mutation(caller, tag, bytes.fromhex(encoded), bytes.fromhex(replacement))
        compare(hosts, out, altered, core, [facade, core], tag, refusal=["Tail"])

    # A legal change to ldc.i4 in ExpandByABlock provides independent evidence
    # of execution. The new operand reduces capacity by 1000 only for 8192.
    # Keep this synthetic expectation separate from the Microsoft reference.
    altered = mutation(core, "il-change", bytes.fromhex("067A030228E547000620401F00002875060006"),
                       bytes.fromhex("067A030228E547000620581B00002875060006"))
    adjusted = table(out / "oracle.tsv")
    threshold = adjusted[NAMES.index("Threshold")]
    for i in (3, 6):
        threshold[i] = str(int(threshold[i]) - 1000)
    synthetic = out / "il-change.synthetic.tsv"
    synthetic.write_text("".join("\t".join(row) + "\n" for row in adjusted), encoding="ascii")
    # Full also invokes String.op_Inequality. Its comparison graph and the
    # span transfer in InPlace require the exact CoreLib digest. Threshold
    # still executes the changed expansion and must show both capacity deltas.
    compare(hosts, out, caller, altered, [facade, altered], "il-change", synthetic=synthetic,
            control_core=core, blocked={
                "Full": ("0x06000004 IL_002F", "invalid String comparison definition"),
                "InPlace": ("0x06000007 IL_004E", "unsupported span transfer IL"),
            })
    compare(hosts, out, caller, core, [facade, core], "recovered")
    for stream in ("dispatch", "managed"):
        require(len({digest(out / f"{tag}.{stream}.tsv") for tag in ("linked", "reverse", "recovered")}) == 1,
                f"load order or prior failures changed {stream} events")


if __name__ == "__main__":
    main()
