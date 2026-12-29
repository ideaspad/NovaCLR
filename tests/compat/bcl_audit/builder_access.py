"""TASK-032/041. Differential StringBuilder accessors, CoreLib contracts and frame evidence.

python -B tests/compat/bcl_audit/builder_access.py --hosts PATH --runtime FX --out NEW
Optional --baseline-hosts OLD expects the pre-migration ParamName discrepancy.
The Windows x64 SDK 10.0.403 compiler is invoked directly with the 10.0.14
reference pack. No restore is needed. A mismatch or missing input exits nonzero.
"""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent
OWNER = "System.Text.StringBuilder::"
# Site names, not fixture tokens, select the observations. The raw caller
# MethodDef, callvirt, MemberRef and CoreLib MethodDef are checked per event.
TARGETS = {
    "get_Length": ("060047E5", "0A000009", "0000000E"),
    "get_Chars": ("060047E7", "0A00000A", "00000010"),
    "set_Chars": ("060047E8", "0A00000B", "00000011"),
    "get_MaxCapacity": ("060047E0", "0A00000E", "00000009"),
    "get_Capacity": ("060047DE", "0A00000F", "00000007"),
}
SITES = [
    ("Length", "0006", "get_Length", 4, 0),
    ("At", "0007", "get_Chars", 4, 2),
    ("Set", "0013", "set_Chars", 4, 2),
    ("Limit", "0006", "get_MaxCapacity", 4, 0),
    ("Capacity", "0006", "get_Capacity", 4, 0),
    ("Walk", "0063", "set_Chars", 5, 0),
    ("Walk", "007C", "get_Chars", 45, 0),
    ("Edit", "004C", "set_Chars", 5, 0),
    ("Edit", "0053", "get_Chars", 5, 0),
    ("Edit", "005F", "get_Length", 5, 0),
    ("Edit", "006A", "get_Chars", 5, 0),
    ("Empty", "0025", "get_Chars", 5, 5),
    ("Empty", "002F", "get_Length", 5, 0),
    ("Rejected", "0031", "set_Chars", 5, 5),
    ("Rejected", "003B", "get_Chars", 5, 0),
]
NAMES = list(dict.fromkeys(row[0] for row in SITES))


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
    shutil.copyfile(HERE / "BuilderAccess.cs.in", source)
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
    path, *metadata = reference.stderr.decode("utf-8").splitlines()
    require(digest(Path(path)) == digest(core), "reference process loaded a different CoreLib")
    for member, (token, _, _) in TARGETS.items():
        require(any(line.startswith(token + " 00000886 00000000 ") and f" {member}(" in line
                    for line in metadata), f"missing CoreLib method {member}")
    rows = [r.split("\t") for r in reference.stdout.decode("ascii").splitlines()]
    require([row[1] for row in rows] == NAMES and all(len(row) == 7 and row[0] == "Entry" for row in rows),
            "reference case set")
    require(rows[1][2:] == ["55357", "56898", "-2", "-1", "-2"] and rows[-1][2:] == ["99"] * 5,
            "reference UTF-16 or exception contract")
    return caller


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8").splitlines()]


def check_trace(dispatch, managed, caller, core, legacy):
    native = Counter()
    events = Counter()
    calls = Counter()
    source = digest(caller)
    target = digest(core)
    for name, offset, member, hits, faults in SITES:
        method = f"06{NAMES.index(name) + 2:06X}"
        token, ref, old = TARGETS[member]
        entry, il = "Entry::" + name, "IL_" + offset
        if legacy:
            native[(entry, il, old, entry, method)] += hits
            continue
        root = (entry, source, method, il, ref, target, token, OWNER + member)
        events[root + ("enter",)] += hits
        events[root + ("return",)] += hits - faults
        events[root + ("unwind",)] += faults
        calls[(OWNER + member, il, "20000", token, entry, method)] += hits - faults
        calls[(OWNER + member, il, "20001", token, entry, method)] += faults
    rows, frames = table(dispatch), table(managed)
    require(all(len(row) == 6 for row in rows) and all(len(row) == 9 for row in frames), "trace shape")
    # Only public accessor sites in the fixture belong to this expectation.
    # Append(char) can enter more CoreLib accessors under ExpandByABlock.
    accessors = {OWNER + member for member in TARGETS}
    actual = Counter(tuple(row) for row in frames
                     if row[7] in accessors and row[8] != "throw" and row[1] != target)
    require(actual == events, f"managed accessors {actual - events} / {events - actual}")
    actual = Counter(tuple(row) for row in rows if row[0] in accessors)
    require(actual == calls, f"accessor exits {actual - calls} / {calls - actual}")
    sites = {("Entry::" + name, "IL_" + offset) for name, offset, *_ in SITES}
    actual = Counter((r[0], r[1], r[3], r[4], r[5]) for r in rows
                     if r[2].startswith("1") and (r[0], r[1]) in sites)
    require(actual == native, f"unexpected native accessors {actual - native} / {native - actual}")
    throws = Counter((r[2], r[3]) for r in frames if r[7].startswith(OWNER) and r[8] == "throw")
    expected = {("060047E7", "IL_001D"): 4, ("060047E7", "IL_0036"): 3,
                ("060047E8", "IL_0027"): 5, ("060047E8", "IL_004B"): 2}
    require(throws == ({} if legacy else expected), "incorrect throw locations")
    if legacy:
        return
    helper = "System.SR::get_ArgumentOutOfRange_IndexMustBeLess"
    for member, action in [(helper, "enter"), (helper, "return"), ("System.SR::GetResourceString", "service"),
                           ("System.ArgumentOutOfRangeException::.ctor", "service"),
                           ("System.IndexOutOfRangeException::.ctor", "service")]:
        require(sum(row[5] == target and row[7:] == [member, action] for row in frames) == 7,
                f"exception path {member} {action}")


def compare(hosts, out, caller, core, deps, tag, legacy=False, refusal=None):
    dispatch, managed = [out / f"{tag}.{item}.tsv" for item in ("dispatch", "managed")]
    oracle = out / "oracle.tsv"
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
    else:
        # Deliberately preserve the pre-migration mismatch in hosts or dependency
        # sets still using the legacy handler. Never use it to generate oracle.tsv.
        if legacy:
            require(status == 1 and stderr.count(b"Entry::Rejected input=") == 5 and
                    stderr.count(b"expected=99 actual=-100 status=0") == 5, f"{tag} legacy behavior changed")
        else:
            require(status == 0 and not stderr, f"{tag} returned errors")
        expected = [f"PASS Entry::{name} 5" for name in (NAMES[:-1] if legacy else NAMES)] + expected
        check_trace(dispatch, managed, caller, core, legacy)
    require(stdout.decode("ascii").splitlines() == expected, f"{tag} host output")
    outcome = "pre-execution refusal" if refusal else "5 known ParamName mismatches" if legacy else "matched"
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
    compare(hosts, out, caller, core, [core], "no-facade", legacy=True)
    compare(hosts, out, caller, core, [facade], "missing-core", refusal=["At", "Set"])
    compare(hosts, out, caller, core, [facade, core, core], "duplicate-core", refusal=["At", "Set"])

    data = core.read_bytes()
    # Only NovaCLR sees these private copies. An authentic assembly identity
    # alone must not authorize a different layout, local type or memory access.
    for tag, before, after, methods in (
        ("layout", b"m_ChunkPrevious\0", b"m_ChunkPreviouX\0", NAMES[:5]),
        ("local", bytes.fromhex("070212932808"), bytes.fromhex("070212932408"), ["At", "Set"]),
        ("field", bytes.fromhex("027BA1100004027BA0100004582A"),
         bytes.fromhex("027BA2100004027BA0100004582A"), ["Length"]),
        ("read-opcode", bytes.fromhex("067B9E10000407932A"), bytes.fromhex("067B9E10000407922A"), ["At"]),
        ("write-opcode", bytes.fromhex("067B9E10000407049D2A"), bytes.fromhex("067B9E1000040704932A"), ["Set"]),
    ):
        require(data.count(before) == 1 and len(before) == len(after), f"{tag} mutation drift")
        altered = out / tag / core.name
        altered.parent.mkdir()
        altered.write_bytes(data.replace(before, after))
        compare(hosts, out, caller, core, [facade, altered], tag, refusal=methods)
    data = caller.read_bytes()
    # Char and UInt16 have equal evaluation width but distinct member signatures.
    for tag, encoded, replacement, methods in (
        ("caller-key", "08B03F5F7F11D50A3A", "08B03F5F7F11D50A3B", ["At", "Set"]),
        ("caller-read", "0420010308", "0420010708", ["At"]),
        ("caller-write", "052002010803", "052002010807", ["Set"]),
    ):
        before, after = bytes.fromhex(encoded), bytes.fromhex(replacement)
        require(data.count(before) == 1 and len(before) == len(after), f"{tag} mutation drift")
        altered = out / tag / caller.name
        altered.parent.mkdir()
        altered.write_bytes(data.replace(before, after))
        compare(hosts, out, altered, core, [facade, core], tag, refusal=methods)
    compare(hosts, out, caller, core, [facade, core], "recovered")
    for stream in ("dispatch", "managed"):
        require(len({digest(out / f"{tag}.{stream}.tsv") for tag in ("linked", "reverse", "recovered")}) == 1,
                f"load order or prior failures changed {stream} events")


if __name__ == "__main__":
    main()
