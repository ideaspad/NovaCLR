"""Exercise cross-assembly EDI search, nested cleanup and leave continuations.

Run from the repository root with --hosts DIR --runtime DIR --out NEW.
The real Microsoft rows, including the five JIT offsets, remain in calls.tsv.
"""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parents[2] / "tools/compat" / name) for name in ("bcl_audit", "coverage")]
from linked_events import LinkedFrame, parse_events

from external_cases import build
from foreign_cleanup import run_hosts
from migration import require
from scalar_cases import framework

INPUTS = (0, 1, -1, -2147483648, 2147483647)
METHODS = (
    "Replay", "Retarget", "Filter", "EscapingFilter", "End", "Observe", "Cache", "Snapshot",
    "Caller", "Current", "Nested", "StaticGuard", "InspectText", "Preserve", "PlainLeave",
    "Exceptional", "CatchOnly", "CatchReturn", "CatchReplace", "CatchThrow", "TwoCleanup",
    "Guarded", "CatchNested", "ThrowOwn", "CatchFirst", "Double", "CatchCaller", "CaptureLeave",
    "CaptureInside", "ExternalFilter", "CurrentTwice", "Remote", "RemoteTwice", "Local",
    "LeaveOffset", "LeaveText", "LeaveOrdinal",
)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    out.mkdir(parents=True)
    require(subprocess.check_output(["dotnet", "--version"], timeout=60).strip() == b"10.0.403", "SDK")
    images = []
    for name in ("Origin", "Relay", "Entry"):
        code = (HERE / "dispatch_flow" / (name + ".cs")).read_text(encoding="utf-8")
        project = "<LangVersion>14.0</LangVersion><DebugType>none</DebugType>"
        if name == "Entry":
            project += "<OutputType>Exe</OutputType>"
        project += "</PropertyGroup>"
        if images:
            dep = images[-1].stem.removeprefix("Layer")
            project += f'<ItemGroup><ProjectReference Include="../{dep}/Layer{dep}.csproj" /></ItemGroup>'
        images.append(build(out / name, "Layer" + name, code, project))
    for dll in images[:-1]:
        require(digest(dll) == digest(images[-1].with_name(dll.name)), dll)
    oracle = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", images[-1]],
                            capture_output=True, timeout=120)
    (out / "calls.tsv").write_bytes(oracle.stdout)
    (out / "raw.tsv").write_bytes(oracle.stderr)
    require(oracle.returncode == 0, oracle.stderr[-512:])
    return images


def read_methods(out):
    bodies = {}
    stacks = {}
    for line in (out / "raw.tsv").read_text(encoding="utf-8").splitlines():
        case, x, index, module, mvid, owner, name, token, offset, il = line.split("\t")
        key = (owner, token)
        body = (name, bytes.fromhex(il), module, mvid)
        require(bodies.setdefault(key, body) == body, key)
        stack = stacks.setdefault((case, int(x)), [])
        require(case in METHODS and len(stack) == int(index), line)
        stack.append((key, int(offset)))
    # Distinguish an escaping exception from a finally entered by normal
    # leave, a finally entered by exceptional unwind and a catch inside it.
    for case, copies in (("PlainLeave", 2), ("ThrowOwn", 2), ("Double", 3), ("CaptureInside", 2)):
        for x in INPUTS:
            require(sum(key[0] == "Relay" and bodies[key][0] == case
                        for key, _ in stacks[case, x]) == copies, (case, x))
    return bodies, stacks


def expected(out, bodies, stacks):
    rows = (out / "calls.tsv").read_text(encoding="utf-8").splitlines()
    values = {}
    for method, line in zip(METHODS, rows, strict=True):
        entry, name, *raw = line.split("\t")
        require(entry == "Entry" and name == method and len(raw) == len(INPUTS), line)
        values[name] = list(map(int, raw))
    require(values["LeaveText"] == values["LeaveOrdinal"] == [1] * 5, "expected two visible frames")
    lines = [f"PASS Entry::{name} 5" for name in METHODS if name not in ("LeaveOffset", "LeaveText")]
    lines.append(f"NovaCLR priority methods={len(METHODS)} rows={5*len(METHODS)} exceptions=0")
    # The JIT maps these suspended positions to the method start. The VM
    # records each active leave, innermost first, including both in Double.
    sites = (("ThrowOwn", 3), ("PlainLeave", 7), ("Double", 17), ("Double", 27), ("Double", 17))
    for x, reference, (method, site) in zip(INPUTS, values["LeaveOffset"], sites, strict=True):
        trace = stacks["LeaveOffset", x]
        key, mapped = trace[-3 if x == INPUTS[3] else -2]
        name, code, _, _ = bodies[key]
        require(key[0] == "Relay" and name == method and code[site] == 0xDE, (x, trace))
        require(mapped == reference and reference != site, (x, mapped, site))
        lines.append(f"Entry::LeaveOffset input={x} expected={reference} actual={site} status=0")
    # The existing culture-sensitive overload refuses this formatted string.
    # LeaveOrdinal independently checks the text on both runtimes.
    for x in INPUTS:
        lines.append(f"Entry::LeaveText input={x} expected=1 actual=-2147483648 status=5")
        lines.append("  invoke: 0x06000026 IL_0019: unsupported invariant collation character "
                     "[LayerEntry.dll!Entry.LeaveText]")
    return lines


def audit(out, images, bodies):
    digests = {p.stem.removeprefix("Layer"): digest(p) for p in images}
    require(len(set(digests.values())) == 3, images)
    rows = [line.split("\t") for line in (out / "managed.tsv").read_text(encoding="ascii").splitlines()]
    roots = list(parse_events(rows))
    require(len(roots) == 230 and all(isinstance(item, LinkedFrame) for item in roots), len(roots))
    counts = Counter()
    for root, source, caller, site, member, target, method, name, event in rows:
        owner, function = name.split("::")
        require(target == digests[owner] and source in digests.values(), name)
        require(root.startswith("Entry::") and root[7:] in METHODS, root)
        counts[event] += 1
        if event in ("throw", "rethrow", "suspend", "resume"):
            actual, code, module, _ = bodies[owner, method]
            require(module == "Layer" + owner + ".dll" and function == actual, (name, module))
            require((source, caller, member) == (target, method, "00000000"), (root, event))
            pc = int(site[3:], 16)
            require(pc < len(code), site)
            if event == "rethrow":
                require(code[pc:pc+2] == b"\xfe\x1a", (name, site))
            if event == "throw":
                require(code[pc] in (0x28, 0x5B, 0x6F, 0x7A), (name, site))
    require(counts == {"enter": 765, "return": 106, "unwind": 659, "suspend": 90, "resume": 90,
                       "throw": 493, "rethrow": 68}, counts)


def check_rejections(plain, audit, fx, dlls, out):
    # Change a single static call to callvirt, retaining its MemberRef.
    # No fixture IL should be reached after this unsupported binding.
    core = out / "negative"
    core.mkdir()
    body = dlls[1].read_bytes()
    for entry, method, site in [("Current", "StackNow", 1), ("Remote", "Remote", 7)]:
        folder = core / entry
        folder.mkdir()
        record = next(row.split("\t") for row in (out / "raw.tsv").read_text(encoding="utf8").splitlines()
                      if row.startswith(entry + "\t0\t") and "\tRelay\t" + method + "\t" in row)
        il = bytes.fromhex(record[9])
        require(body.count(il) == 1 and il[site] == 0x28, record)
        changed = folder / dlls[1].name
        changed.write_bytes(body.replace(il, il[:site] + b"\x6f" + il[site + 1:]))
        cases = folder / "cases.tsv"
        cases.write_bytes(next(row for row in (out / "calls.tsv").read_bytes().splitlines(keepends=True)
                               if row.split()[1].decode() == entry))
        result = run_hosts(plain, audit, [dlls[0], changed, *fx], dlls[-1], cases, folder)
        token = record[7]
        diagnostic = f"  invoke: 0x{token} IL_{site:04X}: unsupported external callvirt [LayerRelay.dll!Relay.{method}]"
        expected = ["NovaCLR priority methods=1 rows=5 exceptions=0"]
        answers = cases.read_text(encoding="utf-8").split()[2:]
        for x, value in zip(INPUTS, answers, strict=True):
            expected.extend([f"Entry::{entry} input={x} expected={value} actual=-2147483648 status=5", diagnostic])
        require(result == (1, expected), (entry, result))
        for name in ("dispatch.tsv", "managed.tsv"):
            require((folder / name).read_bytes() == b"", "entered an invalid graph")


def verify(hosts, runtime, out, images):
    plain, audit_host = (hosts / (name + ".exe") for name in ("priority_plain", "bcl_audit_host"))
    fx = framework(runtime)
    cases = out / "calls.tsv"
    inputs = [*images, *fx, plain, audit_host, cases, out / "raw.tsv"]
    pins = {p: digest(p) for p in inputs}
    (out / "inputs.sha256").write_text("".join(
        f"{value}  {path.name}\n" for path, value in pins.items()), encoding="utf-8")
    bodies, traces = read_methods(out)
    reference = expected(out, bodies, traces)
    result = run_hosts(plain, audit_host, [*images[:2], *fx], images[-1], cases, out)
    require(result == (1, reference), result)
    audit(out, images, bodies)
    check_rejections(plain, audit_host, fx, images, out)
    require(all(digest(p) == value for p, value in pins.items()), "input drift")
    print("Both hosts matched 175 values, with 5 leave offsets differing from JIT locations, "
          "5 collation refusals and 10 invalid callvirt controls")
    print("Audited 230 roots, 493 throws and 68 rethrows with 90 suspend/resume pairs")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("hosts", "runtime", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    options = parser.parse_args()
    folder = options.out.resolve()
    verify(options.hosts.resolve(), options.runtime.resolve(), folder, prepare(folder))
