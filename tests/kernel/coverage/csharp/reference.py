"""Build the TEST-050 inputs and Microsoft-only observations in a fresh directory."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
INPUTS = (0, 1, -1, -(2**31), 2**31 - 1)
MODES = ("Debug", "Release")
SDK, FX = "10.0.403", "10.0.14"
EARLY = ("1", "2", "3", "4", "5", "6", "7", "7.1", "7.2")
HISTORY = ("7.3", "8.0", "9.0", "10.0", "11.0", "12.0", "13.0", "14.0")
VARIANTS = ("original", "renamed", "changed", "combined")
EXTRA = {"MixedCases": 10, "Cs14Cases": 18, "CSharp14Matrix": 17,
         "CSharp14StructAssign": 1, "CSharp14NextMatrix": 17}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(ok, message):
    if not ok:
        raise ValueError(message)


def write(path, obj):
    with path.open("x", encoding="utf-8") as f:
        json.dump(obj, f, indent=2)
        f.write("\n")


def helper(path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def check(rows):
    """Reject missing cells, duplicate requests, changed controls and optimization drift."""
    counts = Counter()
    parity = {}
    images = {}
    for row in rows:
        group, config = row["group"], row["optimization"]
        control = row["expected"] == "missing"
        counts[group, config, control] += 1
        key = group, row["entry"], row["argument"]
        pair = parity.setdefault(key, {})
        require(config not in pair, f"Duplicate {key} {config}")
        pair[config] = row["expected"]
        image = row["image"], row["asm_hash"]
        require(images.setdefault((group, config), image) == image, f"Split image {group}")
        token = row["method_token"]
        require(token is None if control else 0x06000000 < token <= 0x06ffffff, key)
    wanted = Counter()
    for config in MODES:
        for group in VARIANTS:
            wanted[group, config, False] = 17
            if group in ("renamed", "combined"):
                wanted[group, config, True] = 17
        for i, version in enumerate(EARLY):
            wanted[version, config, False] = (i + 1) * len(INPUTS)
        for i, version in enumerate(HISTORY):
            wanted[version, config, False] = 6 + 2 * i + (i >= 2)
            wanted[version, config, True] = 1
        for group, methods in EXTRA.items():
            wanted[group, config, False] = methods * len(INPUTS)
    require(counts == wanted, f"Missing {wanted-counts}, extra {counts-wanted}")
    require(len({h for _, h in images.values()}) == len(images), "Reused compiler output")
    for key, values in parity.items():
        require(set(values) == set(MODES) and len(set(values.values())) == 1, key)
    # Freeze the semantic denominator independently of build paths, DLL hashes and host order.
    keys = ("group", "feature", "version", "optimization", "entry", "method_token", "argument", "expected")
    lines = sorted(json.dumps([row[k] for k in keys]) for row in rows)
    actual = hashlib.sha256("\n".join(lines).encode()).hexdigest()
    require(actual == "7ba54cc99a04edfc738eafc8bff19f9f1fd6eaf2facd41e153ede005953bd04f",
            f"Review the changed TEST-050 inventory and independent expectations: {actual}")


def cells(root, path, group, version, mode, owner, cases):
    image, sha = path.relative_to(root).as_posix(), digest(path)
    for feature, name, token, argument, expected in cases:
        yield dict(group=group, feature=feature, version=version, optimization=mode,
                   image=image, asm_hash=sha, entry=f"{owner}::{name}", method_token=token,
                   argument=argument, expected=expected)


def sdk_controls(src, out):
    subprocess.run([sys.executable, "-B", src / "csharp14/verify.py", out / "controls"],
                   check=True, timeout=600)
    controls = json.loads((out / "controls/reference.json").read_text(encoding="utf-8"))
    require(controls["compiler_ref_pack"] == FX and controls["sdk"] == SDK
            and controls["file_app"] == 70 and len(controls["csharp13"]) == 9, "SDK controls")


def variants(src, out):
    work = out / "variants"
    work.mkdir()
    sdk, matrix = helper(src / "language_variants/reference.py").generate(work)
    require(sdk == SDK, sdk)
    rows = []
    for (mode, variant), entries in matrix.items():
        cases = [(old, name, token, None, value) for old, (name, token, value) in entries.items()]
        cases.extend((old, old, None, None, "missing") for old in entries if old != entries[old][0])
        path = work / variant / mode / "CSharp14.dll"
        rows.extend(cells(out, path, variant, "14", mode, "Language14", cases))
    return rows


def history(src, out):
    work = out / "history"
    work.mkdir()
    build, matrix = helper(src / "language_history/reference.py").generate(work)
    require(build["sdk"] == SDK and build["reference_pack"] == FX, build)
    rows = []
    for (version, mode), (report, tokens) in matrix.items():
        cases = [(k, k, tokens[k], None, v) for k, v in report["results"].items()]
        cases.append(("MissingHistory", "MissingHistory", None, None, "missing"))
        path = work / version / mode / "History.dll"
        rows.extend(cells(out, path, version, version, mode, "Language14", cases))
    return rows


def oracle(dotnet, out, path, owner, names):
    before = digest(path)
    raw = path.with_suffix(".tsv")
    with raw.open("xb") as stream:
        subprocess.run([dotnet, "--fx-version", FX, out / "Oracle.dll", path, owner],
                       stdout=stream, cwd=path.parent, check=True, timeout=120)
    runtime, *lines = raw.read_text(encoding="utf-8").splitlines()
    require(runtime == FX and digest(path) == before, path)
    seen = set()
    for line in lines:
        name, token, arg, value = line.split("\t")
        key = name, int(arg)
        require(key not in seen, key)
        seen.add(key)
        yield name, name, int(token), int(arg), value if value.startswith("throws:") else int(value)
    require(seen == {(m, x) for m in names for x in INPUTS}, f"Entry inventory {path}")


def additional(src, out):
    dotnet = Path(shutil.which("dotnet")).resolve()
    compiler = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    rsp = out / "references.rsp"
    rsp.write_text("".join(f'-r:"{p}"\n' for p in sorted(pack.glob("*.dll"))), encoding="utf-8")
    command = [dotnet, compiler, "-noconfig", "-nostdlib", "-nologo", "-deterministic",
               "-utf8output", "-preferreduilang:en-US", "@" + str(rsp)]
    subprocess.run([*command, "-langversion:14", "-out:Oracle.dll", HERE / "Oracle.cs"],
                   cwd=out, check=True, timeout=120)
    framework = dict(name="Microsoft.NETCore.App", version=FX)
    write(out / "Oracle.runtimeconfig.json",
          dict(runtimeOptions=dict(tfm="net10.0", framework=framework, rollForward="Disable")))
    early = helper(src / "language_history/early/verify_early.py")
    require(early.LANGUAGES == EARLY and early.INPUTS == INPUTS, "Early ladder changed")
    groups, downgrades, rows = {}, {}, []
    for line in (HERE / "features.txt").read_text(encoding="utf-8").splitlines():
        source, owner, name = line.split()
        groups.setdefault((source, owner), []).append(name)
    require({t: len(m) for (_, t), m in groups.items()} == EXTRA, "Extra source inventory")
    for i, version in enumerate(EARLY):
        names = ["V" + v.replace(".", "") for v in EARLY[:i + 1]]
        if i:
            downgrades[version] = early.check_previous(command, out / "early", version, names)
        groups["language_history/early/Earlier.cs", version] = names
    write(out / "early/downgrades.json", downgrades)
    for (source, group), names in groups.items():
        old = group in EARLY
        version, owner = (group, "Earlier") if old else ("14", group)
        options = ["-define:" + ",".join(names)] if old else []
        if group.startswith("CSharp14"):
            options.append("-nullable:enable")
        for mode in MODES:
            folder = out / ("early" if old else "extra") / group / mode
            folder.mkdir(parents=True)
            path = folder / (owner + ".dll")
            flag = "-optimize+" if mode == "Release" else "-optimize-"
            with (folder / "compiler.log").open("xb") as log:
                subprocess.run([*command, "-target:library", "-out:" + path.name, flag,
                                "-langversion:" + version, *options, src / source],
                               cwd=folder, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=120)
            cases = list(oracle(dotnet, out, path, owner, names))
            if old:
                for name, _, _, x, value in cases:
                    require(value == early.expected(x)[names.index(name)], (name, x, value))
            rows.extend(cells(out, path, group, version, mode, owner, cases))
    return rows


def build(repo, out):
    out.mkdir(parents=True)
    src = repo / "tests/compat"
    sources = [p for directory in ("csharp14", "language_history", "language_variants",
                                  "priority/combinations", "csharp14_matrix", "csharp14_next")
               for p in (src / directory).rglob("*") if p.suffix in (".cs", ".csproj", ".tsv", ".py")
               and not {"obj", "bin"}.intersection(p.parts)]
    inventory = {p.relative_to(src).as_posix(): digest(p) for p in sorted(sources)}
    with ThreadPoolExecutor(max_workers=3) as pool:
        tasks = [pool.submit(fn, src, out) for fn in (additional, variants, history, sdk_controls)]
        extra, base, ladder, _ = (task.result() for task in tasks)
    reports = [out / "controls/reference.json"]
    reports.extend((out / "history").glob("*/*/reference.json"))
    reports.extend((out / "variants").glob("*/*/reference.json"))
    require(len(reports) == 25, "Missing or duplicate Microsoft observations")
    for path in reports:
        report = json.loads(path.read_text(encoding="utf-8"))
        require(report["runtime"] == ".NET " + FX and report["architecture"] == "X64", path)
    rows = base + ladder + extra
    check(rows)
    require(all(digest(src / p) == sha for p, sha in inventory.items()), "Inputs changed")
    write(out / "reference.json", dict(executor="Microsoft .NET", sdk=SDK, runtime=FX, rows=rows,
                                      sources=inventory, features=digest(HERE / "features.txt"),
                                      oracle=digest(HERE / "Oracle.cs"), builder=digest(Path(__file__))))
    print(f"Microsoft .NET reference and resolution controls: {len(rows)} requests", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--repo", type=Path, default=HERE.parents[3])
    args = parser.parse_args()
    build(args.repo.resolve(), args.output.resolve())
