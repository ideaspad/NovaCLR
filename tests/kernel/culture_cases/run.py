"""TASK-079. Measure public culture calls separately from Microsoft satellite evidence."""
from collections import Counter, defaultdict
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "coverage/csharp"))
from observe import FRAMEWORK, observe
from reference import FX, MODES, SDK, digest, require, write

CONTEXTS = ("default", "explicit", "data", "ui", "both", "script")
CULTURES = ("zh", "zh-Hans", "fr")
SOURCES = ("MakeResources", "Labels", "Cases", "ThreadCases", "Oracle")
REFERENCES = ("Runtime", "Resources.Writer", "Console", "Threading", "Threading.Thread")


def run(folder, name, command):
    with (folder / (name + ".out")).open("xb") as out, (folder / (name + ".err")).open("xb") as err:
        result = subprocess.run(command, cwd=folder, stdout=out, stderr=err, timeout=90)
    write(folder / (name + ".json"), dict(command=list(map(str, command)), exit_code=result.returncode))
    result.check_returncode()


def build(root):
    dotnet = Path(shutil.which("dotnet")).resolve()
    pack = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    runtime = dotnet.parent / "shared/Microsoft.NETCore.App" / FX
    for file, wanted in FRAMEWORK.items():
        require(digest(runtime / file) == wanted, file)
    refs = {name: pack / f"System.{name}.dll" for name in REFERENCES}
    files = (dotnet, csc, *refs.values(), *(HERE / f"{s}.cs" for s in SOURCES))
    hashes = {str(p): digest(p) for p in files}
    config = dict(runtimeOptions=dict(tfm="net10.0", rollForward="Disable",
                                      framework=dict(name="Microsoft.NETCore.App", version=FX)))
    rows = []
    observations = {}
    for mode in MODES:
        folder = root / mode
        folder.mkdir()
        for name in SOURCES:
            shutil.copyfile(HERE / f"{name}.cs", folder / f"{name}.cs")
        common = [dotnet, csc, "/nologo", "/noconfig", "/nostdlib+", "/deterministic+", "/langversion:14",
                  "/warnaserror+", f"/r:{refs['Runtime']}", "/optimize+" if mode == "Release" else "/optimize-"]
        thread = [f"/r:{refs['Threading']}", f"/r:{refs['Threading.Thread']}"]

        run(folder, "writer", [*common, "/target:exe", f"/r:{refs['Resources.Writer']}",
                               "/out:MakeResources.dll", "MakeResources.cs"])
        write(folder / "MakeResources.runtimeconfig.json", config)
        run(folder, "generate", [dotnet, "MakeResources.dll"])
        run(folder, "labels", [*common, "/target:library", "/out:Labels.dll",
                               "/resource:Labels.resources,Labels.resources", "Labels.cs"])
        for culture in CULTURES:
            sub = folder / culture
            sub.mkdir()
            file = "Labels." + culture + ".resources"
            source = sub / "Satellite.cs"
            source.write_text(f'[assembly:System.Reflection.AssemblyCulture("{culture}")]\n', encoding="utf-8")
            run(folder, "satellite-" + culture, [*common, "/target:library", f"/resource:{file},{file}",
                f"/out:{culture}/Labels.resources.dll", f"{culture}/Satellite.cs"])
        run(folder, "cases", [*common, "/target:library", "/out:Cases.dll", "Cases.cs"])
        run(folder, "threads", [*common, *thread, "/target:library", "/out:ThreadCases.dll", "ThreadCases.cs"])
        run(folder, "oracle", [*common, *thread, "/target:exe", "/out:Oracle.dll", "/r:Cases.dll",
                               "/r:Labels.dll", "/r:ThreadCases.dll", f"/r:{refs['Console']}", "Oracle.cs"])
        write(folder / "Oracle.runtimeconfig.json", config)
        output = {}
        for scenario in CONTEXTS:
            run(folder, scenario, [dotnet, "Oracle.dll", scenario])
            output[scenario] = (folder / (scenario + ".out")).read_text(encoding="utf-8").splitlines()
        inputs = {p.relative_to(folder).as_posix(): digest(p) for p in folder.rglob("*.dll")}
        write(folder / "images.json", inputs)
        observations[mode] = validate(output)
        for scenario in ("default", "explicit"):
            for line in output[scenario]:
                values = line.split("\t")
                if values[0] != "entry":
                    continue
                _, image, name, arg, expected = values
                file = image + ".dll"
                rows.append(dict(image=mode + "/" + file, asm_hash=inputs[file], optimization=mode,
                                 scenario=scenario, sentinel=name == "Marker",
                                 entry=f"CultureProbe.{image}::{name}",
                                 argument=int(arg), expected=int(expected)))
    require(observations[MODES[0]] == observations[MODES[1]], "reference optimization drift")
    require(hashes == {str(p): digest(p) for p in files}, "input changed")
    data = dict(executor="Microsoft .NET", runtime=FX, sdk=SDK, inputs=hashes,
                observations=observations[MODES[0]], rows=rows)
    write(root / "reference.json", data)
    return data


def decode(text):
    require(text and len(text) % 4 == 0 and set(text) <= set("0123456789ABCDEF"), "UTF-16 shape")
    return bytes.fromhex(text).decode("utf-16-be", errors="surrogatepass")


def one(items, name):
    require(len(items[name]) == 1, f"expected one field {name}")
    return items[name][0]


def check_inventory(calls, scenario, data, ui):
    names = set()

    def add(method, inputs, owner="Cases"):
        names.update((owner, method, i) for i in inputs)

    if scenario == "default":
        add("Marker", (40, 41))
        add("DataName", range(-1, len(data)))
        add("UiName", range(-1, len(ui)))
        add("DataParent", range(5))
        add("UiParent", range(5))
        add("ReadOnly", range(2))
        add("Kind", range(2))
        add("Fill", (-1, 0, 1))
        add("FailMessage", (-1, 1))
    elif scenario == "explicit":
        add("Marker", (45, 46))
        add("Marker", (48, 49), "ThreadCases")
        add("Swap", range(4))
        add("RejectNull", range(2))
        add("FormattedException", range(2))
        add("Transfer", range(2), "ThreadCases")
    require(set(calls) == names, f"unexpected reference inventory for {scenario}")


def messages(fields):
    failures = fields["fill"]
    expected = {"-1": "startIndex", "1": "count"}
    require(len(failures) == 2 and {row[0] for row in failures} == set(expected), "bad range inputs")
    for row in failures:
        require(row[1:-1] == ["System.ArgumentOutOfRangeException", "80131502", expected[row[0]],
                              "1234", "3", "5"], "exception identity and effects")
    observers = fields["constructed"]
    require([row[:-1] for row in observers] == [["System.Threading.ThreadInterruptedException", "80131519"],
            ["System.OutOfMemoryException", "8007000E"]], "observer identity")
    return {name: [row[:-1] + [decode(row[-1])] for row in fields[name]] for name in ("constructed", "fill")}


def validate(output):
    summary = {}
    for scenario in CONTEXTS:
        fields = defaultdict(list)
        for line in output[scenario]:
            name, *data = line.split("\t")
            fields[name].append(data)
        runtime, label, data, ui = one(fields, "version")
        require((runtime, label) == (FX, scenario), "wrong process")
        prior = decode(one(fields, "initial")[0])
        require(one(fields, "restored") == [data, ui, one(fields, "initial")[0]], "not restored")
        item = dict(data=data, ui=ui, prior=prior, calls=fields["entry"])
        summary[scenario] = item
        calls = {(image, name, int(arg)): int(value) for image, name, arg, value in fields["entry"]}
        require(len(calls) == len(fields["entry"]), "duplicate reference row")
        check_inventory(calls, scenario, data, ui)
        item["satellites"] = sorted(fields["satellite"])
        loaded = {culture for culture, name in item["satellites"]}
        require(len(loaded) == len(item["satellites"]) and loaded <= set(CULTURES), "unexpected satellite")
        if scenario == "explicit":
            require(loaded == set(CULTURES), "warm satellites")
            require([row[:3] for row in fields["warm"]] == [
                ["zh-CN", "zh-Hans", "via-zh"], ["fr-CA", "fr", "via-fr"], ["de-AT", "invariant", "via-"],
                ["fr-CA", "fr", "via-fr"], ["zh-CN", "zh-Hans", "via-zh"]], "warm lookup order")
            item["warm"] = fields["warm"]
            for i in (0, 1, 2, 3):
                require(calls["Cases", "Swap", i] == 60 - 3 * i, "wrong scope restoration")
            for i in (0, 1):
                require(calls["Cases", "RejectNull", i] == 3, "null setter")
                require(calls["Cases", "FormattedException", i] == i, "live formatting")
                # The captured worker may have the same names as system defaults.
                bits = calls["ThreadCases", "Transfer", i]
                require((bits & ~8) == (1015 if i == 0 else 497) and (not i or bits & 8), "thread flow")
            continue
        chains = {}
        for kind in ("data", "ui"):
            chain = [row[1:] for row in fields["culture"] if row[0] == kind]
            require(chain and chain[-1][1:] == ["", "True", "False", "", "True", "True"], "root parent")
            for j, row in enumerate(chain):
                require(int(row[0]) == j and row[4] == chain[min(j + 1, len(chain) - 1)][1], "parent order")
            chains[kind] = chain

        def initial(key):
            return chains[key][0][1]

        require(initial("data") == ("fr-CA" if scenario in ("data", "both") else data), "current culture")
        target = {"ui": "fr-CA", "both": "de-AT", "script": "zh-CN"}.get(scenario, ui)
        require(initial("ui") == target, "current UI culture")
        origin, fallback, by_data = one(fields, "resource")

        def expected(kind):
            return next((row[1] for row in chains[kind] if row[1] in CULTURES), "invariant")

        inherited = next((row[1] for row in chains["ui"] if row[1] in ("fr", "zh")), "")
        require(origin == expected("ui") and fallback == "via-" + inherited and by_data == expected("data"),
                "resource origin")
        if scenario == "script":
            require([row[1] for row in chains["ui"]] == ["zh-CN", "zh-Hans", "zh", ""], "Chinese fallback")
            require([row[2] for row in chains["ui"]] == ["True", "False", "False", "True"], "parent mutation")
        required = {origin, inherited, by_data} - {"", "invariant"}
        require(required <= loaded, "selected value without satellite")
        existing = decode(one(fields, "existing")[0])
        if scenario in ("default", "ui", "script"):
            require(prior == existing, "UI culture affected the pinned formatted text")
        else:
            require("12,5" in existing, "French formatting")
        item.update(chains=chains, identity=one(fields, "identity")[0], existing=existing, messages=messages(fields),
                    resources=dict(origin=origin, inherited=fallback, by_data=by_data))
        if scenario == "default":
            for arg in (-1, 0, 1):
                require(calls["Cases", "Fill", arg] == (123435 if arg else 1477), "fill effects")
        else:
            require(not calls, "non-default ambient scope registered for ABI")
    return summary


def compare_installs(root, ref, prefixes, rows):
    require(len({digest(p / "lib/novaclr.lib") for p in prefixes.values()}) == 2, "repeated install")
    by_scenario = {}
    ok = True
    for scenario in ("default", "explicit"):
        target = root / scenario
        target.mkdir()
        images = defaultdict(list)
        for row in rows:
            if row["scenario"] == scenario:
                images[row["image"]].append(row)
        results = {}
        transcripts = []
        for mode in MODES:
            results[mode] = observe(target / mode, ref, images, prefixes[mode], mode, True)
            events = []
            for line in (target / mode / "observations.jsonl").read_text(encoding="utf-8").splitlines():
                event = json.loads(line)
                require(event.pop("abi_configuration") == mode, "host configuration")
                events.append(event)
            require(len(events) == sum(map(len, images.values())), "missing result")
            transcripts.append(events)
            stats = results[mode]
            stats["markers"] = dict(Counter(e["verdict"] for e in events if e["sentinel"]))
            stats["probes"] = dict(Counter(e["verdict"] for e in events if not e["sentinel"]))
            stats["clean_refusals"] = sum(
                e["code"] != 0 and (e["phase"], e["steps"], e["effects"], e["health"], e["disposition"])
                == (8, 0, 0, 1, 1) for e in events)
            print(scenario, mode, "markers", stats["markers"], "probes", stats["probes"],
                  "clean refusals", stats["clean_refusals"], flush=True)
        parity = transcripts[0] == transcripts[1]
        passed = parity and all(result["first_failure"] is None for result in results.values())
        by_scenario[scenario] = dict(results=results, parity=parity, passed=passed)
        ok &= passed
    write(root / "summary.json", dict(executor="NovaCLR", framework=FRAMEWORK,
                                      reference=digest(ref / "reference.json"),
                                      results=by_scenario, matrix_passed=ok))
    return 0 if ok else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", type=Path)
    parser.add_argument("--release", type=Path)
    args = parser.parse_args()
    require(bool(args.debug) == bool(args.release), "both installs required")
    root = args.output.resolve()
    ref = root / "reference"
    root.mkdir(parents=True)
    ref.mkdir()
    data = build(ref)
    print("Microsoft .NET", FX, len(data["rows"]), "rows", flush=True)
    if not args.debug:
        return 0
    prefixes = {mode: getattr(args, mode.lower()).resolve() for mode in MODES}
    return compare_installs(root, ref, prefixes, data["rows"])


if __name__ == "__main__":
    raise SystemExit(main())
