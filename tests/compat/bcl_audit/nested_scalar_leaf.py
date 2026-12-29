"""Check nested scalar calls and registered .NET 10.0.14 integer implementations."""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

from sum_il import IMAGES, PATCH, SDK, check_files


APP = "NestedScalarLeaf"
CORE = "System.Private.CoreLib"
BITS = "System.Numerics.BitOperations::"
DIRECT = {
    "Intrinsic": ("06002CED", BITS + "IsPow2", "00010209"),
    "Left": ("06002D06", BITS + "RotateLeft", "0002090908"),
    "Right": ("06002D09", BITS + "RotateRight", "0002090908"),
    "SignedLeft": ("06001684", "System.Int32::RotateLeft", "0002080808"),
    "SignedRight": ("06001685", "System.Int32::RotateRight", "0002080808"),
    "Control": ("06002CFD", BITS + "PopCount", "00010809"),
}
CASES = ("Pair", "Both", "TwinOnly", "Signed", "Unsigned", "Twice", "Old", "Intrinsic",
         "Left", "Right", "SignedLeft", "SignedRight", "Chain", "Choose", "Control")
# Exact MethodDefs distinguish both overloads in each of the two owner assemblies.
EXPECTED = {
    "Pair": ("0600486F", "0600486E", "0600486F"),
    "Both": ("06000001", "0600486F", "0600486E", "06000002"),
    "TwinOnly": ("06000001", "06000002"),
    "Signed": ("06001841", "06001841", "06001843"),
    "Unsigned": ("060029CF", "060029CD"),
    "Old": ("06001D95",),
    "Chain": ("06002D06", "06002D09", "06002CED"),
}


def generate(data, dotnet):
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    source = APP + ".cs"
    shutil.copyfile(Path(__file__).with_name(source), data / source)
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    (data / (APP + ".runtimeconfig.json")).write_text(json.dumps(cfg), encoding="ascii")
    for name, opts in [("Twin", ["-target:library", "-define:TWIN"]),
                       ("Bridge", ["-target:library", "-define:BRIDGE", "-r:twin=Twin.dll"]),
                       (APP, ["-r:Bridge.dll"])]:
        subprocess.run([dotnet, compiler, "-nologo", "-nostdlib+", "-langversion:14", "-noconfig", "-optimize+",
                        "-warnaserror+", "-deterministic+", "-out:" + name + ".dll", *opts,
                        *["-r:" + str(p) for p in sorted(refs.glob("*.dll"))], source],
                       cwd=data, timeout=120, check=True)
    for name, options in [("oracle.tsv", []), ("sites.tsv", ["sites"])]:
        with (data / name).open("xb") as stream:
            subprocess.run([dotnet, APP + ".dll", *options], cwd=data, stdout=stream, check=True, timeout=60)


def rows(path):
    return [line.split("\t") for line in path.read_text(encoding="utf8").splitlines()]


def verify(data, out):
    digests = {n: hashlib.sha256((data / (n + ".dll")).read_bytes()).hexdigest() for n in (APP, "Bridge", "Twin")}
    digests[CORE] = IMAGES[CORE + ".dll"]
    sites = defaultdict(list)
    for source, name, caller, il, token, module, target, method, signature in rows(data / "sites.tsv"):
        if name in DIRECT or name == "Choose" or (source, name) == ("Bridge", "Chain"):
            if module != CORE or (target, method, signature) not in DIRECT.values():
                raise ValueError(f"wrong integer target {name} {target} {method} {signature}")
        sites[source, name].append((digests[source], caller, il, token, digests[module], target, method))
    for name, methods in EXPECTED.items():
        actual = [(row[4], row[5]) for row in sites["Bridge", name]]
        expected = [(digests["Twin" if token in ("06000001", "06000002") else CORE], token) for token in methods]
        if actual != expected:
            raise ValueError(f"wrong nested definitions for {name}")
    for name, (target, method, _) in DIRECT.items():
        if [site[4:] for site in sites[APP, name]] != [(digests[CORE], target, method)]:
            raise ValueError(f"wrong direct call for {name}")
    # The compiler places the false branch first. Use the independent predicate
    # result for each input to verify that only the chosen edge executed.
    if [site[5] for site in sites[APP, "Choose"]] != [DIRECT[n][0] for n in ("Intrinsic", "Right", "Left")]:
        raise ValueError("unexpected branch sites")
    predicate = rows(data / "oracle.tsv")[CASES.index("Intrinsic")][2:]
    if predicate != ["0", "1", "0", "1", "0"]:
        raise ValueError("unexpected UInt32 predicate reference")
    dispatch, managed = [], []
    for name in CASES:
        if name == "Control":
            continue
        roots = sites[APP, name]
        if len(roots) != {"Twice": 2, "Choose": 3}.get(name, 1):
            raise ValueError(f"unexpected call count for {name}")
        entry = APP + "::" + name
        for decision in predicate:
            active = (roots[0], roots[1 + int(decision)]) if name == "Choose" else roots
            for root in active:
                _, caller, il, operand, image, target, method = root
                children = ()
                if name not in DIRECT and name != "Choose":
                    bridge = "Pair" if name == "Twice" else name
                    if image != digests["Bridge"] or method != "Bridge::" + bridge:
                        raise ValueError(f"wrong first-hop target {root}")
                    children = sites["Bridge", bridge]
                elif name in ("SignedLeft", "SignedRight"):
                    child, callee, _ = DIRECT[name.removeprefix("Signed")]
                    children = [(image, target, "IL_0002", child, image, child, callee)]
                dispatch.append([entry, il, "28", operand, entry, caller])
                dispatch.append([method, il, "20000", target, entry, caller])
                managed.append([entry, *root, "enter"])
                for child in children:
                    if child[1] != target:
                        raise ValueError(f"wrong caller {child}")
                    managed.extend([[entry, *child, state] for state in ("enter", "return")])
                managed.append([entry, *root, "return"])
    for table, expected in [("dispatch", dispatch), ("managed", managed)]:
        actual = rows(out / (table + ".tsv"))
        if actual != expected:
            index = next((i for i, (a, b) in enumerate(zip(actual, expected)) if a != b),
                         min(len(actual), len(expected)))
            raise ValueError(f"{table} mismatch at {index} {actual[index:index + 1]} {expected[index:index + 1]}")
    print(f"PASS {len(dispatch)//2} linked roots, {(len(managed)-len(dispatch))//2} nested calls, 5 IR controls")


def invoke(host, data, out, deps, label, oracle, audit, *, reject=False, caller=None):
    traces = [out / (label + suffix) for suffix in ("dispatch.tsv", "managed.tsv")] if audit else []
    proc = subprocess.run([host, *[part for dep in deps for part in ("--load", dep)],
                           caller or data / (APP + ".dll"), oracle, *traces], capture_output=True, timeout=90)
    text = proc.stdout + proc.stderr
    (out / (label + ("audit.log" if audit else "plain.log"))).write_bytes(text)
    methods = [row[1] for row in rows(oracle)]
    if reject:
        if proc.returncode != 1 or text.count(b"status=5") != 5 * len(methods):
            raise ValueError(f"expected binding rejection for {label} {text[-350:]}")
        for name in methods:
            if text.count(f"{APP}::{name} input=".encode()) != 5:
                raise ValueError(f"missing rejected inputs for {label}{name}")
    else:
        summary = f"methods={len(methods)} rows={5 * len(methods)} exceptions=0".encode()
        if proc.returncode or summary not in text:
            raise ValueError(f"positive differential failed {label} {text[-350:]}")
    if label and any(p.stat().st_size for p in traces):
        raise ValueError(f"unexpected execution trace for {label}")


def subset(out, table, label, names):
    selected = [row for row in table if row[1] in names]
    if not selected or len(selected) != len(names):
        raise ValueError(f"incomplete input subset {label}")
    path = out / (label + ".tsv")
    path.write_text("".join("\t".join(row) + "\n" for row in selected), encoding="ascii")
    return path


def mutate(out, source, label, before, after):
    original = source.read_bytes()
    old, new = bytes.fromhex(before), bytes.fromhex(after)
    if len(old) != len(new) or original.count(old) != 1:
        raise ValueError(f"ambiguous fixture mutation {label}")
    path = out / (label + ".dll")
    path.write_bytes(original.replace(old, new))
    return path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--audit", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--replay", type=Path)
    args = parser.parse_args()
    dotnet = Path(shutil.which("dotnet")).resolve(strict=True)
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / PATCH
    facade, core = runtime / "System.Runtime.dll", runtime / (CORE + ".dll")
    check_files(runtime, {core.name: IMAGES[core.name],
                          facade.name: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"})
    out = args.out.resolve()
    out.mkdir(parents=True)
    data = args.replay.resolve() if args.replay else out
    if not args.replay:
        generate(data, dotnet)
    if (data / (APP + ".cs")).read_bytes() != Path(__file__).with_name(APP + ".cs").read_bytes():
        raise ValueError("stale input")
    oracle = data / "oracle.tsv"
    table = rows(oracle)
    if any(len(row) != 7 for row in table) or [r[:2] for r in table] != [[APP, n] for n in CASES]:
        raise ValueError("incomplete reference")
    bridge, twin = data / "Bridge.dll", data / "Twin.dll"
    # Change this fixture's Byte parameter to SByte. Same I4 carrier, no such overload.
    bad = mutate(out, bridge, "wrong-signature", "0400010205", "0400010204")
    app = data / (APP + ".dll")
    bad_count = mutate(out, app, "unsigned-count", "050002090908", "050002090909")
    bad_result = mutate(out, app, "wrong-result", "0400010209", "0400010809")
    bad_key = mutate(out, app, "wrong-token", "08b03f5f7f11d50a3a", "08b13f5f7f11d50a3a")
    old = subset(out, table, "unregistered", set(DIRECT) | {"Choose"})
    linked = subset(out, table, "registered", (set(DIRECT) - {"Control"}) | {"Choose"})
    rotates = subset(out, table, "rotations", {"Left", "Right", "Choose"})
    powers = subset(out, table, "predicate", {"Intrinsic", "Choose"})
    for audit, host in [(False, args.plain.resolve()), (True, args.audit.resolve())]:
        invoke(host, data, out, [facade, core, twin, bridge], "", oracle, audit)
        # Without System.Runtime registration these exact signatures retain
        # their IR bindings. Once supplied, a broken forwarder must fail closed.
        invoke(host, data, out, [], "bare-", old, audit)
        invoke(host, data, out, [core], "core-only-", old, audit)
        invoke(host, data, out, [facade], "facade-only-", linked, audit, reject=True)
        for route, deps in (("bare", []), ("linked", [facade, core])):
            invoke(host, data, out, deps, route + "-count-", rotates, audit, reject=True, caller=bad_count)
            invoke(host, data, out, deps, route + "-result-", powers, audit, reject=True, caller=bad_result)
            invoke(host, data, out, deps, route + "-key-", linked, audit, reject=True, caller=bad_key)
        for label, method, dep in [
            ("nonleaf", "NonLeaf", [facade, core, twin, bridge]),
            ("signature", "Pair", [facade, core, twin, bad]),
            ("missing-core", "Pair", [facade, twin, bridge]),
            ("missing-facade", "Pair", [core, twin, bridge]),
        ]:
            invalid = out / (label + ".tsv")
            invalid.write_text(f"{APP}\t{method}\t0\t0\t0\t0\t0\n", encoding="ascii")
            invoke(host, data, out, dep, label + "-", invalid, audit, reject=True)
    verify(data, out)
    print("PASS two hosts, 75 registered and 70 unregistered rows, 160 binding rejections per host")


if __name__ == "__main__":
    main()
