"""Rebuild the pinned Windows x64 static denominators. See README.txt."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
TOOLS = ROOT / "tools/compat"
LOCKS = ROOT / "tests/compat"
KINDS = ("constructor", "method", "property", "event", "field")
KEY = ("assembly_identity", "type", "kind", "name", "signature")
protected = None
public = None
verify_runtime = None
_compat_root = None


def require(value, reason):
    if not value:
        raise ValueError(reason)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def member_key(identity, item, seen):
    key = (identity, item["type"], item["kind"], item["name"], item["signature"])
    require(key not in seen, f"duplicate declaration {key}")
    seen.add(key)
    return key


def write_csv(path, header, rows):
    with path.open("x", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(rows)


def _compat_files_present(root):
    tools = root / "tools/compat"
    locks = root / "tests/compat"
    required = (
        tools / "surface/run.py",
        tools / "coverage/protected.py",
        tools / "coverage/assign.py",
        tools / "bcl_audit/paths.py",
        locks / "surface/summary.json",
        locks / "coverage/protected.json",
        locks / "il/win-x64-10.0.14.json",
    )
    return all(path.is_file() for path in required)


def load_compat(root=ROOT):
    global TOOLS, LOCKS, protected, public, verify_runtime, _compat_root
    base = Path(root).resolve()
    tools = base / "tools/compat"
    locks = base / "tests/compat"
    require(
        _compat_files_present(base),
        f"missing compat support files under {tools} and {locks}; "
        "run from the repository, an R9+ SDK snapshot, or pass --root PATH",
    )
    for folder in ("bcl_audit", "coverage", "surface"):
        entry = str(tools / folder)
        if entry in sys.path:
            sys.path.remove(entry)
        sys.path.insert(0, entry)
    if _compat_root is not None and _compat_root != base:
        for name in ("protected", "run", "assign", "owners", "review",
                     "compare_runs", "paths", "baseline"):
            sys.modules.pop(name, None)
    import protected as protected_mod  # noqa: E402
    import run as public_mod  # noqa: E402
    from paths import verify_runtime as verify_runtime_fn  # noqa: E402

    TOOLS = tools
    LOCKS = locks
    protected = protected_mod
    public = public_mod
    verify_runtime = verify_runtime_fn
    _compat_root = base
    return public, protected, verify_runtime, tools, locks


if _compat_files_present(ROOT):
    load_compat(ROOT)


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def records(path):
    with path.open(encoding="utf-8") as source:
        for line in source:
            yield json.loads(line)


def write(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")


def invoke_reader(work, files, *args, tools=None):
    if public is None:
        load_compat(ROOT)
    tools_dir = tools or TOOLS
    work.mkdir()
    for source in files:
        shutil.copyfile(source, work / source.name)
    shutil.copyfile(tools_dir / "surface/Surface.csproj", work / "Surface.csproj")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    public.invoke(work, "build", "Surface.csproj", "-c", "Release", "-o", "out",
                  "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    return public.invoke(work, work / "out/Surface.dll", *args)


def read_inputs(work, out, runtime, root=None):
    compat_root = Path(root).resolve() if root is not None else ROOT
    if public is None or protected is None or verify_runtime is None or _compat_root != compat_root:
        load_compat(compat_root)
    refs = public.default_pack()
    dlls, reference_hashes, _ = public.inputs(refs)
    lock = verify_runtime(runtime)
    (work / "global.json").write_text(json.dumps(
        {"sdk": {"version": public.SDK, "rollForward": "disable"}}), encoding="utf-8")
    for module, name in ((public, "surface"), (protected, "coverage")):
        directory = work / name
        directory.mkdir()
        reader = module.build(directory)
        if module == public:
            measured = public.scan(directory, reader, refs, out / name)
            expected = read(LOCKS / "surface/summary.json")
        else:
            measured = protected.scan(directory, reader, out / name, refs)
            expected = read(LOCKS / "coverage/protected.json")
        require(measured == expected, f"static {name} evidence drift")
    il = json.loads(invoke_reader(work / "il", (TOOLS / "il/Inventory.cs", TOOLS / "il/Program.cs"),
                                  "--patch", public.VERSION, runtime, tools=TOOLS))
    require(il == lock, "implementation metadata or IL differs from pin")
    # Historical syntax comparisons are not a measurement of the new interpreter.
    del il["comparison"]
    del il["scan"]["il"]["outsideScalarMethods"]
    for op in il["scan"]["il"]["opCodes"].values():
        del op["inScalarDecoder"]
    write(out / "il.json", il)
    invoke_reader(work / "details", (TOOLS / "surface/Signatures.cs", HERE / "Boundaries.cs"),
                  dlls, runtime, out, tools=TOOLS)
    files = [("reference", name + ".dll", value) for name, value in reference_hashes.items()]
    files.extend(("implementation", path.name, digest(path))
                 for path in sorted(runtime.glob("*.dll"), key=lambda p: p.name))
    write_csv(out / "images.csv", ("role", "file", "sha256"), files)
    require(public.inputs(refs)[1] == reference_hashes, "references changed during inventory")
    verify_runtime(runtime)
    return il


def type_summary(out, tables):
    stats = {"reference": Counter(), "implementation": Counter()}
    types = {}
    for row in records(out / "types.jsonl"):
        counts = stats[row["role"]]
        counts["types"] += 1
        counts["methods"] += row["methods"]
        counts["interface_types"] += int(row["isInterface"])
        counts["interface_edges"] += len(row["interfaces"])
        counts["base_edges"] += int(bool(row["baseType"]))
        if row["role"] == "reference":
            key = row["assembly"], row["type"]
            require(key not in types, f"duplicate reference type: {key}")
            types[key] = row
    for name, table in (("types", "TypeDef"), ("methods", "MethodDef"),
                        ("interface_edges", "InterfaceImpl")):
        require(stats["implementation"][name] == tables[table], f"{table} drift")
    return stats, types


def case_key(key):
    return hashlib.sha256(json.dumps(key, separators=(",", ":")).encode()).hexdigest()


def declarations(out, types):
    seen, identities, locations = set(), {}, set()
    stats = {}
    for label, source in (("public", "surface/surface.jsonl"), ("protected", "coverage/protected.jsonl")):
        stats[label] = counts = Counter()
        for row in records(out / source):
            assembly = row["assembly"]
            if row["kind"] == "assembly":
                require(identities.setdefault(assembly, row["identity"]) == row["identity"],
                        "reference identity drift")
                continue
            if row["kind"] not in (*KINDS, "type"):
                continue
            owner = types[assembly, row["type"]]
            interface = owner["isInterface"]
            if row["kind"] == "type":
                counts["interface_types"] += int(interface)
                counts["interface_edges"] += len(owner["interfaces"])
                counts["base_edges"] += int(bool(owner["baseType"]))
                continue
            key = member_key(identities[assembly], row, seen)
            location = assembly, row["token"]
            require(location not in locations, f"duplicate declaration location: {location}")
            locations.add(location)
            counts["members"] += 1
            counts["interface_members"] += int(interface)
            counts[row["kind"]] += 1
            yield (*key, case_key(key), label, row["token"], int(interface), "NOT_RUN")
    total = len(seen)
    require(total == sum(row["members"] for row in stats.values()), "lost declaration")
    write(out / "declarations.json", dict(stats, unique=total, duplicate_keys=0, unverified=total))


def service_summary(out, scan):
    counts, keys, locations = Counter(), set(), set()
    for row in records(out / "services.jsonl"):
        location = row["assembly"], row["token"]
        require(location not in locations, f"duplicate service: {location}")
        locations.add(location)
        keys.add((row["identity"], row["type"], row["name"], row["signature"]))
        counts["internalCall"] += int(row["internalCall"])
        counts["pinvoke"] += int(row["pinvoke"])
        counts["qcall_imports"] += int(row["library"] == "QCall")
        counts["runtime"] += int(row["code"] == "Runtime")
        counts["native"] += int(row["code"] == "Native")
    for name, key in (("internalCall", "internalCallFlag"), ("pinvoke", "pInvokeFlag"),
                      ("runtime", "runtimeCode"), ("native", "nativeCode")):
        require(counts[name] == scan[key], f"{key} drift")
    return dict(counts, distinct_locations=len(locations), duplicate_signatures=len(locations) - len(keys))


def collect(work, out, runtime, root=None):
    out.mkdir()
    il = read_inputs(work, out, runtime, root=root)
    scan = il["scan"]
    types, reference = type_summary(out, scan["tables"])
    write_csv(out / "members.csv", (*KEY, "case_id", "scope", "token", "interface", "execution"),
              declarations(out, reference))
    codes = scan["il"]["opCodes"]
    prefixes = {name: op for name, op in codes.items() if name.endswith(".")}
    summary = {
        "sdk": public.SDK, "patch": il["patch"], "target": il["target"],
        "reference_sha256": public.PACK_HASH, "implementation_sha256": il["corpusSha256"],
        "corelib_sha256": il["coreLibSha256"], "managed": il["managedDlls"], "native": il["nativeDlls"],
        "metadata": types, "declarations": read(out / "declarations.json"),
        "services": service_summary(out, scan), "opcodes": len(codes), "observed_prefixes": prefixes,
        "instructions": scan["il"]["instructions"], "il_bodies": scan["il"]["bodies"],
        "execution": "NOT_RUN", "files": {path.relative_to(out).as_posix(): digest(path)
                                            for path in sorted(out.rglob("*")) if path.is_file()},
    }
    write(out / "summary.json", summary)
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", type=Path, required=True, help="win-x64 Microsoft.NETCore.App/10.0.14")
    parser.add_argument("--out", type=Path, required=True, help="new evidence directory")
    parser.add_argument("--root", type=Path, default=ROOT,
                        help="source root containing tools/compat and tests/compat")
    args = parser.parse_args()
    dest = args.out.resolve()
    require(not dest.exists(), "choose a new output directory")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as directory:
        work = Path(directory)
        result = collect(work, work / "report", args.runtime.resolve(), root=args.root.resolve())
        (work / "report").rename(dest)
    print(json.dumps(result, indent=2, sort_keys=True))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, ET.ParseError, subprocess.SubprocessError) as error:
        if getattr(error, "stdout", None):
            print(error.stdout, file=sys.stderr)
        sys.exit(f"Static evidence rejected: {error}")
