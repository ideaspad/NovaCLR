"""Independent win-x64 surface experiment. Exit 3 = measured sample, incomplete coverage."""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import cases
import clients
from clients import digest, require, save


def load_inventory(args):
    sys.path.insert(0, str(args.root / "tests/kernel/inventory"))
    import collect as tools
    import gaps
    from paths import Graph
    keys, summary = gaps.inventory(args.inventory, [])
    tools.verify_runtime(args.runtime)
    refs = args.runtime.parents[2] / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    with (args.inventory / "images.csv").open(encoding="utf-8", newline="") as stream:
        pins = {row["file"]: row["sha256"] for row in csv.DictReader(stream) if row["role"] == "reference"}
    require({p.name: digest(p) for p in refs.glob("*.dll")} == pins, "wrong reference pack")
    rows = list(gaps.rows(args.inventory / "members.csv", gaps.MEMBERS))
    for row in rows:
        require(tools.case_key(tuple(row[k] for k in tools.KEY)) == row["case_id"], "member key drift")
    save(args.out / "global.json", {"sdk": {"version": tools.public.SDK, "rollForward": "disable"}})
    scan = args.physical
    if scan is None:
        scan = args.out / "physical.jsonl"
        tools.invoke_reader(args.out / "reader", (args.root / "tools/compat/bcl_audit/Scan.cs",
                            args.root / "tools/compat/surface/Signatures.cs"), args.runtime, scan)
    require(digest(scan) == "a9e110f854334214af53bb7b0d96fb3a9ae4acadec763ee6f0f6297dfa3d193d",
            "physical inventory drift")
    graph = Graph(scan)
    require(len(graph.modules) == 172 and len(graph.methods) == 137880, "wrong physical inventory")
    return rows, keys, graph, refs, summary, gaps


def generate(work, groups, runtime, refs, extra_refs=()):
    work.mkdir()
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    compiler = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    definitions = [
        f'    public static int {g["method"]}(int x) {g["expression"]}'
        if g["expression"].startswith("{")
        else f'    public static int {g["method"]}(int x) => {g["expression"]};'
        for g in groups
    ]
    code = "namespace Surface;\npublic static class Batch\n{\n" + "\n".join(definitions) + "\n}\n"
    requests = "".join(f'{g["method"]}\t{x}\n' for g in groups for x in g["values"])
    (work / "Surface.cs").write_text(code, encoding="utf-8")
    (work / "requests.tsv").write_text(requests, encoding="utf-8")
    shutil.copyfile(HERE / "Oracle.cs", work / "Oracle.cs")
    save(work / "Oracle.runtimeconfig.json", {"runtimeOptions": {
        "tfm": "net10.0", "rollForward": "Disable",
        "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}})
    common = [str(dotnet), str(compiler), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
              "-optimize+", "-deterministic+", "-warnaserror+"]
    surface_refs = ["-r:" + str(refs / "System.Runtime.dll")] + [
        "-r:" + str(refs / name) for name in extra_refs
    ]
    commands = [
        common + ["-target:library", *surface_refs, "-out:Surface.dll", "Surface.cs"],
        common + ["-target:exe"] + ["-r:" + str(p) for p in sorted(refs.glob("*.dll"))]
        + ["-out:Oracle.dll", "Oracle.cs"],
        [str(dotnet), "Oracle.dll"]]
    save(work / "commands.json", commands)
    for i, cmd in enumerate(commands):
        with (work / f"{i}.log").open("wb") as log:
            subprocess.run(cmd, cwd=work, stdout=log, stderr=subprocess.STDOUT, check=True, timeout=180)
    pins = {p.name: digest(p) for p in work.iterdir() if p.is_file()}
    pins.update(compiler=digest(compiler), host=digest(dotnet))
    save(work / "pins.json", pins)
    return pins


def bindings(work, groups, graph):
    calls = (work / "calls.jsonl").read_text(encoding="utf-8").splitlines()
    tokens = set()
    for g, line in zip(groups, calls, strict=True):
        wrapper = json.loads(line)
        require(wrapper["method"] == g["method"] and wrapper["token"] not in tokens, "wrapper mismatch")
        tokens.add(wrapper["token"])
        row = g["member"]
        targets = graph.find(row["assembly_identity"].split(",")[0], row["type"], row["kind"],
                             row["name"], row["signature"])
        sites = []
        for call in wrapper["calls"]:
            asm = call["assembly"]
            node = asm, f'{call["token"]:08X}'
            require(graph.modules[asm] == call["mvid"], "unexpected implementation MVID")
            if node in targets:
                target = graph.methods[node]
                sites.append(dict(**call, boundary=target[4], bytes=target[7]))
        g.update(wrapper=wrapper, sites=sites)
    save(work / "signatures.json", groups)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=HERE.parents[2])
    for flag in ("runtime", "source", "install", "inventory", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--physical", type=Path)
    sample = parser.add_mutually_exclusive_group()
    sample.add_argument("--extra", action="store_true")
    sample.add_argument("--numeric", action="store_true", help="disjoint numeric and enum extension")
    sample.add_argument("--values", action="store_true", help="disjoint deterministic value receivers")
    sample.add_argument("--core", action="store_true",
                        help="disjoint core BCL extension (atomics, spans, binary, type, structs, collections, vectors)")
    parser.add_argument("--config", choices=("Debug", "Release"), required=True)
    parser.add_argument("--profile", choices=clients.PROFILES, default="default")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--batch-size", type=int, default=128)
    args = parser.parse_args()
    for k, v in vars(args).items():
        if isinstance(v, Path):
            setattr(args, k, v.resolve())
    args.out.mkdir(parents=True)
    rows, keys, graph, refs, summary, gaps = load_inventory(args)
    extra = None
    if args.extra or args.numeric or args.values or args.core:
        import extras as extra
    extension = None
    extra_refs = ()
    extra_fx = ()
    if args.numeric:
        import numeric
        extension = numeric.numeric
    if args.values:
        import receivers
        extension = receivers.select
    if args.core:
        import core
        extension = core.select
        extra_refs = core.EXTRA_REFS
        extra_fx = core.EXTRA_FX
    groups = list(cases.groups(rows, extra, extension))
    work = args.out / "oracle"
    pins = generate(work, groups, args.runtime, refs, extra_refs=extra_refs)
    bindings(work, groups, graph)
    require(groups and all(len(g["sites"]) == 1 for g in groups),
            "expected one direct reference per wrapper, inspect oracle/signatures.json")
    save(args.out / "scripts.json", {p.name: digest(p) for p in HERE.iterdir()
                                     if p.suffix in (".py", ".cs", ".c", ".cpp")})
    results = clients.run(args.source, args.install, args.runtime, work / "Surface.dll",
                          work / "requests.tsv", args.out / "clients", args.config, jobs=args.jobs,
                          batch_size=args.batch_size, extra_fx=extra_fx, profile=args.profile)
    from compare import report
    data = report(args.out, groups, results, keys, summary, gaps, pins)
    print(json.dumps(data))
    return 1 if data["runs"].get("DIFFER") else 3


if __name__ == "__main__":
    sys.exit(main())
