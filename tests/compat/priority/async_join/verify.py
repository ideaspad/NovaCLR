"""Small development differential for ordinary cross-entry Task combinators."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
DLL = "AsyncJoin.dll"
RUNTIME = "10.0.14"
INPUTS = [0, 1, -1, -2147483648, 2147483647]
ROUTES = [("Start", "L", "R"), ("Start", "R", "L"), ("Start", "Cancel", "R"),
          ("Start", "Cancel", "FaultR"), ("Start", "FaultL", "FaultR"),
          ("StartVoid", "FaultR", "FaultL"), ("StartAny", "R", "L"), ("Start", "L", "R")]
MOVES = {"Start": "All", "StartVoid": "Both", "StartAny": "First"}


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
        run(folder, "build", ["dotnet", "build", HERE / "AsyncJoin.csproj", "-c", "Release",
                              "--nologo", "-m:1", "-p:NuGetAudit=false", "--artifacts-path", folder / "artifacts"])
        image = folder / "artifacts/bin/AsyncJoin/release" / DLL
    shutil.copyfile(image, folder / DLL)
    prior = None
    for tier in (0, 1):
        out, err = run(folder, "ref" + str(tier), ["dotnet", "--fx-version", RUNTIME, image], tier=tier)
        require(not err and out[0] == RUNTIME, "Reference runtime mismatch")
        current = out, table(folder / "reference.tsv"), table(folder / "methods.tsv")
        require(prior is None or prior == current, "Unstable reference")
        prior = current
    results, implementations, methods = prior
    require([r[3] for r in implementations] == ["WhenAll", "WhenAll", "WhenAny"] and
            all(r[0] == "System.Private.CoreLib.dll" and int(r[4]) > 0 and len(r[5]) == 64
                for r in implementations), "Missing .NET implementation evidence")
    items = [row.split("\t") for row in results[1:]]
    require([r[1] for r in items] == [m for start, a, b in ROUTES for m in (start, a, "Poll", b, "Read")]
            and all(r[0] == "Join" and len(r) == 7 for r in items), "Incorrect case order")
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
        require(owner.startswith("Join+<" + name + ">") and owner.endswith("::MoveNext") and
                methods[name][1][il:].startswith(raw), f"Invalid IL {owner} {offset}")
        if il == 1 and opcode == 0x7b:
            actual.append((entry, name))
    wanted = []
    for start, a, b in routes:
        wanted += [("Join::" + start, MOVES[start]), ("Join::" + (a if start == "StartAny" else b), MOVES[start])]
    require(actual == wanted, f"Unmatched first, last or duplicate resume {actual}")


def verify(folder, args):
    cases, methods = reference(folder, args.image.resolve() if args.image else None)
    rejects = {"Orphan": ("IL_0000", "pending async operation cannot leave invocation"),
               "Block": ("IL_000D", "pending task cannot block the current invocation")}
    # Both probes run only in NovaCLR. A rejected orphan branch and a pending
    # read must leave the original live join available to the next call.
    probe = lambda name: ["Join", name, *(["0"] * 5)]
    bad = [cases[0], probe("Orphan"), cases[1], cases[2], probe("Block"), cases[3], cases[4]]
    hosts = [("trace", args.native)]
    if args.plain:
        hosts.append(("plain", args.plain))
    for prefix, rows, errors in (("main", cases, {}), ("pending", bad, rejects)):
        path = folder / (prefix + ".tsv")
        path.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
        expected = [f"PASS Join::{r[1]} 5" for r in rows if r[1] not in errors]
        expected.append(f"NovaCLR priority methods={len(rows)} rows={len(rows)*5} exceptions=0")
        diagnostics = []
        for name, (offset, reason) in errors.items():
            for x in INPUTS:
                diagnostics += [f"Join::{name} input={x} expected=0 actual=-2147483648 status=5",
                                f"  invoke: 0x{methods[name][0]} {offset}: {reason} [{DLL}!Join.{name}]"]
        for mode, host in hosts:
            tag = prefix + "-" + mode
            trace = folder / (tag + ".tsv")
            out, err = run(folder, tag, [host.resolve(), DLL, path.name, trace.name], 1 if errors else 0)
            require(out == expected and err == diagnostics, f"Unexpected {tag} {err[:4]}")
            if mode == "trace":
                check_trace(table(trace), methods, ROUTES[:1] if errors else ROUTES)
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
