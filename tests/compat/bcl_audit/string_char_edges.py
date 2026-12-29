"""Exercise the original .NET 10.0.14 single-char string predicates and their nested calls.

python -B tests/compat/bcl_audit/string_char_edges.py --hosts HOSTS --runtime FX --out NEW
Use --baseline only with a pre-migration pair of hosts. Exit 0 requires both hosts and the full trace.
"""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tools/compat" / folder) for folder in ("bcl_audit", "coverage")]
from external_cases import build
from migration import require
from scalar_cases import args, framework
from scale_meta import CORE_SHA, MVID


EXPECTED = {
    "Starts": [0, 1, 1, 0, 1],
    "Ends": [0, 1, 1, 0, 1],
    "Dynamic": [3] * 5,
    "Mixed": [1, 0, 2, 1, 2],
    "Null": [-3] * 5,
    "Nul": [0, 3, 2, 2, 1],
}
START = "06000999"
END = "06000983"
CHARS = "060009E1"
LENGTH = "060009E2"
KNOWN = "06008132"
UNSAFE = "06008364"
START_IL = "0328328100062C0D032C0A027B8303000403FE012A0228E20900062C0A027B8303000403FE012A162A"
END_IL = ("0328328100062C1F032C1C0228E2090006E00B027C830300040717D35928BF01002B4903FE012A"
          "0228E209000617590A060228E2090006340B020628E109000603FE012A162A")
CHARS_IL = "03027B8203000437052849240006027C8303000403E028BF01002B492A"
NAMES = {
    START: "System.String::StartsWith",
    END: "System.String::EndsWith",
    CHARS: "System.String::get_Chars",
    LENGTH: "System.String::get_Length",
    KNOWN: "System.Runtime.CompilerServices.RuntimeHelpers::IsKnownConstant",
    UNSAFE: "System.Runtime.CompilerServices.Unsafe::Add",
}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(out):
    source = Path(__file__).with_name("StringCharEdges.cs.in").read_text(encoding="utf-8")
    caller = build(out / "caller", "StringCharEdges", source,
                   "<OutputType>Exe</OutputType><LangVersion>14.0</LangVersion></PropertyGroup>")
    result = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller],
                            cwd=out, capture_output=True, check=True, timeout=90)
    (out / "oracle.tsv").write_bytes(result.stdout)
    (out / "metadata.txt").write_bytes(result.stderr)
    return caller


def verify_inputs(out, core):
    location, mvid, *rows = (out / "metadata.txt").read_text(encoding="utf-8").splitlines()
    require(digest(core) == digest(Path(location)) == CORE_SHA and mvid == MVID, "unexpected framework")
    expected = [
        f"{NAMES[START]} {START} 20010203 134 0 - {START_IL}",
        f"{NAMES[END]} {END} 20010203 134 0 07020819 {END_IL}",
        f"{NAMES[CHARS]} {CHARS} 20010308 2182 0 - {CHARS_IL}",
        f"{NAMES[LENGTH]} {LENGTH} 200008 2182 0 - 027B820300042A",
        f"{NAMES[KNOWN]} {KNOWN} 00010203 147 0 - 162A",
    ]
    require(rows[:5] == expected, "CoreLib method, signature, local or IL drift")
    owners = {}
    for row in rows[5:]:
        name, token, signature, flags, impl, locals_, il = row.split()
        require(name not in owners and signature == "00010808", "unexpected caller signature")
        owners[name] = (token, bytes.fromhex(il))
    require(list(owners) == ["Entry::" + name for name in EXPECTED], "caller methods changed")
    oracle = (out / "oracle.tsv").read_text(encoding="ascii").splitlines()
    require(oracle == ["Entry\t" + name + "\t" + "\t".join(map(str, row)) for name, row in EXPECTED.items()],
            "independent oracle mismatch")
    return owners


# Root offsets and MemberRefs are evidence for this caller only. The VM resolves
# its own metadata. In particular, null callvirt never enters either method body.
SITES = {
    "Starts": [(0x1D, START)],
    "Ends": [(0x1E, END)],
    "Dynamic": [(0x19, CHARS), (0x1E, START), (0x29, LENGTH), (0x30, CHARS), (0x35, END)],
    "Mixed": [(9, START), (0x14, END)],
    "Null": [],
    "Nul": [(0x28, START), (0x32, END)],
}
MEMBERS = {START: "0A00000E", END: "0A00000F", CHARS: "0A000011", LENGTH: "0A000012"}


def expected_events(caller, owners, mode):
    source = digest(caller)
    events = []
    roots = []
    for name, sites in SITES.items():
        entry = "Entry::" + name
        token, il = owners[entry]

        def visit(parent, offset, member, target, image=CORE_SHA):
            prefix = [entry, image, parent, f"IL_{offset:04X}", member, CORE_SHA, target, NAMES[target]]
            if target == UNSAFE:
                events.append(prefix + ["service"])
                return
            events.append(prefix + ["enter"])
            if target in (START, END):
                visit(target, 1, KNOWN, KNOWN)
                if target == START:
                    visit(target, 0x16, LENGTH, LENGTH)
                else:
                    visit(target, 0x28, LENGTH, LENGTH)
                    visit(target, 0x32, LENGTH, LENGTH)
                    if index or name not in ("Ends", "Nul"):
                        visit(target, 0x3B, CHARS, CHARS)
            elif target == CHARS:
                visit(target, 0x16, "2B0001BF", UNSAFE)
            events.append(prefix + ["return"])

        for index in range(5):
            for offset, target in sites:
                member = MEMBERS[target]
                require(il[offset:offset + 5] == b"\x6f" + int(member, 16).to_bytes(4, "little"),
                        f"wrong callvirt at {entry} IL_{offset:04X}")
                if mode == "standalone" or (mode == "baseline" and target in (START, END)):
                    continue
                visit(token, offset, member, target, source)
                roots.append([NAMES[target], f"IL_{offset:04X}", "20000", target, entry, token])
    return events, roots


def check_events(paths, caller, owners, mode):
    dispatch, events = [[line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
                        for path in paths]
    expected, roots = expected_events(caller, owners, mode)
    require(events == expected, f"{mode} unexpected call, nested edge, service, exit or frame identity")
    require([row for row in dispatch if row[2] == "20000"] == roots, f"{mode} managed dispatch")
    counts = Counter({"6F": 60, "28": 20, "10011": 5})
    counts["20000"] = len(roots)
    if mode != "linked":
        counts.update({"10040": 20, "10041": 20})
    if mode == "standalone":
        counts.update({"1000D": 5, "1000E": 10})
    require(Counter(row[2] for row in dispatch) == counts, f"{mode} native dispatch drift")


def invoke(hosts, out, caller, images, label, oracle):
    paths = [out / f"{label}.{kind}.tsv" for kind in ("dispatch", "managed")]
    results = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = paths if name == "bcl_audit_host" else []
        run = subprocess.run([hosts / (name + ".exe"), *args(images), caller, oracle, *extra],
                             cwd=out, capture_output=True, timeout=120)
        (out / f"{label}.{name}.log").write_bytes(run.stdout + run.stderr)
        results.append((run.returncode, run.stdout, run.stderr))
    require(results[0] == results[1], label + " differs across hosts")
    return (*results[0], paths)


def compare(hosts, out, caller, owners, images, label, mode):
    rc, stdout, stderr, paths = invoke(hosts, out, caller, images, label, out / "oracle.tsv")
    require(rc == 0 and not stderr and stdout.decode("ascii").splitlines() ==
            [f"PASS Entry::{name} 5" for name in EXPECTED] + ["NovaCLR priority methods=6 rows=30 exceptions=0"],
            label + " differential failed")
    check_events(paths, caller, owners, mode)
    print(label, "30 rows and full traces verified on both hosts", flush=True)


def reject(hosts, out, caller, images, label, entry, status, site):
    oracle = out / f"{label}.oracle.tsv"
    requested = [row for row in (out / "oracle.tsv").read_text(encoding="ascii").splitlines()
                 if row.startswith(f"Entry\t{entry}\t")]
    require(len(requested) == 1, "missing negative input")
    oracle.write_text(requested[0] + "\n", encoding="ascii")
    rc, stdout, stderr, paths = invoke(hosts, out, caller, images, label, oracle)
    require(rc == 1 and stderr.count(f"Entry::{entry} input=".encode()) == 5 and
            stderr.count(f"actual=-2147483648 status={status}".encode()) == 5 and
            stderr.count(site.encode()) == 5 and b"PASS " not in stdout,
            label + " wrong failure, diagnostic site or changed output sentinel")
    require(all(path.stat().st_size == 0 for path in paths), label + " executed before rejection")
    print(label, "five pre-execution refusals per host", flush=True)


def patch(out, name, source, pattern, offset, value):
    data = source.read_bytes()
    original = bytes.fromhex(pattern)
    require(data.count(original) == 1 and original[offset] != value, name + " mutation drift")
    copy = bytearray(original)
    copy[offset] = value
    target = out / name / source.name
    target.parent.mkdir()
    target.write_bytes(data.replace(original, copy))
    return target


def check_direct_null(hosts, out, caller, owners, facade, core):
    # Both methods are nonvirtual. Re-encode the two calls in our own Null
    # wrapper as call to distinguish a callee fault from callvirt's null check.
    entry = "Entry::Null"
    token, original = owners[entry]
    code = bytearray(original)
    for pc, target in [(9, END), (0x13, START)]:
        require(code[pc:pc + 5] == b"\x6f" + int(MEMBERS[target], 16).to_bytes(4, "little"),
                "unexpected null wrapper")
        code[pc] = 0x28
    data = caller.read_bytes()
    require(data.count(original) == 1, "ambiguous null wrapper")
    direct = out / "direct" / caller.name
    direct.parent.mkdir()
    direct.write_bytes(data.replace(original, code))
    reference = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", "--runtimeconfig",
                                caller.with_suffix(".runtimeconfig.json"), direct],
                               cwd=out, capture_output=True, check=True, timeout=90)
    (out / "direct.metadata.txt").write_bytes(reference.stderr)
    require(reference.stdout == (out / "oracle.tsv").read_bytes(), "unexpected direct-call behavior")
    oracle = out / "direct.oracle.tsv"
    oracle.write_bytes(b"".join(line for line in reference.stdout.splitlines(True) if line.startswith(b"Entry\tNull\t")))
    rc, stdout, stderr, paths = invoke(hosts, out, direct, [facade, core], "direct", oracle)
    require(rc == 0 and not stderr and stdout.decode("ascii").splitlines() ==
            ["PASS Entry::Null 5", "NovaCLR priority methods=1 rows=5 exceptions=0"], "direct null comparison")
    expected = []
    dispatch = []
    source = digest(direct)
    for target in (END, START, END, END, START):
        pc = "IL_0013" if target == START else "IL_0009"
        field_site = "IL_0016" if target == START else "IL_0028"
        first = [entry, source, token, pc, MEMBERS[target], CORE_SHA, target, NAMES[target]]
        known = [entry, CORE_SHA, target, "IL_0001", KNOWN, CORE_SHA, KNOWN, NAMES[KNOWN]]
        length = [entry, CORE_SHA, target, field_site, LENGTH, CORE_SHA, LENGTH, NAMES[LENGTH]]
        fault = [entry, CORE_SHA, LENGTH, "IL_0001", "00000000", CORE_SHA, LENGTH, NAMES[LENGTH]]
        expected.extend([first + ["enter"], known + ["enter"], known + ["return"], length + ["enter"],
                         fault + ["throw"], length + ["unwind"], first + ["unwind"]])
        dispatch.extend([[entry, pc, "28", MEMBERS[target], entry, token],
                         [NAMES[target], pc, "20001", target, entry, token]])
    for path, rows in zip(paths, (dispatch, expected)):
        require(path.read_text(encoding="utf-8").splitlines() == ["\t".join(row) for row in rows],
                "direct null fault location or unwind drift")
    print("direct null verified on both hosts, five get_Length throws with nested unwinds", flush=True)


def validate(hosts, out, caller, facade, core, baseline):
    owners = verify_inputs(out, core)
    if baseline:
        compare(hosts, out, caller, owners, [facade, core], "baseline", "baseline")
        return
    compare(hosts, out, caller, owners, [facade, core], "linked", "linked")
    compare(hosts, out, caller, owners, [core, facade], "reverse", "linked")
    check_direct_null(hosts, out, caller, owners, facade, core)
    # Preserve the established standalone contract when the referenced facade
    # has not been supplied. With the facade present an unresolved target fails.
    compare(hosts, out, caller, owners, [], "absent", "standalone")
    compare(hosts, out, caller, owners, [core], "no-facade", "standalone")
    start_site = "0x06000002 IL_001D"
    end_site = "0x06000003 IL_001E"
    reject(hosts, out, caller, [facade], "missing-core", "Starts", 5, start_site)
    reject(hosts, out, caller, [facade, core, core], "duplicate-core", "Starts", 5, start_site)
    misbound = patch(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    reject(hosts, out, misbound, [facade, core], "wrong-key", "Starts", 5, start_site)
    for label, entry, body, position, replacement, status, site in (
        # Same owner and name, but a String parameter or an open generic
        # MethodDef cannot replace the direct Char call.
        ("known-string", "Starts", START_IL, 2, 0x31, 3, "0x06000999 IL_0001"),
        ("known-open", "Ends", END_IL, 2, 0x33, 5, end_site),
        ("field-start", "Starts", START_IL, 31, 0x82, 5, start_site),
        ("field-end", "Ends", END_IL, 21, 0x82, 5, end_site),
        ("signed-end", "Ends", END_IL, 34, 0x48, 5, end_site),
        ("write-end", "Ends", END_IL, 34, 0x53, 5, end_site),
        ("width-end", "Ends", END_IL, 34, 0x4B, 3, "0x06000983 IL_0022"),
        ("width-offset", "Ends", END_IL, 27, 0x6A, 3, "0x06000983 IL_001D"),
        ("nested-index", "Ends", CHARS_IL, 16, 0x82, 5, end_site),
        ("nested-length", "Starts", "027B820300042A", 2, 0x83, 5, start_site),
    ):
        altered = patch(out, label, core, body, position, replacement)
        reject(hosts, out, caller, [facade, altered], label, entry, status, site)
    for label, entry, position, replacement, site in (
        ("wrong-arg", "Starts", 4, 7, start_site),
        ("wrong-return", "Ends", 3, 8, end_site),
    ):
        altered = patch(out, label, caller, "0420010203", position, replacement)
        reject(hosts, out, altered, [facade, core], label, entry, 5, site)
    compare(hosts, out, caller, owners, [facade, core], "restored", "linked")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    opts = parser.parse_args()
    out = opts.out.resolve()
    out.mkdir(parents=True)
    facade, core = framework(opts.runtime.resolve())
    caller = prepare(out)
    validate(opts.hosts.resolve(), out, caller, facade, core, opts.baseline)


if __name__ == "__main__":
    main()
