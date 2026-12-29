"""TASK-032/041. Targeted differential for the closed CoreLib Append(String) graph.

Use --hosts DIR --runtime FX --out NEW. Optional --baseline-hosts DIR checks
the pre-migration missing parameter. Only NovaCLR receives the mutated DLLs.
"""

import argparse
from collections import Counter
from pathlib import Path
import shutil
import subprocess
import sys

from builder_append import digest, require, table


HERE = Path(__file__).resolve().parent
NAMES = ["Empty", "Local", "Across", "Full", "Large"]
SITES = [("Empty", "001F"), ("Local", "0024"), ("Across", "000D"), ("Across", "002B"),
         ("Across", "0033"), ("Full", "000E"), ("Full", "001A"), ("Full", "0060"), ("Large", "001E")]
ROOT = "060047ED"
MEMBER = "0A000008"
APPEND = "System.Text.StringBuilder::Append"


def prepare(out, core):
    out.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    csc = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = out / "StringAppend.cs"
    shutil.copyfile(HERE / "BuilderAppendString.cs.in", source)
    caller = source.with_suffix(".dll")
    references = ["/r:" + str(refs / (name + ".dll")) for name in ("System.Runtime", "System.Console", "System.Collections")]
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
    require([r[1] for r in rows] == NAMES and all(r[0] == "Entry" and len(r) == 7 for r in rows), "case drift")
    require(rows[3][2:] == ["329", "371", "371", "371", "371"], "reference capacity recovery")
    return caller


def check_trace(dispatch, managed, caller, core):
    source, target = digest(caller), digest(core)
    calls, frames = table(dispatch), table(managed)
    require(all(len(row) == 6 for row in calls) and all(len(row) == 9 for row in frames), "trace shape")
    sites = {("Entry::" + name, "IL_" + offset) for name, offset in SITES}
    require(not any(row[2].startswith("1") and tuple(row[:2]) in sites for row in calls), "native Append(String)")
    expected, exits = Counter(), Counter()
    for name, offset in SITES:
        case, il = "Entry::" + name, "IL_" + offset
        method = f"06{NAMES.index(name) + 1:06X}"
        failed = name == "Full" and offset == "001A"
        call = (case, source, method, il, MEMBER, target, ROOT, APPEND)
        expected[call + ("enter",)] = 5
        expected[call + ("unwind" if failed else "return",)] = 5
        exits[(APPEND, il, "20001" if failed else "20000", ROOT, case, method)] = 5
    require(Counter(tuple(r) for r in frames if r[6] == ROOT) == expected, "wrong caller or implementation")
    require(Counter(tuple(r) for r in calls if r[0] == APPEND and r[3] == ROOT) == exits, "append exits")
    stack, hits = [], Counter()
    for row in frames:
        case, image, parent, il, operand, dest, token, name, event = row
        if not stack and token != ROOT:
            continue
        require(dest == target, "foreign append callee")
        if stack and event not in ("return", "unwind"):
            require(image == target and parent == stack[-1][6] and case == stack[-1][0], "foreign nested caller")
        hits[(token, event)] += 1
        if event == "enter":
            stack.append(row[:-1])
        elif event in ("return", "unwind"):
            require(stack and stack.pop() == row[:-1], "mismatched exit")
        elif event == "throw":
            require((token, il, operand) == ("06004849", "IL_0025", "00000000"), "wrong throw origin")
        else:
            require(event == "service", "unknown helper event")
    require(not stack and hits[("06004849", "throw")] == 5, "unclosed append frame")
    for token, count in {
        ROOT: 45, "060009BF": 44, "060009E2": 44, "06004848": 44, "06004849": 25,
        "06004851": 20, "06004852": 20, "06000606": 20, "06000615": 5,
        "06001CD8": 30, "0600194A": 10, "06001E78": 10, "06001E74": 20,
        "06001CE5": 30, "0600036B": 32, "06001EAB": 32, "06000369": 5,
        "06000880": 30, "0600814C": 30, "0600215B": 5,
    }.items():
        failures = 5 if token in (ROOT, "06004848", "06004849") else 0
        require(hits[token, "enter"] == count and hits[token, "return"] == count - failures and
                hits[token, "unwind"] == failures, f"helper drift {token}")
    for token in ("0600035F", "060005CB", "06000CA0", "06001F56"):
        require(hits[token, "service"] == 5 and not hits[token, "enter"], f"service drift {token}")


def compare(hosts, out, caller, facade, core, label, refusal=False):
    oracle = out / "oracle.tsv"
    if refusal:
        # Empty requires no copy. An invalid unused branch must still fail at bind time.
        first = table(oracle)[0]
        oracle = out / "empty.tsv"
        oracle.write_text("\t".join(first) + "\n", encoding="ascii")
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
    if refusal:
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                not dispatch.stat().st_size and not managed.stat().st_size, f"{label} expected preflight refusal")
    elif label == "baseline":
        require(status == 1 and stderr.count(b"Entry::Full input=") == 5 and
                stderr.count(b"actual=-1 status=0") == 5 and not any(r[6] == ROOT for r in table(managed)),
                "baseline failure drift")
    else:
        require(not status and not stderr and b"methods=5 rows=25 exceptions=0" in stdout, "append differential")
        check_trace(dispatch, managed, caller, core)
    print(f"{label} {'5 refused' if refusal else '5 known mismatches' if status else '25 matched'} per host", flush=True)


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
    copy_site = bytes.fromhex("027B9E100004027BA0100004284D02002B280302000A02027B9E1000048E697DA0100004")
    for label, before, after in (
        ("span-member", copy_site, copy_site.replace(bytes.fromhex("280302000A"), bytes.fromhex("286307000A"))),
        ("move-import", b"Buffer_MemMove\0", b"Buffer_MemMovX\0"),
    ):
        require(original.count(before) == 1 and len(before) == len(after), f"{label} mutation drift")
        altered = out / label / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(before, after))
        compare(hosts, out, caller, facade, altered, label, refusal=True)


if __name__ == "__main__":
    main()
