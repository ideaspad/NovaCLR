"""TASK-032. StringBuilder length, repeated append and Clear on .NET 10.0.14.

Run with --hosts DIR --runtime FX --out NEW. Only NovaCLR receives the
private mutated copies. The unmodified oracle comes from a separate process.
"""

import argparse
from collections import Counter
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys


HERE = Path(__file__).resolve().parent
NAMES = ["Grow", "Trim", "Recover", "Repeat", "RepeatError", "Null", "Large"]
SET, GET, REPEAT, CLEAR = "060047E6", "060047E5", "060047EA", "060047E4"
DIRECT = {SET: ("0A000009", 57), GET: ("0A00000B", 244), REPEAT: ("0A00001A", 20), CLEAR: ("0A00001B", 5)}


def require(ok, cause):
    if not ok:
        raise ValueError(cause)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(folder, core):
    folder.mkdir(parents=True)
    dotnet = Path(shutil.which("dotnet")).resolve()
    compiler = dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    ref = dotnet.parent / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = folder / "Entry.cs"
    shutil.copyfile(HERE / "BuilderLength.cs.in", source)
    caller = folder / "Entry.dll"
    references = ["/r:" + str(ref / (name + ".dll")) for name in ("System.Runtime", "System.Console", "System.Collections")]
    subprocess.run([dotnet, compiler, "/nologo", "/noconfig", "/nostdlib+", "/optimize+", "/deterministic+",
                    "/langversion:14", "/parallel-", "/target:exe", "/out:" + str(caller), *references, source],
                   cwd=folder, check=True, timeout=180)
    (folder / "Entry.runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}',
        encoding="ascii")
    oracle = subprocess.run([dotnet, "exec", "--fx-version", "10.0.14", caller], cwd=folder,
                            check=True, capture_output=True, timeout=120)
    (folder / "oracle.tsv").write_bytes(oracle.stdout)
    (folder / "runtime.txt").write_bytes(oracle.stderr)
    require(digest(Path(oracle.stderr.decode("utf-8").strip())) == digest(core), "wrong reference CoreLib")
    rows = [line.split("\t") for line in oracle.stdout.decode("ascii").splitlines()]
    require([row[1] for row in rows] == NAMES and all(row[0] == "Entry" and len(row) == 7 for row in rows),
            "reference set changed")
    require(all(int(value) > 0 for i in (2, 4, 6) for value in rows[i][2:]), "reference invariant")
    return caller


def trace(caller, core, dispatch, managed):
    source, target = digest(caller), digest(core)
    calls = [line.split("\t") for line in dispatch.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 6 for row in calls), "dispatch shape")
    require(not any(row[2] == "10081" and row[3] in {"0000000D", "0000000E", "0000000F", "00000013"}
                    for row in calls), "unexpected native builder route")
    stack = []
    direct, edges, throws, exits = Counter(), Counter(), Counter(), Counter()
    with managed.open(encoding="utf-8") as stream:
        for line in stream:
            case, image, parent, il, operand, dest, token, name, event = line.rstrip("\n").split("\t")
            if not stack and token not in DIRECT:
                continue
            if not stack and image == target:
                continue  # A managed getter within a separate builder operation.
            key = (case, image, parent, il, operand, dest, token, name)
            require(dest == target, "wrong CoreLib")
            if event in ("return", "unwind"):
                require(stack and stack.pop() == key, "unbalanced builder exit")
                if not stack:
                    exits[token, event] += 1
                continue
            if stack:
                require(image == target and parent == stack[-1][6] and case == stack[-1][0], "broken caller")
            else:
                require(event == "enter" and image == source and operand == DIRECT[token][0] and
                        parent == f"06{NAMES.index(case.removeprefix('Entry::')) + 1:06X}", "wrong direct caller")
                direct[token] += 1
            if event == "enter":
                stack.append(key)
                edges[parent, il, token] += 1
            elif event == "throw":
                throws[token, il] += 1
            else:
                require(event == "service" and token not in DIRECT, "wrong service")
    require(not stack and direct == {token: count for token, (_, count) in DIRECT.items()}, "root counts")
    for token, (_, count) in DIRECT.items():
        failures = 5 if token in (SET, REPEAT) else 0
        require(exits[token, "return"] == count - failures and exits[token, "unwind"] == failures, token)
    require(throws == {(SET, "IL_0023"): 3, ("060047EB", "IL_001F"): 3, ("06000CA8", "IL_001D"): 4},
            "wrong exception origin")
    for edge, count in {
        (CLEAR, "IL_0002", SET): 5, (SET, "IL_0040", GET): 51, (SET, "IL_004E", REPEAT): 34,
        (SET, "IL_0057", "0600484E"): 17, (SET, "IL_0098", "06000606"): 12,
        (SET, "IL_00AB", "0600027E"): 12, ("0600027E", "IL_006E", "06001EAB"): 12,
        ("060047EB", "IL_0059", "06004851"): 18, ("06001E85", "IL_000E", "06001EBC"): 52,
    }.items():
        require(edges[edge] == count, f"wrong managed path {edge}")


def run(hosts, folder, tag, caller, facade, core, data, reject=False):
    dispatch, managed = [folder / f"{tag}.{name}.tsv" for name in ("dispatch", "managed")]
    outcomes = []
    for name in ("priority_plain", "bcl_audit_host"):
        extra = [dispatch, managed] if name == "bcl_audit_host" else []
        proc = subprocess.run([hosts / (name + ".exe"), "--load", facade, "--load", core, caller, data, *extra],
                              cwd=folder, capture_output=True, timeout=180)
        (folder / f"{tag}.{name}.log").write_bytes(proc.stdout + proc.stderr)
        outcomes.append((proc.returncode, proc.stdout, proc.stderr))
    require(outcomes[0] == outcomes[1], f"{tag} hosts disagree")
    status, stdout, stderr = outcomes[0]
    require(b"sentinel overwritten" not in stdout + stderr, tag)
    if reject:
        require(status == 1 and stderr.count(b"actual=-2147483648 status=5") == 5 and
                stderr.count(b"0x06000001 IL_001C") == 5 and not dispatch.stat().st_size and
                not managed.stat().st_size, f"{tag} expected preflight refusal")
    else:
        names = NAMES if tag == "linked" else ["Grow"]
        expected = [f"PASS Entry::{name} 5" for name in names]
        expected.append(f"NovaCLR priority methods={len(names)} rows={len(names)*5} exceptions=0")
        require(status == 0 and not stderr and stdout.decode("ascii").splitlines() == expected, tag)
        if tag == "linked":
            trace(caller, core, dispatch, managed)
        else:
            require(digest(core) in managed.read_text(encoding="utf-8"), "synthetic image not used")
    print(tag, "refused before entry" if reject else "matched", flush=True)


def main():
    parser = argparse.ArgumentParser()
    for item in ("hosts", "runtime", "out"):
        parser.add_argument("--" + item, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE.parents[2])
    options = parser.parse_args()
    sys.path.insert(0, str(options.source.resolve() / "tests/compat/bcl_audit"))
    from scalar_cases import framework

    facade, core = framework(options.runtime.resolve())
    hosts, folder = options.hosts.resolve(), options.out.resolve()
    caller = prepare(folder, core)
    oracle = folder / "oracle.tsv"
    run(hosts, folder, "linked", caller, facade, core, oracle)
    short = folder / "grow.tsv"
    short.write_bytes(oracle.read_bytes().splitlines()[0] + b"\n")
    original = core.read_bytes()
    for tag, before, after in (
        # Grow never truncates. Even a wrong overload in that branch must be caught before entry.
        ("copy", "287E02000602097D9E100004", "287F02000602097D9E100004"),
        ("store", "0206284A00002B04812B00001B2A", "0206284A00002B04810400001B2A"),
        ("capability", "289200002B3A2B02000028192E000639", "289200002B3A2B02000028192E00063A"),
        # Substitute ldc.i4.1 for ldc.i4.0 in set_Length's Append call. Grow detects nonzero padding.
        ("padding", "02160628EA470006262A", "02170628EA470006262A"),
    ):
        old, new = bytes.fromhex(before), bytes.fromhex(after)
        require(len(old) == len(new) and original.count(old) == 1, f"{tag} input drift")
        altered = folder / tag / core.name
        altered.parent.mkdir()
        altered.write_bytes(original.replace(old, new))
        data = short
        if tag == "padding":
            data = folder / "synthetic.tsv"
            data.write_text("Entry\tGrow\t-1\t-1\t-1\t-1\t-1\n", encoding="ascii")
        run(hosts, folder, tag, caller, facade, altered, data, reject=tag != "padding")


if __name__ == "__main__":
    main()
