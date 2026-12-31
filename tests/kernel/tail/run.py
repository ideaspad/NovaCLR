"""TEST-051 control transfers, debugger-free break and ECMA no. admission."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from frame_cases import add_frame_cases

HERE = Path(__file__).resolve().parent
SIG = "00010808"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fixture():
    methods = {}
    suite = {}

    def add(name, il, signature=SIG, protected=0):
        raw, offsets = "", []
        for op in il.split():
            offsets.append(len(raw) // 2)
            raw += op
        eh = b""
        if protected:
            eh = bytes((1, 16, 0, 0)) + struct.pack("<HHBHBI", 2, 0, protected, protected, 1, 0)
        methods[name] = dict(token=0x06000001 + len(methods), il=raw, signature=signature,
                             offsets=offsets, eh=eh.hex().upper())

    def run(name, expected, arg=7, depth=1, jumps=0, tails=0, breaks=0, budget=50000,
            trace=None, compare=True, method=None):
        target = method or name
        suite[name] = dict(method=target, arg=arg, depth=depth, budget=budget, expected=expected,
                           trace=trace, counters=(jumps, tails, breaks), compare=compare)

    add(".ctor", "02 280100000A 2A", "200001")
    add("Value", "1D 2A", "200008")
    add("PlusThree", "02 19 58 2A")
    add("Jump", "2703000006")
    add("Tail", "02 FE142803000006 2A")
    add("JumpLoop", "02 2C0A 02 17 59 1000 2706000006 1D 2A")
    add("TailLoop", "02 2C0B 02 17 59 FE142807000006 2A 1D 2A")
    add("Sum", "02 03 58 2A", "0002080808")
    add("Drop", "2A", "00010108")
    add("ReadRef", "02 4A 2A", "0001081008")
    add("JumpChanged", "02 17 58 1000 2703000006")
    add("NestedJump", "02 2804000006 17 58 2A")
    add("NestedTail", "02 2805000006 18 5A 2A")
    add("TailTwo", "02 19 FE142808000006 2A")
    add("Break", "01 02 17 58 2A")
    add("Virtual", "7301000006 6F02000006 2A")
    add("Cast", "7301000006 7402000002 26 02 2A")
    add("Index", "17 8D02000001 16 94 2A")
    add("NoNull", "7301000006 FE19046F02000006 2A")
    add("NoType", "7301000006 FE19017402000002 26 02 2A")
    add("NoRange", "17 8D02000001 16 FE190294 2A")
    add("JumpStack", "02 2703000006")
    add("JumpSignature", "2708000006")
    add("JumpProtected", "2703000006 DC 02 2A", protected=5)
    add("TailStack", "02 02 FE142803000006 2A")
    add("TailResult", "02 FE142809000006 2A")
    add("TailGap", "02 FE142803000006 00 2A")
    add("TailVirtual", "7301000006 FE146F02000006 2A")
    add("TailBorrow", "0F00 FE14280A000006 2A")
    add("TailProtected", "02 FE142803000006 2A DC 02 2A", protected=9)
    add("NoMask", "7301000006 FE19016F02000006 2A")

    def path(name, *offsets):
        return [(methods[name]["token"], o) for o in (offsets or methods[name]["offsets"])]

    plus = path("PlusThree")
    jump = path("Jump") + plus
    tail = path("Tail", 0, 1) + plus
    run("PlusThree", 10, trace=plus)
    run("Jump", 10, jumps=1, trace=jump)
    run("Tail", 10, tails=1, trace=tail)
    run("JumpChanged", 11, jumps=1, trace=path("JumpChanged") + plus)
    run("TailTwo", 10, tails=1, trace=path("TailTwo", 0, 1, 2) + path("Sum"))
    run("NestedJump", 11, depth=2, jumps=1,
        trace=path("NestedJump", 0, 1) + jump + path("NestedJump", 6, 7, 8))
    run("NestedTail", 20, depth=2, tails=1,
        trace=path("NestedTail", 0, 1) + tail + path("NestedTail", 6, 7, 8))
    loops = 4096
    run("JumpLoop", 7, arg=loops, jumps=loops,
        trace=path("JumpLoop", 0, 1, 3, 4, 5, 6, 8) * loops + path("JumpLoop", 0, 1, 13, 14))
    run("TailLoop", 7, arg=loops, tails=loops,
        trace=path("TailLoop", 0, 1, 3, 4, 5, 6) * loops + path("TailLoop", 0, 1, 14, 15))
    run("Break", 8, breaks=1, trace=path("Break"), compare=False)
    for name, value in (("Virtual", 7), ("Cast", 7), ("Index", 0)):
        run(name, value, depth=4)
    for name in ("NoNull", "NoType", "NoRange"):
        run(name, ("prepare", "Unsupported"))
    for name in ("JumpStack", "JumpSignature", "JumpProtected", "TailStack",
                 "TailResult", "TailGap", "TailProtected", "NoMask"):
        run(name, ("prepare", "BadImage"), compare=False)
    for name in ("TailVirtual", "TailBorrow"):
        run(name, ("prepare", "Unsupported"), compare=False)
    for name, trace in (("Jump", jump), ("Tail", tail)):
        for n in range(len(trace)):
            run(f"{name}Budget{n}", ("execute", "LimitExceeded"), budget=n,
                trace=trace[:n], compare=False, method=name)
    add_frame_cases(methods, suite)
    return methods, suite


def generate(runtime, out):
    methods, suite = fixture()
    with (out / "methods.tsv").open("w", encoding="ascii", newline="\n") as stream:
        for name, m in methods.items():
            print(name, m["signature"], m["il"], m["eh"], sep="\t", file=stream)
    with (out / "oracle.txt").open("w", encoding="ascii") as oracle, \
            (out / "candidate.txt").open("w", encoding="ascii") as candidate:
        for name, case in suite.items():
            if case["compare"]:
                print(name, case["arg"], file=oracle)
            print(name, case["method"], case["arg"], case["depth"], case["budget"], int(case.get("collect", False)), file=candidate)
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = sorted((sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0").glob("*.dll"))
    settings = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (out / "Gen.runtimeconfig.json").write_text(json.dumps(settings), encoding="utf-8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-target:exe", "-optimize+", "-deterministic+", "-warnaserror+", "-out:Gen.dll",
                    *["-r:" + str(p) for p in refs], HERE / "TailFixtures.cs"], cwd=out, check=True, timeout=120)
    manifest = subprocess.check_output([dotnet, "Gen.dll"], cwd=out, timeout=120)
    (out / "manifest.tsv").write_bytes(manifest)
    expected = [[name, str(m["token"]), m["signature"], m["il"], str(int(bool(m["eh"])))] for name, m in methods.items()]
    require([row.split("\t") for row in manifest.decode("ascii").splitlines()] == expected, "generated image drift")
    result = subprocess.check_output([dotnet, "Gen.dll", "oracle"], cwd=out, timeout=120)
    (out / "oracle.tsv").write_bytes(result)
    return result.decode("ascii")


def verify(reference, raw):
    methods, suite = fixture()
    oracle = {}
    for row in reference.splitlines():
        name, token, arg, value = row.split()
        require(name not in oracle and int(token) == methods[name]["token"] and int(arg) == suite[name]["arg"],
                f"{name}: reference identity drift")
        oracle[name] = value
    require(set(oracle) == {name for name, case in suite.items() if case["compare"]}, "reference inventory drift")
    offsets = {"NoNull": 5, "NoType": 5, "NoRange": 7, "JumpStack": 1, "JumpSignature": 0,
               "JumpProtected": 0, "TailStack": 2, "TailResult": 1, "TailGap": 1, "TailProtected": 1,
               "NoMask": 5, "TailVirtual": 5, "TailBorrow": 2}
    seen, results = set(), []
    for row in raw.splitlines():
        (name, entry, stage, value, failed, offset, image, steps, peak, jumps, tails, breaks,
         events, reason, stress) = row.split("\t")
        require(name not in seen and name in suite, "candidate inventory drift")
        seen.add(name)
        case = suite[name]
        method = methods[case["method"]]
        require(method["token"] == int(entry), f"{name}: wrong entry")
        expected = case["expected"]
        trace = [tuple(int(n) for n in event.split(":")) for event in events.split(",") if event]
        require(len(trace) == int(steps) <= case["budget"] and int(peak) <= case["depth"],
                f"{name}: wrong execution ledger")
        if case["trace"] is not None:
            path_ok = trace == [(0, token, at) for token, at in case["trace"]]
        else:
            path_ok = [at for img, tok, at in trace if img == 0 and tok == int(entry)] == method["offsets"]
        require((int(stress) > 0) == case.get("collect", False), f"{name}: stress collection mismatch")
        counters = (int(jumps), int(tails), int(breaks))
        if isinstance(expected, int):
            ok = stage == "return" and value == str(expected) and path_ok and counters == case["counters"]
            ok &= (not case["compare"] or oracle[name] == value) and 0 < int(peak) <= case["depth"]
        elif expected[0] == "prepare":
            ok = ((stage, value) == expected and not trace and int(peak) == 0 and counters == (0, 0, 0)
                  and failed == entry and int(image) == 0 and int(offset) == offsets[name] and bool(reason))
            if case["compare"]:
                ok &= oracle[name] == "System.InvalidProgramException"
        else:
            budget = case["budget"]
            next_token, next_offset = suite[case["method"]]["trace"][budget]
            first = 0xFFFFFFFF
            is_jump = case["method"] == "Jump"
            counts = (int(is_jump and budget >= 1), int(not is_jump and budget >= 2), 0)
            ok = ((stage, value) == expected and path_ok and int(steps) == budget and counters == counts
                  and int(peak) == int(budget > 0) and int(failed) == next_token
                  and int(offset) == (next_offset if budget else first) and int(image) == 0)
        results.append(dict(name=name, token=entry, argument=case["arg"], oracle=oracle.get(name, "NOT_RUN"),
                            expected=str(expected), stage=stage, value=value, steps=steps, peak=peak, jumps=jumps,
                            tails=tails, breaks=breaks, stress=stress, failureToken=failed, offset=offset, reason=reason, passed=ok))
    require(seen == set(suite), "missing test result")
    return results


def replay(out):
    reference = (out / "oracle.tsv").read_text(encoding="ascii")
    raw = (out / "observed.tsv").read_text(encoding="ascii")
    rows = verify(reference, raw)
    with (out / "summary.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    failures = [row["name"] for row in rows if not row["passed"]]
    require(not failures, f"incorrect control observations: {failures}")
    lines = raw.splitlines()
    mutations = [("Tail", 10, "0"), ("Jump", 9, "0"), ("Break", 11, "0"),
                 ("TailLoop", 8, "2"), ("JumpBudget1", 4, "100663300"), ("TailBudget2", 5, "1"),
                 ("NoRange", 2, "return"), ("NoMask", 3, "Unsupported"), ("JumpChanged", 3, "10"),
                 ("RootedOuter", 14, "0"), ("CatchTransfer", 9, "0"), ("ResumeVoid", 10, "0")]
    for name, index, value in mutations:
        altered = lines.copy()
        n = next(i for i, row in enumerate(lines) if row.startswith(name + "\t"))
        fields = lines[n].split("\t")
        require(fields[index] != value, "ineffective mutation")
        fields[index] = value
        altered[n] = "\t".join(fields)
        try:
            if any(not row["passed"] for row in verify(reference, "\n".join(altered))):
                continue
        except ValueError:
            continue
        raise ValueError(f"accepted incorrect evidence: {name}")
    require(verify(reference, raw) == rows, "restored sample failed")
    print(f"{len(rows)} control cases, {len(reference.splitlines())} reference observations, "
          f"{len(mutations)} mutations rejected, restored sample passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "runtime", "candidate", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--debug", action="store_true")
    args = parser.parse_args()
    source, runtime, candidate, out = [p.resolve() for p in (args.source, args.runtime, args.candidate, args.out)]
    out.mkdir(parents=True, exist_ok=False)
    files = [candidate, HERE / "run.py", HERE / "TailFixtures.cs", HERE / "tail.cpp", HERE / "frame_cases.py"]
    files += [runtime / (n + ".dll") for n in ("System.Private.CoreLib", "System.Runtime", "System.Collections")]
    hashes = {f.name: sha(f) for f in files}
    generate(runtime, out)
    dll = out / "Transfers.dll"
    hashes[dll.name] = sha(dll)
    switches = ["/MDd", "/D_ITERATOR_DEBUG_LEVEL=0", "/Od"] if args.debug else ["/MD", "/O2", "/DNDEBUG"]
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4", "/WX", "/permissive-",
                    *switches, "/I" + str(source / "src"), HERE / "tail.cpp",
                    candidate, "bcrypt.lib", "/Fe:tail.exe"], cwd=out, check=True, timeout=120)
    output = subprocess.check_output([out / "tail.exe", runtime], cwd=out, timeout=120)
    (out / "observed.tsv").write_bytes(output)
    require(hashes == {f.name: sha(f) for f in [*files, dll]}, "input drift")
    (out / "hashes.json").write_text(json.dumps(hashes, sort_keys=True, indent=2), encoding="utf-8")
    replay(out)


if __name__ == "__main__":
    main()
