"""Read-only replay of four TASK-054 caller probes, Python 3.11+.

python -B verify_callers.py --capture WORK --hosts BUILD/tests/compat/priority
WORK contains list, gettype, argument-null and sum from one frozen Release run.
Use that run's original two host executables. No binary is launched.
The frozen Sum default reference here is Windows x64 with 8 Int32 lanes.
Exit 0 confirms expected evidence including failures. Exit 1 indicates drift.
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path, PureWindowsPath
import sys


INPUTS = (0, 1, -1, -(2**31), 2**31-1)
CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
FACADE = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
LINQ = "1c6886fb239a6af59da0dc1561d9f010e2e983a1e826d6e8f8a61f7ea42a3af1"
HOSTS = ("priority_plain.exe", "bcl_audit_host.exe")
CALLERS = {
    "ListResize.dll": "b5945cc97d20bbbbd3673f9e2f4d1b3f3d531e00a04bb4834f9ef91f93c86967",
    "Probe.dll": "cd9773cc1efb17b9c0472d71f1a5e9099974b4616f565508040f70549502b727",
    "NullClient.dll": "96b815ed05ca560c8e0ce8032654c5484df848d23b4034aceb706743a58ebfc5",
    "NullBridge.dll": "6f7ec43c3e558c3a581ffbfe9abee3e3a97cd683d57d4cfe3ed6b146c74108df",
}
PRIORITY = "c024e216bd3dc56da2ff72e0b3be0b71fa6f367485f1f0c565cc342ab7153fc0"
# The caller probes share their route and oracle locks. The main Priority
# streams, both pairs of executables and SumProbe DLL are batch-specific.
COMMON_INPUTS = {
    "loads.csv": "3a1111a712701994f8b86fcd1c25ec7036f0d6f9ca9cc2db7e3f9daaab050b95",
    "original.tsv": "4aae23e4c2006f7af5cae02b3703ae104487a60d05112cf9c94aa19c7b3405bf",
    "route-trace.tsv": "265a59c0ce6c7909b6fcd950802cda10b5747e6c0af36c23f6b16cd46c225c66",
    "scan.jsonl": "a9e110f854334214af53bb7b0d96fb3a9ae4acadec763ee6f0f6297dfa3d193d",
}
BATCHES = {
    "bcl-mixed": {
        "SumProbe.dll": "e0a65bcdfbee0db328c2febd755116921712ee257c5433107392135413b9ba4c",
        "hosts": ("3d8341c99d9e7f815c26fd68832bb0cc528eb3f579c43906bf419e15d16089ea",
                  "d17d04021150c6e22fb39065b0eb0beea9540c542554cb039172a522880e69b8"),
        "ablation": ("e492feace1ceb3c85f8606b3caf7526a1ce3be5d07be59ab75db5a7ac02e8ee8",
                     "8e0591f19f6eda8fab5d3fd2ee95a23c7cf2877369119a69dde773990ec51037"),
        "priority/audit.tsv": "74779e574b89bdb745e1c48aeb2a8b296f9456908cd50ed4197f869d5a55aeb6",
        "priority/managed.tsv": "8302c1339521d225a70bdb6dd6f75658a826dc741fd44d1bfbd8584fb0a8ace2",
    },
    "bcl-signed": {
        "SumProbe.dll": "0c51cc7a2a1961b2be8f7f203a2f408ddecad01e734cfa34096b4b4da88aecb0",
        "hosts": ("c11672917cf92a41b90497a95780977cb31107d32c0208d69d9b254c5998a51d",
                  "8fd230a4bdbf747af98077fd80e0cb71d0964014a33e30e4a8a41cb276f8ccb4"),
        "ablation": ("c4ccff9e53236e36fc7e6669c4c5f14f81e85e32bde7752da932963d85146849",
                     "9e6609a3a7b5045e06ad3e73494c65f707fe94985c24009fe9e4687d765226d8"),
        "priority/audit.tsv": "43e10217780b562ae2c5d4590389d2cbdefcf81627ee369a87436165f31ae8cb",
        "priority/managed.tsv": "c610008bc365b62fe5493e9210f8be64c338ad54283ddf67eb29fdf71958433b",
    },
}
REPLAY = "7c9551440662aef1c5b33df5639d4a45bfc27e9a1191ee79311dd922a6dab3ee"
# Independent .NET 10.0.14 answers and IL sites. Normalize the line endings.
LOCKS = {
    "list/oracle.tsv": "a02f433952175d2bdef217ae42392a3f35b3644fe81203c6f765ad4b40542f93",
    "list/sites.tsv": "3baf40bc319dd497c8bd28aef8f6d175a0684b452f2224f33f817cbd1108a951",
    "gettype/oracle.tsv": "22083b6f29703f188b66d8d27c39516f1025f83cabdd2b724f6d243516d73749",
    "gettype/sites.tsv": "339966bff089fd27bd888e3e53acb4e49bc28fd28cffcb4d18d2d2fbf69d2fe0",
    "argument-null/oracle.tsv": "c487253b3caa475295eee6aad657bdccb6ecc46e8fa11b9d618657bb8cc579cd",
    "argument-null/oracle.log": "3c91968caa77606d4567d3486d54f8af0f445b2b6d3edc675409efd85d3aa463",
    "sum/default.out": "660545e7d6a4b8f410af313f85b947a989218ae2fde7a0a95c4ab4109a10d7ba",
    "sum/portable.out": "ddc85022e5e23fcf971e11e5f6bc6cfc9142fd35ea8ada3bae282f0ba8783f24",
}


# Byte integrity of the frozen caller dispatch streams, including unrelated
# control operations. This cannot establish correctness without the oracle.
DISPATCH = {
    ("list", "baseline restore"): "d859e4212cbbe91d8d091ea7c430b47254c643351ef8829c7c5aeaa304b2129f",
    ("list", "without"): "835d5c46a9c2410338a9a71b9fe94f68e57e78c7a0406b7ada143b56cef8dcde",
    ("gettype", "isolated loaded"): "187c4e740230c80dca8a35da5d30bf1cd9785f7172a922ccb6fc57969a19759e",
    ("argument-null", "absent direct"): "8ed0bd2d63a1ff04bf1a5de939a3f8c033a005211abce269dd9884b43ce7e51b",
    ("argument-null", "escape"): "3f4fcfc3b2b43af9a404f737f6bdb749eac982e149b2376b2a445245d6ba0aa2",
    ("argument-null", "foreign"): sha256(b"").hexdigest(),
    ("sum", "default portable"): "e22259b64fee3a9895e8ec5af9af45fe1cf2406033b71661705e154cf8dd797d",
}


def check(ok, message):
    if not ok:
        raise ValueError(message)


def lines(path):
    return path.read_text(encoding="utf-8").splitlines()


def table(path):
    return [s.split("\t") for s in lines(path)]


def read_json(path):
    def unique_keys(pairs):
        obj = dict(pairs)
        check(len(obj) == len(pairs), "duplicate JSON key in " + path.name)
        return obj

    return json.loads(path.read_bytes(), object_pairs_hook=unique_keys)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def checked_input(root, hosts):
    host_locks = {name: digest(hosts / name) for name in HOSTS}
    check(len(set(host_locks.values())) == 2, "host identities")
    replay = read_json(root / "gettype/replay.json")
    keys = {"callers", "capture", "dispatches", "inputs", "ops", "priority", "sites"}
    check(isinstance(replay, dict) and set(replay) == keys and replay["capture"] in BATCHES,
          "GetType wrong historical batch")
    batch = BATCHES[replay["capture"]]
    caller_locks = {**CALLERS, "SumProbe.dll": batch["SumProbe.dll"]}
    check(tuple(host_locks.values()) == batch["hosts"], "GetType wrong historical host pair")
    priority = {key: batch[key] for key in ("priority/audit.tsv", "priority/managed.tsv")}
    check(replay["inputs"] == {**COMMON_INPUTS, **priority}, "GetType wrong historical batch inputs")
    check(tuple(digest(root / "list" / name) for name in HOSTS) == batch["ablation"],
          "List wrong ablation host pair")
    for rel, expected in LOCKS.items():
        data = lines(root / rel)
        if rel == "list/sites.tsv":
            check(PureWindowsPath(data.pop(0)).parts[-2:] == ("10.0.14", "System.Private.CoreLib.dll"),
                  "List oracle framework")
        check(sha256("\n".join(data).encode()).hexdigest() == expected, rel)
    identities = {}
    for folder, dll in (("list", "ListResize"), ("argument-null", "NullClient"),
                        ("gettype", "Probe"), ("sum", "SumProbe")):
        base = root / folder
        if folder in ("list", "argument-null"):
            values = [s.split("  ", 1) for s in lines(base / "inputs.sha256")]
            info = {PureWindowsPath(path).name: h for h, path in values}
            check(len(info) == len(values), folder + " ambiguous input")
        elif folder == "gettype":
            info = read_json(base / "inputs.json")
        else:
            info = read_json(base / "summary.json")["sha256"]
            check(info["System.Linq.dll"] == LINQ, "Linq identity")
        caller = base / "caller/bin/Release/net10.0" / (dll + ".dll")
        check(digest(caller) == caller_locks[caller.name], "caller DLL drift " + caller.name)
        expected = {**host_locks, caller.name: digest(caller), "System.Private.CoreLib.dll": CORE,
                    "System.Runtime.dll": FACADE}
        if folder == "argument-null":
            for path in (caller.with_name("NullBridge.dll"), base / "bridge/bin/Release/net10.0/NullBridge.dll"):
                check(digest(path) == info["NullBridge.dll"] == CALLERS["NullBridge.dll"], "NullBridge identity")
        check(expected.items() <= info.items(), folder + " caller/host identity")
        identities[folder] = info
    return identities, replay


def host_group(base, label, dll, answers, faults):
    """Match the independent reference, every sentinel and the ordered first-error records."""
    rows, success, diagnostics, results = [], [], [], []
    thrown = 0
    for name, want in answers.items():
        rows.append(["Entry", name, *want])
        good = True
        for x, value in zip(INPUTS, want, strict=True):
            status, actual = 0, value
            if name in faults and (name != "Escape" or x < 0):
                good = False
                status, method, pc, reason = faults[name]
                thrown += int(status == 6)
                actual = str(INPUTS[-1] if int(value) == INPUTS[-2] else INPUTS[-2])
                diagnostics.extend([
                    f"Entry::{name} input={x} expected={value} actual={actual} status={status}",
                    f"  invoke: 0x{method} {pc}: {reason} [{dll}.dll!Entry.{name}]",
                ])
            results.append([name, str(x), value, actual, str(status)])
        if good:
            success.append(f"PASS Entry::{name} 5")
    n = len(answers)
    success.append(f"NovaCLR priority methods={n} rows={5*n} exceptions={thrown}")
    check(table(base / (label + ".tsv")) == rows, label + " host inputs")
    plain, audit = [base / f"{label}.{Path(name).stem}.log" for name in HOSTS]
    check(plain.read_bytes() == audit.read_bytes(), label + " host disagreement")
    check(lines(plain) == success + diagnostics, label + " status, first error or output")
    if dll != "ListResize":
        check(table(base / (label + ".results.tsv"))[1:] == results, label + " results")
    events = table(base / (label + ".dispatch.tsv"))
    frames = table(base / (label + ".managed.tsv"))
    blocked = {"Entry::" + name for name, data in faults.items() if data[0] != 6}
    check(all(len(e) == 6 and e[0] not in blocked and e[4] not in blocked for e in events),
          label + " execution before refusal")
    check(not frames or dll == "ListResize", label + " unexpected managed call")
    return events, frames


def answers(base):
    return {name: values for _, name, *values in table(base / "oracle.tsv")}


def pairs(events, expected, handler, op):
    """Every observed service must immediately follow its exact call site and vice versa."""
    seen = []
    for i, row in enumerate(events):
        if row[2:4] == [handler, op]:
            prev = events[i-1]
            check(i and prev[:2] + [handler, op] + prev[4:] == row, "unpaired service " + handler)
            seen.append(prev)
    check(seen == expected and [r for r in events if r in expected] == expected,
          "call site/target mismatch " + handler)


def original_source(data):
    """Undo just the omitted List.Add entry from the ablation source."""
    start = data.index(b"constexpr Entry entries[] = {")
    end = data.index(b"\n};", start)
    needle = b"\n    {\"AddRange\","
    pos = data.index(needle, start, end)
    if data[pos-1] == 13:
        pos -= 1
    return data[:pos] + b"""    {"Add", Op::Add, 'V', "T"},""" + data[pos:]


def check_list(base, identity):
    original = original_source((base / "without.cpp").read_bytes())
    check(sha256(original).hexdigest() == identity["list_value.cpp"] ==
          "aeb8a848f81c5135c05b3e828acac1787082c1a514535b34cf1d1ae0885beacd", "List source ablation")
    hosts = {digest(base / name) for name in HOSTS}
    check(len(hosts) == 2 and hosts.isdisjoint(identity[k] for k in HOSTS), "List ablation host collision")
    links = [s for s in lines(base / "compile.log") if s.startswith("link ")]
    check(len(links) == 2 and all(f"/out:{name} " in row and " without.obj " in row
                                 for row, name in zip(links, HOSTS)), "List link record")
    sites = table(base / "sites.tsv")[1:]
    faults = {name: (5, method, pc, "unsupported constructed receiver") for name, method, pc, _, _ in sites}
    expected = []
    for name, method, pc, token, target in sites:
        check(target == "0600A450", "List target")
        key = "Entry::" + name
        expected.extend([[key, pc, "6F", token, key, method]] * 5)
    body = ["Entry::Control", identity["ListResize.dll"], "06000005", "IL_0004",
            "0A000013", CORE, "06000632", "System.Math::Abs"]
    for label in ("baseline", "without", "restore"):
        omit = label == "without"
        events, frames = host_group(base, label, "ListResize", answers(base), faults if omit else {})
        pairs(events, [] if omit else expected, "100B8", "0000000B")
        check(frames == [body + ["enter"], body + ["return"]] * 5, "List control")
    without = table(base / "without.dispatch.tsv")
    controls = {"Entry::Existing", "Entry::Control"}
    expected = [s for s in table(base / "baseline.dispatch.tsv") if s[4] in controls]
    check(without == expected, "List controls under ablation")
    for suffix in ("dispatch.tsv", "managed.tsv", "priority_plain.log", "bcl_audit_host.log", "tsv"):
        check((base / ("baseline." + suffix)).read_bytes() == (base / ("restore." + suffix)).read_bytes(),
              "List restore " + suffix)


def check_type(base, historical):
    # This probe uses call instructions as well as callvirt. For type handles the
    # validation error points at a later instruction than the GetType operand.
    sites = table(base / "sites.tsv")
    limited = {
        "ByteSelf": (3, "06000011", "IL_0006", "operand type mismatch"),
        "Bytes": (5, "06000012", "IL_000B", "unsupported external type handle"),
        "Arrays": (3, "06000013", "IL_0006", "operand type mismatch"),
        "Strings": (3, "06000014", "IL_0006", "operand type mismatch"),
        "List": (3, "06000015", "IL_0005", "operand type mismatch"),
        "RuntimeId": (5, "06000016", "IL_000A", "unbound external method"),
        "Exception": (5, "06000017", "IL_000A", "unsupported external type handle"),
    }
    rows = answers(base)
    expected = []
    for name in rows:
        if name not in limited and name != "Null":
            expected.extend([s for s in sites if s[0] == "Entry::" + name] * 5)
    summary = dict(object_inputs=105, limited=30, null_caught=5, match=75,
                   dispatches=len(expected), other_Type_GetType_control=5)
    batches = {}
    for label in ("loaded", "isolated"):
        events, _ = host_group(base, label, "Probe", rows, limited)
        pairs(events, expected, "10072", "00000000")
        visits = [s for s in events if s in sites and s[0] == "Entry::Null"]
        check(visits == [s for s in sites if s[0] == "Entry::Null"] * 5, "GetType null")
        batches[label] = events
    check(batches["loaded"] == batches["isolated"], "GetType changed with framework")
    check(read_json(base / "fresh.json") == dict.fromkeys(batches, summary), "GetType counts")
    records = table(base / "replay.tsv")
    check(historical["priority"] == read_json(base / "inputs.json")["Priority.dll"] == PRIORITY
          and sha256("\n".join(lines(base / "replay.tsv")).encode()).hexdigest() == REPLAY,
          "GetType wrong historical batch")
    site_counts = {(row[1], row[2], row[3], row[4], row[5], row[6]): int(row[0]) for row in records}
    count = Counter()
    for site, visits in site_counts.items():
        check(site[3] == "0A000105" and visits > 0, "invalid historical method")
        count[site[2]] += visits
    check(len(records) == len(site_counts) == historical["sites"] == 46 and
          len({r[1] for r in records}) == historical["callers"] == 24 and
          count == historical["ops"] == {"28": 25, "6F": 203} and historical["dispatches"] == 228,
          "GetType historical counts")


def check_null(base):
    oracle = answers(base)
    sites = [s for s in table(base / "oracle.log") if s[0] != "escape"]
    reasons = {
        "ForeignRef": "unbound external method",
        "ForeignScalar": "unsupported foreign literal",
        "ForeignNested": "unsupported nested call",
        "Escape": "System.ArgumentNullException",
    }
    faults = {name: (6 if name == "Escape" else 5, method, pc, reasons[name])
              for name, method, pc, *_ in sites if name in reasons}
    direct = [n for n in oracle if n not in faults]
    groups = {"direct": direct, "absent": direct, "foreign": list(reasons)[:3], "escape": ["Escape"]}
    summary = []
    for label, names in groups.items():
        reject = {k: v for k, v in faults.items() if k in names}
        events, _ = host_group(base, label, "NullClient", {n: oracle[n] for n in names}, reject)
        expected = []
        if label == "foreign":
            check(not events, "NullBridge rejected after execution")
        else:
            for name in names:
                key = "Entry::" + name
                expected.extend([[key, pc, "28", operand, key, method]
                                 for owner, method, pc, operand, *_ in sites if owner == name] * 5)
        pairs(events, expected, "10075", "00000000")
        summary.append([label, str(len(names)*5), "15" if label == "foreign" else "0",
                        "2" if label == "escape" else "0", str(len(expected)), "0"])
    check(table(base / "summary.tsv")[1:] == summary, "ThrowIfNull summary")
    for suffix in ("dispatch.tsv", "results.tsv", "priority_plain.log"):
        check((base / ("direct." + suffix)).read_bytes() == (base / ("absent." + suffix)).read_bytes(),
              "ThrowIfNull changed with framework " + suffix)


def check_sum(base):
    refs = {group: {name: list(map(int, row)) for _, name, *row in table(base / (group + ".out"))}
            for group in ("default", "portable")}
    software = refs["portable"]
    events = {}
    target = []
    for index, name in enumerate(software, 1):
        if index <= 2:
            continue
        long_site = name in ("Cancel31", "Cancel32", "Cancel63", "Cancel64", "Overflow63", "Overflow64")
        offset = "IL_0016" if long_site else "IL_0015"
        key = "SumCases::" + name
        target.extend([[key, offset, "28", "0A00000F", key, f"06{index:06X}"]] * 5)
    for label, oracle in refs.items():
        check(lines(base / (label + ".tsv")) == lines(base / (label + ".out")), label + " reference")
        check(not (base / (label + ".managed.tsv")).read_bytes(), label + " managed Sum")
        events[label] = table(base / (label + ".dispatch.tsv"))
        pairs(events[label], target, "1002F", "00000006")
        passed, failed = [], []
        for name, expected in oracle.items():
            if expected == software[name]:
                passed.append(f"PASS SumCases::{name} 5")
            for x, want, value in zip(INPUTS, expected, software[name], strict=True):
                if want != value:
                    failed.append(f"SumCases::{name} input={x} expected={want} actual={value} status=0")
        passed.append("NovaCLR priority methods=14 rows=70 exceptions=0")
        for suffix, wanted in (("out", passed), ("err", failed)):
            p, q = [base / f"{label}.{host}.{suffix}" for host in ("plain", "audit")]
            check(p.read_bytes() == q.read_bytes() and lines(p) == wanted, label + " Sum host " + suffix)
    check(events["default"] == events["portable"], "Sum changed routes")
    rows = [[name, x, refs["default"][name][i], value, value]
            for name, data in software.items() for i, (x, value) in enumerate(zip(INPUTS, data, strict=True))]
    check(table(base / "comparison.tsv")[1:] == [list(map(str, r)) for r in rows], "Sum comparison")
    diff = [r for r in rows[10:] if r[2] != r[4]]
    summary = read_json(base / "summary.json")
    probes = {k: {p: values[p][0] for p in ("Accelerated", "Width")}
              for k, values in {**refs, "novaclr": software}.items()}
    check(summary["gate"] == "portable" and summary["sum_rows"] == len(target) == 60
          and summary["routes"] == {"native": 60, "managed": 0}
          and summary["differences"] == {"default": diff, "portable": []} and len(diff) == 9
          and summary["vectors"] == probes, "Sum hardware comparison")


def verify(root, hosts):
    info, historical = checked_input(root, hosts)
    check_list(root / "list", info["list"])
    check_type(root / "gettype", historical)
    check_null(root / "argument-null")
    check_sum(root / "sum")
    # Keep the more specific origin/first-error diagnostics above.
    for (folder, batches), expected in DISPATCH.items():
        for label in batches.split():
            path = root / folder / (label + ".dispatch.tsv")
            check(digest(path) == expected, f"dispatch drift {folder}/{label}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, required=True)
    parser.add_argument("--hosts", type=Path, required=True)
    args = parser.parse_args()
    try:
        verify(args.capture, args.hosts)
    except (ValueError, OSError, IndexError, KeyError, TypeError) as error:
        print("FAIL", error, file=sys.stderr)
        return 1
    print("PASS List<Int32>.Add 0600A450: 25 baseline, 3 x 5 refusals only under removal, 10 controls, 25 restored")
    print("PASS Object.GetType 060006EB: 75/105 match, 20 status 3, 10 status 5, 5 separate Type.GetType controls")
    print("PASS ThrowIfNull 06000C99: 45 direct native + 5 pointers, 3 x 5 outer refusals, 2 escaped exceptions")
    print("PASS Sum 0600010D: 60 native, 0 managed, software matches, 9 differences for width 8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
