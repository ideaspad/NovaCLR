"""Reconcile two trusted TEST-050 observation directories without executing either candidate."""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import observe
import reference as ref
from reference import HERE, MODES, digest, require, write

# Frozen Microsoft manifest for the original comparison. A fresh independent reference
# needs a separately recorded digest. Never take the expected digest from the candidate.
BASELINE = "05ee1143bad0e428701f10613283b26739c77fa2155cfac6aada236cc99afeca"
FIVE = {**observe.FRAMEWORK,
        "System.Memory.dll": "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
        "System.Threading.dll": "6c2137fb877e647a6c0f8909db8ca7af1e6fe95f19c6e531f6a74539fabcc6ad"}
DETAIL = ("verdict", "actual", "operation", "code", "phase", "failure_image", "token", "il", "file",
          "effects", "health", "disposition", "steps", "diagnostic")


def unique(pairs):
    result = dict(pairs)
    require(len(result) == len(pairs), "Duplicate JSON key")
    return result


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique)


def equal(a, b):
    # JSON booleans, floats and integers must remain distinguishable.
    return json.dumps(a, sort_keys=True, allow_nan=False) == json.dumps(b, sort_keys=True, allow_nan=False)


def lines(path):
    raw = path.read_bytes().replace(b"\r\n", b"\n")
    require(raw.endswith(b"\n") and b"\r" not in raw, f"Incomplete line in {path}")
    return raw[:-1].decode("utf-8").split("\n")


def worksheet(path, cases):
    if path.parent.parent.parent.name in ("variants", "history"):
        report = read(path.parent / "reference.json")
        require(report["runtime"] == ".NET " + ref.FX and report["architecture"] == "X64"
                and report["sha256"].lower() == digest(path), f"Microsoft image: {path}")
        positive = [r for r in cases if r["expected"] != "missing"]
        results = {r["entry"].split("::")[1]: r["expected"] for r in positive}
        require(equal(report["results"], results), f"Microsoft results: {path}")
        methods = {(m["method"], m["token"]) for m in report["methods"]}
        for row in positive:
            name = row["entry"].split("::")[1]
            require((f"Int32 {name}()", row["method_token"]) in methods, f"Microsoft method: {path}")
    else:
        data = [ref.FX] + ["\t".join(map(str, (r["entry"].split("::")[1], r["method_token"],
                                               r["argument"], r["expected"]))) for r in cases]
        require(lines(path.with_suffix(".tsv")) == data, f"Microsoft TSV: {path}")


def reference(root, repo, pin):
    manifest = root / "reference.json"
    require(digest(manifest) == pin, "Unexpected Microsoft reference digest")
    data = read(manifest)
    require((data["executor"], data["sdk"], data["runtime"]) == ("Microsoft .NET", ref.SDK, ref.FX),
            "Wrong Microsoft SDK or runtime")
    for key, file in (("features", "features.txt"), ("builder", "reference.py"), ("oracle", "Oracle.cs")):
        require(data[key] == digest(HERE / file), f"Changed {file}")
    src = repo / "tests/compat"
    files = {p.relative_to(src).as_posix(): digest(p) for name in (
        "csharp14", "language_history", "language_variants", "priority/combinations",
        "csharp14_matrix", "csharp14_next") for p in (src / name).rglob("*")
        if p.suffix in (".cs", ".csproj", ".tsv", ".py") and not {"obj", "bin"}.intersection(p.parts)}
    require(files and files == data["sources"], "Changed reference sources")
    control = read(root / "controls/reference.json")
    require(control["executor"] == "Microsoft .NET" and control["architecture"] == "X64"
            and control["runtime"] == ".NET " + ref.FX and control["sdk"] == ref.SDK
            and control["compiler_ref_pack"] == ref.FX and control["file_app"] == 70
            and len(control["csharp13"]) == 9 and control["sha256"].lower() == digest(root / "controls/CSharp14.dll"),
            "Microsoft SDK controls")
    sheet = lines(root / "controls/cases.tsv")
    expected = control["results"]
    require(len(sheet) == len(expected) == 17 and set(sheet) == {f"{k}\t{v}" for k, v in expected.items()},
            "Microsoft controls worksheet")
    ref.check(data["rows"])
    images = defaultdict(list)
    for row in data["rows"]:
        images[row["image"]].append(row)
    require(len(images) == 52, "Expected 52 DLLs")
    for image, cases in images.items():
        path = (root / image).resolve()
        require(path.is_relative_to(root) and digest(path) == cases[0]["asm_hash"], image)
        worksheet(path, cases)
    return images


def build(folder, cfg, profile="default"):
    require(profile in observe.PROFILES, f"Unsupported profile: {profile}")
    info = read(folder / "build.json")
    paths = {Path(p).name: Path(p) for p in info["inputs"]}
    require(len(info["inputs"]) == 4 and set(paths) == {"api.h", "host.c", "novaclr.lib", "cl.exe"}, "Build inputs")
    compiler, header, lib, host = (paths[k] for k in ("cl.exe", "api.h", "novaclr.lib", "host.c"))
    sdk = lib.parent.parent
    require(lib == sdk / "lib/novaclr.lib" and header == sdk / "include/novaclr/api.h", "Mixed SDK")
    flags = ["/MDd", "/Od"] if cfg == "Debug" else ["/MD", "/O2"]
    defines = ["/DFRAMEWORK", "/DNOVA_PROFILE_R9_C2"] if profile == "r9-c2" else ["/DFRAMEWORK"]
    cmd = [compiler, "/nologo", "/TC", "/std:c11", "/utf-8", "/W4", "/WX", *flags, *defines,
           "/sourceDependencies", "deps.json", "/I", sdk / "include", host, "/Fe:host.exe", "/link", lib, "bcrypt.lib"]
    require(info["command"] == list(map(str, cmd)), f"Wrong {cfg} build command")
    deps = read(folder / "deps.json")["Data"]
    includes = list(map(Path, deps["Includes"]))
    require(Path(deps["Source"]) == host and header in includes
            and all(p == header or not p.is_relative_to(sdk) for p in includes), "Compiler dependencies")
    hashes = {k: digest(p) for k, p in paths.items()}
    require(all(info["inputs"][str(p)] == hashes[k] for k, p in paths.items())
            and hashes["host.c"] == digest(HERE / "host.c") and info["host"] == digest(folder / "host.exe"),
            f"Build identity: {folder}")
    return dict(hashes, executable=info["host"], build=digest(folder / "build.json"))


def status(record, image, framework):
    code, stage, effects = record["code"], record["phase"], record["effects"]
    if not code:
        require(record["operation"] == "invoke" and -(1 << 31) <= record["actual"] < (1 << 31)
                and all(record[k] == 0 for k in ("phase", "token", "il", "file", "steps", "effects",
                                                 "health", "disposition"))
                and not record["diagnostic"] and not record["failure_image"], "Invalid success record")
        return
    stages = {"create": (2,), "load": (4,), "seal": (5,), "resolve": (6,), "invoke": (7, 8, 9)}
    stages.update({k: (4,) for k in framework})
    require(1 <= code <= 13 and stage in stages.get(record["operation"], ()) and record["diagnostic"]
            and record["failure_image"] in ("", image, *framework), "Invalid failure origin or stage")
    require(all(0 <= record[k] < (1 << 32) for k in ("token", "il", "file"))
            and 0 <= record["steps"] < (1 << 64) and 0 <= effects <= 3
            and (stage == 9 or (record["steps"] == effects == 0))
            and (code not in (12, 13) or stage == 9)
            and (record["health"], record["disposition"]) in ((0, 0), (1, 1), (2, 2)), "Invalid failure flags")
    if record["verdict"] == "control":
        require(record["failure_image"] == image, "Control must identify its application DLL")


def decode(row, line, dll, framework):
    result = observe.compare(row, line)
    fields = (row["entry"], observe.argument(row), result["operation"], result["code"],
              "-" if result["code"] else result["actual"], result["phase"], result["token"],
              result["il"], result["file"], result["steps"], result["effects"], result["health"],
              result["disposition"], result["diagnostic"], result["failure_image"])
    require(line == "\t".join(map(str, fields)), f"Malformed host transcript for {dll}")
    status(result, dll, framework)
    return result


def transcript(folder, images, framework):
    cfg = folder.name
    wanted = {f"image-{i:02d}.{ext}" for i in range(52) for ext in ("dll", "in", "tsv", "err")}
    actual = {p.name for p in folder.iterdir() if p.name.startswith("image-") or p.suffix.lower() == ".dll"}
    require(wanted | set(framework) == actual, f"Changed image set: {folder}")
    for file, sha in framework.items():
        require(digest(folder / file) == sha, file)
    path = folder / "observations.jsonl"
    log = lines(path)
    require(len(log) == 1520, "Incomplete observation log")
    rows = []
    for index, cases in enumerate(images.values()):
        name = f"image-{index:02d}"
        dll = name + ".dll"
        require(digest(folder / dll) == cases[0]["asm_hash"] and (folder / (name + ".err")).stat().st_size == 0,
                f"Image or stderr: {dll}")
        requests = [r["entry"].replace("::", " ") + " " + observe.argument(r) for r in cases]
        require(lines(folder / (name + ".in")) == requests, f"Request order: {name}")
        raw = name + ".tsv"
        for row, line in zip(cases, lines(folder / raw), strict=True):
            result = decode(row, line, dll, framework)
            expected = dict(row, executor="NovaCLR", abi_configuration=cfg, log=raw, **result)
            require(equal(expected, json.loads(log[len(rows)], object_pairs_hook=unique)),
                    f"JSONL disagrees with raw evidence: {folder}, row {len(rows)+1}")
            rows.append(expected)
    failed = [r for r in rows if r["verdict"] not in ("control", "match")]
    return rows, dict(counts=Counter(r["verdict"] for r in rows), first_failure=next(iter(failed), None),
                      failures=Counter(r["diagnostic"] or r["verdict"] for r in failed), observations=digest(path))


def evidence(root, images, pin, mode):
    single = (root / "single.json").exists()
    require(single != (root / "summary.json").exists(), f"Choose exactly one summary: {root}")
    require(not single or mode in MODES, "Single configuration is diagnostic only")
    manifest = root / ("single.json" if single else "summary.json")
    data = read(manifest)
    framework = data["framework"]
    profile = data.get("profile", "default")
    require(profile in observe.PROFILES and ("profile" in data) == (profile != "default"), f"Wrong profile: {root}")
    require(data["reference"] == pin and framework in (observe.FRAMEWORK, FIVE), f"Wrong inputs: {root}")
    configs = (mode,) if single else MODES
    require({cfg for cfg in MODES if (root / cfg).exists()} == set(configs), "Ambiguous configuration set")
    rows, results, identities = {}, {}, {}
    for cfg in configs:
        folder = root / cfg
        identities[cfg] = build(folder, cfg, profile)
        rows[cfg], results[cfg] = transcript(folder, images, framework)
    expected = dict(reference=pin, framework=framework, results=results)
    if profile != "default":
        expected["profile"] = profile
    if not single:
        for artifact in ("novaclr.lib", "executable"):
            require(len({r[artifact] for r in identities.values()}) == 2, f"Repeated {artifact}")
        for artifact in ("cl.exe", "api.h", "host.c"):
            require(len({r[artifact] for r in identities.values()}) == 1, f"Mixed {artifact}")
        parity = all(equal(a, dict(b, abi_configuration=a["abi_configuration"]))
                     for a, b in zip(*rows.values(), strict=True))
        expected.update(parity=parity, matrix_passed=parity and all(not r["first_failure"] for r in results.values()))
    require(equal(data, expected), f"Summary disagrees with transcript: {root}")
    return rows, dict(expected, identities=identities, summary=digest(manifest))


def classify(old, new):
    a, b = old["verdict"], new["verdict"]
    if old["expected"] == "missing":
        return {("control", "control"): "control_stable", ("wrong_control", "control"): "control_recovered",
                ("control", "wrong_control"): "control_regressed",
                ("wrong_control", "wrong_control"): "control_still_wrong"}[a, b]
    if a == "match":
        return "match_stable" if b == "match" else "regressed"
    if b == "match":
        return "new_match"
    if a == b == "rejected":
        if any(old[k] != new[k] for k in DETAIL if k not in ("diagnostic", "steps")):
            return "rejection_moved"
        if any(old[k] != new[k] for k in ("diagnostic", "steps")):
            return "rejection_detail_changed"
        return "rejection_stable"
    return "other_unmatched"


def transitions(before, after, path):
    counts = Counter()
    with path.open("x", encoding="utf-8") as out:
        for old, new in zip(before, after, strict=True):
            key = {k: v for k, v in old.items() if k not in DETAIL}
            require(equal(key, {k: v for k, v in new.items() if k not in DETAIL}), "Changed request identity")
            kind = classify(old, new)
            counts[kind] += 1
            print(json.dumps(dict(key=key, change=kind, changed=[k for k in DETAIL if old[k] != new[k]],
                                  before={k: old[k] for k in DETAIL}, after={k: new[k] for k in DETAIL})), file=out)
    return dict(before=Counter(r["verdict"] for r in before), after=Counter(r["verdict"] for r in after),
                transitions=counts, rows=digest(path))


def run(args):
    root = args.reference.resolve()
    pin = args.reference_sha256.lower()
    images = reference(root, args.repo.resolve(), pin)
    cfg = args.configuration
    before, first = evidence(args.before.resolve(), images, pin, cfg)
    after, last = evidence(args.after.resolve(), images, pin, cfg)
    require(first["framework"] == last["framework"], "Cannot compare three and five framework images")
    require(digest(root / "reference.json") == pin, "Changed reference")
    out = args.output
    out.mkdir(parents=True)
    results = {}
    for name in (cfg,) if cfg else MODES:
        result = transitions(before[name], after[name], out / f"{name}.jsonl")
        results[name] = result
        print(name, "before", dict(result["before"]), "after", dict(result["after"]), dict(result["transitions"]))
    passed = cfg is None and last["matrix_passed"]
    write(out / "transition.json", dict(diagnostic_only=cfg is not None, registered_matrix_passed=passed,
                                        before=first, after=last, results=results))
    return 0 if passed else 1


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("reference", "before", "after", "output"):
        parser.add_argument(option, type=Path)
    parser.add_argument("--configuration", choices=MODES, help="Diagnostic slice only, never exits 0")
    parser.add_argument("--reference-sha256", default=BASELINE, help="Independent Microsoft reference digest")
    parser.add_argument("--repo", type=Path, default=HERE.parents[3])
    args = parser.parse_args()
    try:
        raise SystemExit(run(args))
    except (ValueError, TypeError, KeyError, OSError, IndexError, AttributeError) as failure:
        parser.error(str(failure))
