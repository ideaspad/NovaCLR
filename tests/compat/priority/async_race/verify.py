"""Small development differential for array races held across later awaits."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncRace.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUTES = [("Open", "R", "L", "Tail"), ("Hold", "L", "R", "Tail"),
          ("WaitForPair", "R", "L", "Tail"), ("WaitForPair", "Cancel", "R", "Tail"),
          ("WaitForPair", "Tail", "L", "R"), ("WaitForPair", "FaultR", "L", "Tail"),
          ("Combine", "FaultL", "FaultR", "Tail"), ("Combine", "FaultR", "FaultL", "Tail"),
          ("Combine", "Cancel", "R", "Tail"), ("Combine", "R", "L", "Tail"),
          ("Open", "L", "R", "Tail"), ("Combine", "Spare", "L", "Tail")]
MOVES = {"Open": "Direct", "Hold": "Delayed", "WaitForPair": "Barrier", "Combine": "Nested"}


def require(value, message):
    if not value:
        raise ValueError(message)


def run(folder, tag, args, status=0, tier=None):
    env = {k: v for k, v in os.environ.items() if k.upper() not in
           ("PLATFORM", "LIB", "COMPLUS_TIEREDCOMPILATION", "DOTNET_TIEREDCOMPILATION")}
    if tier is not None:
        env["DOTNET_TieredCompilation"] = str(tier)
    p = subprocess.run(args, cwd=folder, capture_output=True, env=env, timeout=180)
    (folder / (tag + ".out")).write_bytes(p.stdout)
    (folder / (tag + ".err")).write_bytes(p.stderr)
    require(p.returncode == status, f"Unexpected status in {folder} for {tag}: {p.returncode}")
    return p.stdout.decode().splitlines(), p.stderr.decode().splitlines()


def table(path):
    return [row.split("\t") for row in path.read_text(encoding="utf-8-sig").splitlines()]


def reference(folder, image):
    if image is None:
        require(run(folder, "sdk", ["dotnet", "--version"]) == (["10.0.403"], []), "SDK mismatch")
        run(folder, "build", ["dotnet", "build", HERE / "AsyncRace.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncRace/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "reference.tsv"), table(folder / "methods.tsv"), table(folder / "fields.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, implementations, methods, fields = prior
    require([r[3] for r in implementations] == ["WhenAny", "WhenAny", "WhenAll"] and
            all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                for r in implementations), "Missing .NET implementation evidence")
    items = [row.split("\t") for row in results[1:]]
    spills = {name: sig for name, _, field, sig in fields if ">5__" in field}
    require(set(spills) == {"Nested", "Barrier", "Delayed"} and spills["Nested"].startswith("0612")
            and spills["Barrier"] == spills["Delayed"][:-2] + spills["Delayed"][2:]
            and spills["Delayed"].startswith("061512") and spills["Delayed"].endswith("0108"),
            "Expected private Task, Task<Task<int>> and Task<int> spills")
    order = ["Guard"] + [m for start, a, b, c in ROUTES for m in (start, a, b, "Poll", c, "Read")]
    order += ["R", "Read", "Capacity"]
    require([r[1] for r in items] == order
            and all(r[0] == "Race" and len(r) == 7 for r in items), "Incorrect case order")
    return items, {name: (token, bytes.fromhex(body)) for name, token, body in methods}


def check_trace(records, methods, routes):
    tokens = {methods[name][0]: name for name in MOVES.values()}
    actual = []
    for owner, offset, op, operand, entry, token in records:
        if token not in tokens:
            continue
        name = tokens[token]
        il = int(offset[3:], 16)
        opcode = int(op, 16)
        raw = opcode.to_bytes(1 if opcode < 256 else 2, "big") + int(operand, 16).to_bytes(4, "little")
        require(owner.startswith("Race+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            actual.append((entry, name))
    wanted = []
    for start, a, b, c in routes:
        resumes = {"Open": [a], "Hold": [a, c], "WaitForPair": [b if a == "Tail" else c],
                   "Combine": [a if a == "Spare" else b, c]}[start]
        wanted += [("Race::" + entry, MOVES[start]) for entry in [start, *resumes]]
    require(actual == wanted, f"Unmatched first, last or duplicate resume {actual}")


def verify(folder, args):
    cases, methods = reference(folder, args.image.resolve() if args.image else None)
    rejects = {"Block": (5, "IL_000D", "pending task cannot block the current invocation"),
               "Capacity": (7, "IL_0005", "task array limit")}
    # Do not block the reference process. The retained aggregate has three
    # entries, so allocating 2^20 - 2 additional task slots must fail too.
    probe = lambda name: ["Race", name, *(["0"] * 5)]
    index = ROUTES.index(("Combine", "FaultL", "FaultR", "Tail"))
    group = cases[1 + 6 * index:1 + 6 * (index + 1)]
    bad = group[:4] + [probe(name) for name in rejects] + group[4:]
    hosts = [("trace", args.native)]
    if args.plain:
        hosts.append(("plain", args.plain))
    for prefix, rows, errors in (("main", cases, {}), ("pending", bad, rejects)):
        path = folder / (prefix + ".tsv")
        path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
        expected = [f"PASS Race::{r[1]} 5" for r in rows if r[1] not in errors]
        expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
        diagnostics = []
        for name, (status, offset, reason) in errors.items():
            for x in INPUTS:
                diagnostics += [f"Race::{name} input={x} expected=0 actual=-2147483648 status={status}",
                                f"  invoke: 0x{methods[name][0]} {offset}: {reason} [{DLL}!Race.{name}]"]
        for mode, host in hosts:
            tag = prefix + "-" + mode
            trace = folder / (tag + ".tsv")
            out, err = run(folder, tag, [host.resolve(), DLL, path.name, trace.name], 1 if errors else 0)
            require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
            if mode == "trace":
                check_trace(table(trace), methods, [ROUTES[index]] if errors else ROUTES)
            else:
                require(not trace.read_bytes(), "Unexpected plain trace")
            print(tag, out[-1], "rejected", len(errors) * 5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native", required=True, type=Path)
    parser.add_argument("--plain", type=Path)
    parser.add_argument("--image", type=Path, help="Existing Release DLL with its runtimeconfig")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True)
        verify(args.output.resolve(), args)
    else:
        with tempfile.TemporaryDirectory() as temp:
            verify(Path(temp), args)
