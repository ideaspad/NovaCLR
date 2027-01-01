"""Original refcheck replay and separate C# rebuild for two installed NovaCLR SDKs."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
ORIGINAL = "bd98388113faaca273b5b9cf10cb4c901d1274508f8e4057ab8fcb751a9c5f2a"
REBUILD = "8a3898c502007e037b543fc3b0578549b67427b4d122b7fca28999bf6bfea82e"
SOURCE = "992e165850e88d61869fafb8dc425468b6cb45f9496f209339f1cd916a22c0d0"
HOST = "b09d4a2c17a9704e7322a103089c0799214bb1ca76b81dc786040872e9ccabb3"
HEADER = "method,input,result"
NULL = "System.NullReferenceException"
CORE = ("DefaultCase", "Default", "Direct", "Branch", "Read", "Objects", "Forward")
WARM = (13, -9, 13)
INPUTS = (13, -9, 0, -2147483648, 2147483647)
# A known preflight refusal is never a behavior match.
BARRIERS = {
    "Dict": ("11000eb9", "ffffffff", "Modified signature requires additional validation"),
    "BadResult": ("06000005", "0000000c", "Unproven null borrow consumer"),
    "WrongBranch": ("06000006", "00000018", "Unproven null borrow consumer"),
}
WITNESSES = {"DefaultCase": "0600000e", "BadResult": "06000005", "WrongBranch": "06000006"}
CASES = [(method, x) for method in (*CORE, *BARRIERS) for x in INPUTS]


def check(ok, reason):
    if not ok:
        raise ValueError(reason)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def expected(method, x):
    if method in ("BadResult", "WrongBranch"):
        return NULL if x else "0"
    i32 = {
        "DefaultCase": x + 1, "Default": x + 1, "Direct": x + 1,
        "Branch": x if x > 0 else x + 1,
        "Read": x - 10 if x < 0 else x + 10,
        "Objects": x + 5 if x > 0 else x - 5,
        "Forward": 1 if x else 0, "Dict": 2 if x > 0 else 4,
    }[method]
    return str((i32 + 2**31) % 2**32 - 2**31)


def typed_rows(outputs):
    check(outputs[0] == outputs[1], "Normal and stress observations disagree")
    code, stdout, stderr = outputs[0]
    lines = stdout.decode("ascii").splitlines()
    check(code == 0 and not stderr and lines and lines[0] == "method,input,state,value,token,offset,steps",
          "Missing private exception witness")
    rows = {}
    for method in WITNESSES:
        for x in INPUTS:
            check(len(lines) > 1, "Incomplete private observations")
            m, raw, state, value, token, offset, steps = lines.pop(1).split(",")
            check(m == method and raw == str(x) and token == WITNESSES[m] and str(int(steps)) == steps,
                  "Changed private site or invocation order")
            rows[method, x] = state, value, token, offset, int(steps)
    check(len(lines) == 1, "Extra private observations")
    return rows


def classify(method, x, result, code, stdout, stderr, framework, witness=None):
    prelude = ["load Novel.dll framework=0 status=0"]
    prelude += [f"load {f} framework=1 status=0" for f in framework]
    prelude += [f"invoke {method}({x})"]
    out, err = stdout.splitlines(), stderr.decode("ascii", "replace").splitlines()
    if code == 0 and result != NULL and err == prelude:
        if method in WITNESSES and (not witness or witness[-1] <= 0 or
                witness[:4] != ("value", result, WITNESSES[method], "00000000")):
            return "mismatch"
        if out == [HEADER.encode(), f"{method},{x},{result}".encode()]:
            return "match"
    if code == 1 and method in BARRIERS and out == [HEADER.encode()]:
        token, offset, reason = BARRIERS[method]
        failed = prelude + ["novel.c:166: api->base.invoke_i32(context, method, &input, 1, &result) == NCR_OK"]
        refused = f"status=8 stage=8 effects=0 token={token} il={offset} file=ffffffff steps=0"
        if err == failed + [refused, reason]:
            if method in WITNESSES and witness != ("refused", "0", token, offset, 0):
                return "mismatch"
            return "guard" if result == NULL else "missing"
        # The scalar ABI names the throw site but does not identify the object.
        if result == NULL and witness and witness[:4] == (NULL, "0", token, offset) and witness[-1] > 0:
            # Both read-only methods allocate an array, but never store to it.
            escaped = f"status=12 stage=9 effects=1 token={token} il={offset} file=ffffffff steps={witness[-1]}"
            if err == failed + [escaped, "unhandled managed exception"]:
                return "exception"
    return "mismatch"


def parameters():
    ap = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "out", "dotnet", "debug", "release"):
        ap.add_argument("--" + key, type=lambda s: Path(s).resolve(), required=True)
    for cfg in ("debug", "release"):
        ap.add_argument("--" + cfg + "-sha256", type=str.lower, required=True)
    group = ap.add_mutually_exclusive_group(required=True)
    group.add_argument("--original", type=lambda s: Path(s).resolve(), help="Archived refcheck directory")
    group.add_argument("--rebuild", action="store_true", help="New deterministic build, not archival replay")
    ap.add_argument("--verify", action="store_true", help="Read-only replay of evidence checks")
    ap.add_argument("--require-all", action="store_true", help="Fail for unmatched legal inputs and guard-only rows")
    return ap.parse_args()


def inspect(a, framework, snapshot):
    fx = a.dotnet.parent / "shared/Microsoft.NETCore.App/10.0.14"
    csc = a.dotnet.parent / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    for name, digest in framework.items():
        check(sha((fx / name).read_bytes()) == digest, "Wrong .NET framework " + name)
    for sdk, digest in ((a.debug, a.debug_sha256), (a.release, a.release_sha256)):
        check(sha((sdk / "lib/novaclr.lib").read_bytes()) == digest, f"Wrong archive for {sdk}")
        check((sdk / "include/novaclr/api.h").read_bytes() == (a.source / "include/novaclr/api.h").read_bytes(),
              f"Wrong installed header for {sdk}")
    check(a.debug_sha256 != a.release_sha256, "Expected two different archives")
    sources = snapshot(a.source)
    host = a.source / "tests/kernel/novel/novel.c"
    check(sha(host.read_bytes().replace(b"\r\n", b"\n")) == HOST, "Different host source")
    fixtures = {"Exercises.cs": (HERE / "Exercises.cs").read_bytes().replace(b"\r\n", b"\n"),
                "Reference.cs": (HERE / "Reference.cs").read_bytes().replace(b"\r\n", b"\n")}
    check(sha(fixtures["Exercises.cs"]) == "c96fc237536370cec7b0589dc6193ad97e6b9d59836584cc2842ee6d45bab162",
          "Changed source input")
    extra = {}
    if a.original:
        archive = {
            **framework, "Exercises.cs": SOURCE, "Novel.dll": ORIGINAL,
            "test.exe": "692ec69e283bedf30c1cbd76322cf2df6b8e61381545a6cf63428d7b573761c7",
            "DefaultCase.stderr": "08aae6d63e66382ccb9d3e7c7ce69db5876db7803722f21f0bae591cca3ed7a6",
        }
        for name, digest in archive.items():
            check(sha((a.original / name).read_bytes()) == digest, "Wrong original " + name)
        extra = dict(path=str(a.original), archived=archive)
        archived_source = (a.original / "Exercises.cs").read_bytes()
        check(archived_source.replace(b"\r\n", b"\n") == fixtures["Exercises.cs"], "Source mismatch")
        fixtures["Exercises.cs"] = archived_source
        fixtures["Novel.dll"] = (a.original / "Novel.dll").read_bytes()
    fixtures.update({f: (fx / f).read_bytes() for f in framework})
    fixtures["Reference.runtimeconfig.json"] = json.dumps(dict(runtimeOptions=dict(
        tfm="net10.0", rollForward="Disable",
        framework=dict(name="Microsoft.NETCore.App", version="10.0.14")))).encode()
    identity = dict(observer=sha((HERE / "observe.cpp").read_bytes()), framework=framework,
                    mode="historical" if a.original else "rebuild", evidence=extra,
                    tree=sha(json.dumps(sources, sort_keys=True).encode()),
                    csc=sha(csc.read_bytes()), dotnet=sha(a.dotnet.read_bytes()), host=sha(host.read_bytes()),
                    runner=sha(Path(__file__).read_bytes()), headers=sha((a.source / "include/novaclr/api.h").read_bytes()),
                    debug=a.debug_sha256, release=a.release_sha256)
    return fx, csc, host, fixtures, identity


def commands(a, fx, csc, host, configs):
    cl = shutil.which("cl.exe")
    check(cl, "Start an MSVC x64 developer shell")
    common = [a.dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
              "-warnaserror+", "-optimize+", "-deterministic+", "-r:System.Private.CoreLib.dll"]
    if a.rebuild:
        yield "fixture", common + ["-target:library", "-out:Novel.dll", "Exercises.cs"]
    yield "reference-build", common + ["-target:exe", "-out:Reference.dll", "-r:Novel.dll",
                                       "-r:System.Runtime.dll", f"-r:{fx / 'System.Console.dll'}", "Reference.cs"]
    yield "reference", [a.dotnet, "./Reference.dll"]
    for cfg in configs:
        sdk = getattr(a, cfg.lower())
        mode = "/MDd" if cfg == "Debug" else "/MD"
        yield f"{cfg}-link", [Path(cl), "/nologo", "/TC", "/W4", "/WX", "/std:c11", "/utf-8", mode,
                             f"/I{sdk / 'include'}", host, f"/Fe:{cfg}.exe", "/link",
                             sdk / "lib/novaclr.lib", "bcrypt.lib"]
        flags = ["/Od", "/D_ITERATOR_DEBUG_LEVEL=0"] if cfg == "Debug" else ["/O2"]
        yield f"{cfg}-observer-link", [Path(cl), "/nologo", "/EHsc", "/std:c++17", "/W4", "/WX",
                                       "/utf-8", mode, *flags, f"/I{a.source / 'src'}", HERE / "observe.cpp",
                                       f"/Fe:observe-{cfg}.exe", "/link", sdk / "lib/novaclr.lib", "bcrypt.lib"]
        for gc in ("normal", "stress"):
            yield f"{cfg}-{gc}", [a.out / f"observe-{cfg}.exe", gc]
        for method in CORE:
            yield f"{cfg}-warm-{method}", [a.out / f"{cfg}.exe", method, *map(str, WARM)]
        for method, x in CASES:
            yield f"{cfg}-{method}-{x}", [a.out / f"{cfg}.exe", method, str(x)]


def record(path, data, verify):
    if verify:
        check(path.read_bytes() == data, "Evidence differs at " + path.name)
    else:
        with path.open("xb") as f:
            f.write(data)


def check_outputs(a, framework, configs, plan, identity):
    evidence = a.out / "commands.jsonl"
    records = [json.loads(line) for line in evidence.read_text(encoding="utf-8").splitlines()]
    check(len(records) == len(plan), "Incomplete commands")
    inputs = {"commands": sha(evidence.read_bytes()), "dll": sha((a.out / "Novel.dll").read_bytes()),
              "reference": sha((a.out / "Reference.dll").read_bytes())}
    check(inputs["dll"] == (ORIGINAL if a.original else REBUILD), "Different managed assembly")
    results = {}
    for (name, cmd), row in zip(plan, records, strict=True):
        out = (a.out / f"{name}.stdout").read_bytes()
        err = (a.out / f"{name}.stderr").read_bytes()
        check(row["name"] == name and row["cwd"] == str(a.out) and row["command"] == list(map(str, cmd))
              and row["timeout"] is False and type(row["code"]) is int
              and row["stdout"] == sha(out) and row["stderr"] == sha(err)
              and row["executable"] == sha(Path(cmd[0]).read_bytes()), f"Changed transcript {name}")
        if name in ("fixture", "reference-build", "reference") or name.endswith("-link"):
            check(row["code"] == 0, name + " failed")
        results[name] = row["code"], out, err
    lines = results["reference"][1].decode("utf-8-sig").splitlines()
    check(lines == [HEADER, *(f"{m},{x},{expected(m, x)}" for m, x in CASES)],
          "Unexpected Microsoft results or missing cases")
    table = ["configuration,method,input,expected,classification,exit,transcript"]
    counts = {}
    outcomes, warm = [], {}
    for cfg in configs:
        kinds = []
        inputs[cfg] = sha((a.out / f"{cfg}.exe").read_bytes())
        inputs[f"{cfg}-observer"] = sha((a.out / f"observe-{cfg}.exe").read_bytes())
        witnesses = typed_rows([results[f"{cfg}-{mode}"] for mode in ("normal", "stress")])
        # Independent input pairs do not test reuse of one context.
        for method in CORE:
            code, out, err = results[f"{cfg}-warm-{method}"]
            values = [HEADER, *(f"{method},{x},{expected(method, x)}" for x in WARM)]
            stages = ["load Novel.dll framework=0 status=0"]
            stages += [f"load {f} framework=1 status=0" for f in framework]
            stages += [f"invoke {method}({x})" for x in WARM]
            warm[f"{cfg}-{method}"] = (code == 0 and out.splitlines() == list(map(str.encode, values))
                                        and err.splitlines() == list(map(str.encode, stages)))
        for (method, x), line in zip(CASES, lines[1:], strict=True):
            key = f"{cfg}-{method}-{x}"
            code, out, err = results[key]
            kind = classify(method, x, line.rsplit(",", 1)[1], code, out, err, framework, witnesses.get((method, x)))
            kinds.append(kind)
            table.append(f"{cfg},{line},{kind},{code},{key}")
        outcomes.append(kinds)
        counts[cfg] = dict(Counter(kinds))
    identity.update(inputs=inputs, counts=counts, warm=warm)
    record(a.out / "rows.csv", ("\n".join(table) + "\n").encode(), a.verify)
    record(a.out / "identity.json", (json.dumps(identity, indent=2, sort_keys=True) + "\n").encode(), a.verify)
    print(identity["mode"], inputs["dll"], counts)
    if not all(warm.values()) or outcomes[0] != outcomes[1] or "mismatch" in outcomes[0]:
        return 3
    # Keep historical classifications for comparison, but a preflight refusal
    # no longer meets the regression floor for an ordinary dereference.
    if any(kind not in ("match", "exception") and (a.require_all or method != "Dict")
           for (method, _), kind in zip(CASES, outcomes[0], strict=True)):
        return 3
    return 0


def main(a):
    sys.path.insert(0, str(a.source / "tests/kernel/r5"))
    from installed import FRAMEWORK
    from joint import snapshot
    from observe import CONFIGS, replay

    fx, csc, host, fixtures, before = inspect(a, FRAMEWORK, snapshot)
    plan = list(commands(a, fx, csc, host, CONFIGS))
    if not a.verify:
        a.out.mkdir(parents=True, exist_ok=False)
        for name, data in fixtures.items():
            record(a.out / name, data, False)
        with (a.out / "commands.jsonl").open("x", encoding="utf-8") as log:
            for name, cmd in plan:
                code, _, _ = replay(a.out, cmd, a.out, name, log)
                if name in ("fixture", "reference-build", "reference") or name.endswith("-link"):
                    check(code == 0, f"{name} failed, see {a.out}")
                if name == "fixture":
                    check(sha((a.out / "Novel.dll").read_bytes()) == REBUILD, "Changed deterministic rebuild")
        check(inspect(a, FRAMEWORK, snapshot)[-1] == before, "Inputs changed during execution")
    for name, data in fixtures.items():
        record(a.out / name, data, True)
    return check_outputs(a, FRAMEWORK, CONFIGS, plan, before)


if __name__ == "__main__":
    try:
        sys.exit(main(parameters()))
    except (OSError, KeyError, ValueError, TypeError) as exc:
        print(str(exc), file=sys.stderr)
        sys.exit(2)
