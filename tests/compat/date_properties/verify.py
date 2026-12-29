"""TASK-042. Compare the locked Microsoft implementation and both NovaCLR hosts.

python -B tests/compat/date_properties/verify.py --hosts HOSTS --out NEW [--baseline OLD_HOSTS]
Requires the Windows x64 SDK 10.0.403 and the 10.0.14 reference and runtime packs.
HOSTS contains priority_plain.exe and bcl_audit_host.exe. No package restore is needed.
Set --dotnet to the dotnet.exe path to override PATH. Exit zero requires all checks.
"""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

SDK = "10.0.403"
PATCH = "10.0.14"
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
DATES = "Year Month Day DayOfYear DayOfWeek Kind Date Ticks TimeOfDay Hour Minute Second Millisecond Microsecond Nanosecond"
DURATIONS = "Days Hours Minutes Seconds Milliseconds Microseconds Nanoseconds"
PUBLIC = {"System.DateTime::get_" + prop for prop in DATES.split()}
PUBLIC.update("System.TimeSpan::get_" + prefix + prop
              for prefix in ("", "Total") for prop in DURATIONS.split())
PUBLIC.add("System.TimeSpan::get_Ticks")


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(dotnet, out, *, fixture="DateProperties", methods=50, site_count=55, public=PUBLIC, sweep=True):
    source = Path(__file__).with_name(fixture + ".cs").resolve()
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    dll = out / (fixture + ".dll")
    env = dict(os.environ, DOTNET_CLI_HOME=str(out), DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1")
    subprocess.run([dotnet, compiler, "-nologo", "-noconfig", "-nostdlib+", "-target:exe",
                    "-optimize+", "-deterministic+", "-langversion:14", "-out:" + str(dll),
                    "-pathmap:" + str(source.parent) + "=/_", "-r:" + str(ref / "System.Runtime.dll"),
                    "-r:" + str(ref / "System.Console.dll"), source],
                   cwd=out, env=env, timeout=180, check=True)
    settings = {"runtimeOptions": {"tfm": "net10.0", "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(settings), encoding="ascii")
    expected = subprocess.run([dotnet, "exec", "--fx-version", PATCH, dll], cwd=out, env=env,
                              timeout=120, check=True, capture_output=True)
    (out / "oracle.tsv").write_bytes(expected.stdout)
    (out / "sites.tsv").write_bytes(expected.stderr)
    rows = expected.stdout.decode("ascii").splitlines()
    cases = {row.split("\t")[1]: row for row in rows}
    require(len(cases) == len(rows) == methods + int(sweep), "fixture inventory")
    if sweep:
        require(cases.pop("Sweep").split("\t")[2:] == ["2000"] * 4 + ["1999"], "year partitions")
    sites = [row.split("\t") for row in expected.stderr.decode("ascii").splitlines()]
    require(len(sites) == site_count and {row[0] for row in sites} == set(cases) and
            {row[5] for row in sites} == public, "getter site inventory")
    return dll, cases, sites, [row for row in rows if row.startswith(fixture + "\tSweep\t")]


def run(hosts, dll, label, rows, deps, *, plain=False, reject=0, fault=None):
    out = dll.parent
    inputs = out / (label + ".tsv")
    inputs.write_text("\n".join(rows) + "\n", encoding="ascii")
    exe = hosts / ("priority_plain.exe" if plain else "bcl_audit_host.exe")
    raw = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    result = subprocess.run([exe, *[part for dep in deps for part in ("--load", dep)], dll, inputs,
                             *([] if plain else [raw, managed])],
                            capture_output=True, cwd=out, timeout=240)
    (out / (label + ".log")).write_bytes(result.stdout + result.stderr)
    log = (result.stdout + result.stderr).decode("ascii", errors="replace")
    count = len(rows) * 5
    exceptions = count if fault else 0
    require(result.returncode == int(bool(reject or fault)) and "sentinel overwritten" not in log and
            f"methods={len(rows)} rows={count} exceptions={exceptions}" in log, label + "\n" + log[:1200])
    if reject:
        require(sum(line.endswith(f" status={reject}") for line in log.splitlines()) == count and
                not raw.read_bytes() and not managed.read_bytes(),
                f"{label} dispatched or wrong rejection status")
        return
    if fault:
        require(log.count(" status=6") == count and log.count(fault) == count, label + "\n" + log[:1200])
    else:
        require(log.count("PASS " + dll.stem + "::") == len(rows) and not result.stderr, label + "\n" + log[:1200])
    if not plain:
        return [row.split("\t") for row in raw.read_text(encoding="ascii").splitlines()], [
            row.split("\t") for row in managed.read_text(encoding="ascii").splitlines()]


def separate_constructors(dll, captured, core=CORE):
    """Verify whole constructor calls before counting the property/conversion probes."""
    raw, events = captured
    caller = digest(dll)
    known = {"System.DateOnly::.ctor": {"06001061"},
             "System.DateTimeOffset::.ctor": {"06001160"},
             "System.DateTime::.ctor": {"060010AC", "060010AF", "060010B0", "060010B1", "060010B9"},
             "System.TimeSpan::.ctor": {"0600251A"},
             "System.TimeOnly::.ctor": {"060024C1", "060024C2", "060024C3", "060024C4", "060024C5"}}
    groups, outside, stack, current = [], [], [], []
    pending = Counter()
    for row in events:
        require(len(row) == 9, "invalid event shape")
        if not stack:
            if row[1] != caller or row[7] not in known:
                outside.append(row)
                continue
            require(row[-1] == "enter" and row[6] in known[row[7]], "unexpected public constructor")
        require(row[5] == core, "constructor left its implementation module")
        current.append(row)
        action = row[-1]
        if action in ("enter", "service", "throw"):
            if stack:
                require(row[0] == stack[-1][0] and row[1] == core and row[2] == stack[-1][6],
                        "constructor callee source")
            if action == "enter":
                stack.append(row[:-1])
        else:
            require(action in ("return", "unwind") and stack and stack.pop() == row[:-1],
                    "unmatched constructor event")
            if not stack:
                groups.append(current)
                current = []
                status = "20000" if action == "return" else "20001"
                pending[row[0], row[2], row[3], row[4], row[6], row[7], status] += 1
    require(not stack and not current, "unclosed constructor")
    remaining, i = [], 0
    while i < len(raw):
        row = raw[i]
        if row[2] in ("28", "73") and i + 1 < len(raw):
            after = raw[i + 1]
            key = row[4], row[5], row[1], row[3], after[3], after[0], after[2]
            if pending[key]:
                require(after[1] == row[1] and after[4:] == row[4:], "wrong constructor dispatch")
                pending[key] -= 1
                i += 2
                continue
        remaining.append(row)
        i += 1
    require(not pending.total(), "missing constructor dispatch")
    return (remaining, outside), groups


def verify_trace(dll, sites, captured, legacy=False, *, public=PUBLIC, nested=None):
    (raw, events), constructors = separate_constructors(dll, captured)
    caller = digest(dll)
    expected = Counter()
    calls = Counter()
    for name, method, offset, operand, definition, target, _ in sites:
        entry = dll.stem + "::" + name
        expected[entry, caller, method, offset, operand, CORE, definition, target] += 5
        calls[entry, method, offset, operand] += 5
    actual_calls = Counter()
    for i, (_, offset, kind, operand, entry, method) in enumerate(raw):
        key = (entry, method, offset, operand)
        if kind != "28" or key not in calls:
            continue
        actual_calls[key] += 1
        after = raw[i + 1]
        require(after[1] == offset and after[4:] == [entry, method], "mismatched dispatch site")
        if legacy:
            require(0x10000 <= int(after[2], 16) < 0x20000, "expected retained native binding")
        else:
            require(after[2] == "20000" and
                    (entry, caller, method, offset, operand, CORE, after[3], after[0]) in expected,
                    "missing original return")
    require(actual_calls == calls, "getter call count mismatch")
    stack, roots, entered, returned, services = [], Counter(), Counter(), Counter(), Counter()
    for row in events:
        require(len(row) == 9 and row[1] in (CORE, caller) and row[5] == CORE, "wrong implementation or event")
        edge = tuple(row[:-1])
        if row[-1] == "enter":
            if stack:
                require(row[0] == stack[-1][0] and row[1] == CORE and row[2] == stack[-1][6], "wrong caller")
            else:
                require(row[1] == caller, "wrong source")
                if row[7] in public:
                    roots[edge] += 1
            stack.append(edge)
            entered[row[6], row[7]] += 1
        elif row[-1] == "service":
            require(stack and row[2] == stack[-1][6] and row[1] == CORE, "unattributed service")
            services[row[7]] += 1
        else:
            require(row[-1] == "return" and stack and stack.pop() == edge, "wrong return or unwind")
            returned[row[6], row[7]] += 1
    require(not stack and returned == entered and roots == (Counter() if legacy else expected),
            "incomplete return or root evidence")
    if not legacy:
        helpers = {("06001109", "System.DateTime::GetYear"): 15, ("0600064C", "System.Math::DivRem"): 15,
                   ("06002A7F", "System.ValueTuple`2::.ctor"): 15, ("0600063A", "System.Math::BigMul"): 15,
                   ("060010CC", "System.DateTime::get_UTicks"): 90, ("060010CD", "System.DateTime::get_InternalKind"): 10,
                   ("060010AD", "System.DateTime::.ctor"): 10, ("0600251A", "System.TimeSpan::.ctor"): 10}
        expected_helpers = helpers if nested is None else nested
        require(all(entered[key] == count for key, count in expected_helpers.items()), "missing nested method body")
    return dict(public_getters=len({key[-1] for key in roots}), getter_calls=roots.total(),
                setup_constructors=len(constructors),
                enters=entered.total(), returns=returned.total(), services=dict(services),
                methods={token + " " + name: n for (token, name), n in sorted(entered.items())})


def verify(opts):
    dotnet, out = opts.dotnet.resolve(), opts.out.resolve()
    fx = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    runtime, core = fx / "System.Runtime.dll", fx / "System.Private.CoreLib.dll"
    require(digest(runtime) == FACADE and digest(core) == CORE, "wrong Microsoft implementation")
    out.mkdir(parents=True)
    caller, cases, sites, sweep = build(dotnet, out)
    hosts = opts.hosts.resolve()
    deps = [runtime, core]
    report = {"caller": digest(caller), "core": CORE, "runtime": FACADE, "sdk": SDK, "patch": PATCH,
              "audit": digest(hosts / "bcl_audit_host.exe"), "plain": digest(hosts / "priority_plain.exe")}
    if opts.baseline:
        old = opts.baseline.resolve()
        report["baseline_host"] = digest(old / "bcl_audit_host.exe")
        report["baseline"] = verify_trace(caller, sites, run(old, caller, "old", cases.values(), deps), legacy=True)
    run(hosts, caller, "plain", cases.values(), deps, plain=True)
    run(hosts, caller, "years", sweep, deps, plain=True)
    report["candidate"] = verify_trace(caller, sites, run(hosts, caller, "audit", cases.values(), deps))
    keys = ("Year", "Kind", "Ticks", "TimeOfDay")
    subset = [cases[k] for k in keys]
    raw, frames = run(hosts, caller, "no-facade", subset, [])
    require(raw and not frames, "no-facade compatibility path must not claim original execution")
    verify_trace(caller, [site for site in sites if site[0] in keys], (raw, frames), legacy=True)
    run(hosts, caller, "missing", subset, [runtime], reject=5)
    run(hosts, caller, "duplicate", subset, [runtime, core, core], reject=5)

    # Test an isolated image only. Never send a modified file to the Microsoft reference process.
    signatures = {row[0]: bytes.fromhex(row[-1]) for row in sites if row[0] in ("Kind", "DayOfWeek")}
    fixture = caller.read_bytes()
    bad_caller = out / "wrong-enum.dll"
    for src, dst in (("Kind", "DayOfWeek"), ("DayOfWeek", "Kind")):
        # Both enums use an Int32 storage slot. The caller's actual type must still match.
        a, b = signatures[src], signatures[dst]
        require(len(a) == len(b) < 128 and a != b and a[:3] == bytes.fromhex("200011"), "enum signature")
        prefix = bytes([len(a)])
        require(fixture.count(prefix + a) == 1, "ambiguous enum signature")
        bad_caller.write_bytes(fixture.replace(prefix + a, prefix + b))
        run(hosts, bad_caller, "wrong-" + src, [cases[src]], deps, reject=5)
    bad_caller.unlink()
    image = core.read_bytes()
    clone = out / "changed.dll"
    constructor = bytes.fromhex("02037D8A0E000A02047D8B0E000A2A")
    pair = bytes.fromhex("0B0002151188500209090909")
    # The locked CoreLib has two adjacent GenericParam rows for ValueTuple`2.
    # Give the first UInt32 argument an incompatible reference-type constraint.
    parameters = bytes.fromhex("0000000028040000906900000100000028040000349E0000")
    for label, src, dst, rows, status in (
        ("date-layout", b"_dateData\0", b"_dateDatx\0", subset, 5),
        ("interval-layout", b"_ticks\0", b"_tixks\0", [cases["TimeOfDay"]], 5),
        ("signed-member", pair, pair.replace(b"\x09\x09\x09\x09", b"\x09\x08\x09\x09"), [cases["Year"]], 5),
        ("tuple-constraint", parameters, parameters[:2] + b"\x04" + parameters[3:], [cases["Year"]], 5),
        ("duplicate-store", constructor, constructor.replace(b"\x8B", b"\x8A"), [cases["Year"]], 3),
    ):
        require(image.count(src) == 1 and len(src) == len(dst) and src != dst, "ambiguous change " + label)
        clone.write_bytes(image.replace(src, dst))
        run(hosts, caller, label, rows, [runtime, clone], reject=status)
    clone.unlink()
    require(digest(core) == CORE and digest(caller) == report["caller"], "input mutation")
    reverse = verify_trace(caller, sites, run(hosts, caller, "recovery", cases.values(), deps[::-1]))
    require(reverse == report["candidate"], "changed paths after rejection")
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("PASS 50 methods, 250 inputs, 9999 years, 90 rejections, reverse-order recovery")
    print("PASS", report["candidate"]["public_getters"], "getters,", report["candidate"]["getter_calls"],
          "getter entries,", report["candidate"]["enters"], "total managed entries")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", type=Path, default=Path(shutil.which("dotnet") or "dotnet"))
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    verify(parser.parse_args())
