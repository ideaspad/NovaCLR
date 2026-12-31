"""TEST-051: actual managed block copies and address-prefix probes on win-x64."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent
COVERAGE = HERE.parent / "coverage/il"
X = 0x01020304


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def cases():
    suite = {}

    def add(name, body, expected=X, locals_="", init=True):
        # One grouped instruction per space. Prefixes and their main instruction
        # share a charged IL position. '!' locates the expected refusal.
        parts = body.split()
        offsets, raw = [], ""
        refusal = None
        for part in parts:
            offsets.append(len(raw) // 2)
            if part.startswith("!"):
                require(refusal is None, name)
                refusal = offsets[-1]
            raw += part.lstrip("!")
        require(bool(refusal is not None) == isinstance(expected, tuple), name)
        require(name not in suite and bytes.fromhex(raw).hex().upper() == raw, name)
        suite[name] = dict(il=raw, locals=locals_, init=int(init), expected=expected,
                           offset=refusal, offsets=offsets)

    i32 = "070108"
    new, field = "7301000006", "01000004"
    array, elem = "17 8D02000001", "8F02000001"
    readonly = array + " 25 16 02 9E 16 FE1E" + elem
    add("CopyObject", "1200 0F00 7002000001 06 2A", locals_=i32)
    add("CopySelf", "0F00 0F00 7002000001 02 2A")
    add("CopyReference", f"{new} 0A 1201 1200 7002000002 06 07 FE01 2A", 1, "070212081208")
    # Cell contains a managed Node reference. Compare the object's identity
    # after copying the value, not just a zero-initialized field.
    add("CopyCell", f"1200 {new} 7D02000004 1201 1200 7003000002 "
                    "1200 7B02000004 1201 7B02000004 FE01 2A", 1, "0702110C110C")
    add("CopyBlock", "1200 0F00 1A FE17 06 2A", locals_=i32)
    add("CopyNativeCount", "1200 0F00 1A E0 FE17 06 2A", locals_=i32)
    add("CopyLowHalf", "1200 0F00 18 FE17 06 2A", X & 0xFFFF, i32)
    add("CopyZero", "1200 0F00 16 FE17 06 2A", 0, i32)
    add("FillLowByte", "0F00 20A7010000 1A FE18 02 2A", int.from_bytes(b"\xa7" * 4, "little", signed=True))
    add("FillZero", "0F00 16 16 FE18 02 2A")
    add("ReadOnly", readonly + " 4A 2A")
    add("ReadOnlyCopy", "1200 " + readonly + " 1A FE1201FE17 06 2A", locals_=i32)
    for size in (1, 2, 4):
        p = f"FE12{size:02X}"
        add(f"CopyAligned{size}", f"1200 0F00 1A {p}FE17 06 2A", locals_=i32)
        add(f"FillAligned{size}", f"0F00 16 18 {p}FE18 02 2A", X & ~0xFFFF)
        add(f"Indirect{size}", f"1200 02 {p}54 1200 {p}4A 2A", locals_=i32)
        add(f"Field{size}", f"{new} 25 02 {p}7D{field} {p}7B{field} 2A")

    early = ("prepare", "BadImage")
    runtime = ("execute", "Unsupported")
    limit = ("execute", "LimitExceeded")
    add("Uninitialized", "0F00 1200 1A !FE17 02 2A", ("prepare", "Unsupported"), i32, False)
    add("IntegerAddress", "16 D3 16 16 !FE18 02 2A", early)
    add("WriteReadOnly", readonly + " 02 !54 02 2A", early)
    add("FillReadOnly", readonly + " 16 16 !FE18 02 2A", early)
    add("CopyToReadOnly", readonly + " 0F00 1A !FE17 02 2A", early)
    add("CopyTooFar", "1200 0F00 1B !FE17 06 2A", runtime, i32)
    add("FillTooFar", "0F00 16 1B !FE18 02 2A", runtime)
    add("BeyondElement", "18 8D02000001 16 " + elem + " 16 1B !FE1201FE18 02 2A", runtime)
    add("CopyLimit", "1200 0F00 2001400000 !FE17 06 2A", limit, i32)
    add("FillLimit", "0F00 16 2001400000 !FE18 02 2A", limit)
    add("Overlap", "0F00 0F00 1A !FE17 02 2A", runtime)
    add("CopyRefBytes", "1201 1200 1E !FE17 02 2A", runtime, "070212081208")
    add("FillPartialRef", "1200 16 17 !FE18 02 2A", runtime, "07011208")
    return suite


def verify(suite, manifest, output):
    tokens = {}
    for line in manifest.splitlines():
        name, token, raw, locals_, init = line.split("\t")
        if name == ".ctor":
            continue
        case = suite[name]
        require(name not in tokens and int(token) == 0x06000002 + len(tokens) and
                (raw, locals_, int(init)) == (case["il"], case["locals"], case["init"]),
                f"{name}: wrong emitted body")
        tokens[name] = int(token)
    require(set(suite) == set(tokens), "missing generated body")
    plans, results = {}, {}
    for line in output.splitlines():
        kind, name, *data = line.split("\t")
        require(name in tokens and name not in results, f"{name}: duplicate or unexpected data")
        case = suite[name]
        plan = plans.setdefault(name, {})
        if kind == "method":
            mid, image, token, raw, sites = data
            require(mid not in plan, "duplicate method ID")
            offsets = [int(s.split(":")[0]) for s in sites.split(",") if s]
            if image == "0" and int(token) == tokens[name]:
                require(raw == case["il"] and offsets == case["offsets"], f"{name}: plan drift")
            plan[mid] = (int(image), int(token), offsets)
            continue
        require(int(data[0]) == tokens[name], f"{name}: wrong entry")
        expected = case["expected"]
        if kind == "return":
            _, value, steps, trace = data
            events = [(mid, int(at)) for mid, at in (p.split(":") for p in trace.split(",") if p)]
            require(events and int(steps) == len(events), f"{name}: trace ledger drift")
            root = events[0][0]
            require(plan[root][:2] == (0, tokens[name]) and
                    all(mid in plan and at in plan[mid][2] for mid, at in events) and
                    [at for mid, at in events if mid == root] == case["offsets"], f"{name}: missing operation")
            results[name] = dict(stage="return", status=value, steps=int(steps), offset="", reason="",
                                 passed=int(value) == expected)
        else:
            require(kind == "reject", "unexpected observation kind")
            _, stage, code, image, failed, at, _, steps, reason = data
            reached = case["offsets"].index(case["offset"]) + 1 if case["offset"] is not None else -1
            ok = ((stage, code) == expected and image == "0" and int(failed) == tokens[name]
                  and int(at) == case["offset"] and bool(reason)
                  and ((stage == "execute" and bool(plan) and int(steps) == reached) or
                       (stage == "prepare" and not plan and int(steps) == 0)))
            results[name] = dict(stage=stage, status=code, steps=int(steps), offset=int(at), reason=reason, passed=ok)
    require(set(results) == set(tokens), "missing observations")
    return [dict(name=k, token=tokens[k], expected=str(v["expected"]), expectedOffset=v["offset"],
                 **results[k]) for k, v in suite.items()]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "runtime", "candidate", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--debug", action="store_true")
    args = parser.parse_args()
    source, runtime, candidate, out = [p.resolve() for p in (args.source, args.runtime, args.candidate, args.out)]
    out.mkdir(parents=True, exist_ok=False)
    suite = cases()
    files = [candidate, HERE / "run.py", HERE / "BlockFixtures.cs", COVERAGE / "managed.cpp"]
    files += [runtime / (n + ".dll") for n in ("System.Private.CoreLib", "System.Runtime", "System.Collections")]
    hashes = {f.name: sha(f) for f in files}
    for filename in ("original.txt", "isolated.txt"):
        (out / filename).write_bytes(b"")
    with (out / "generated.txt").open("w", encoding="ascii") as commands, \
            (out / "methods.tsv").open("w", encoding="ascii", newline="\n") as bodies:
        for name, item in suite.items():
            print(name, name, X, file=commands)
            print(name, item["il"], item["locals"], item["init"], sep="\t", file=bodies)
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = sorted((sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0").glob("*.dll"))
    settings = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
    (out / "Gen.runtimeconfig.json").write_text(json.dumps(settings), encoding="utf-8")
    subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-target:exe", "-optimize+", "-deterministic+", "-warnaserror+", "-out:Gen.dll",
                    *["-r:" + str(p) for p in refs], HERE / "BlockFixtures.cs"], cwd=out, check=True, timeout=120)
    manifest = subprocess.check_output([dotnet, "Gen.dll"], cwd=out, timeout=120)
    (out / "manifest.tsv").write_bytes(manifest)
    switches = ["/MDd", "/D_ITERATOR_DEBUG_LEVEL=0", "/Od"] if args.debug else ["/MD", "/O2", "/DNDEBUG"]
    subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4", "/WX", "/permissive-",
                    *switches, "/I" + str(source / "src"), COVERAGE / "managed.cpp",
                    candidate, "bcrypt.lib", "/Fe:managed.exe"], cwd=out, check=True, timeout=120)
    dll = out / "Coverage.dll"
    hashes[dll.name] = sha(dll)
    # The inactive original suite has no commands and lives in its own scope.
    output = subprocess.check_output([out / "managed.exe", dll, runtime], cwd=out, timeout=120)
    (out / "observed.tsv").write_bytes(output)
    require(hashes == {f.name: sha(f) for f in [*files, dll]}, "input drift")
    (out / "hashes.json").write_text(json.dumps(hashes, sort_keys=True, indent=2), encoding="utf-8")
    rows = verify(suite, manifest.decode("ascii"), output.decode("ascii"))
    with (out / "summary.csv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    failed = [r["name"] for r in rows if not r["passed"]]
    print(f"{len(rows)} block probes, {len(failed)} failed: {failed}")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
