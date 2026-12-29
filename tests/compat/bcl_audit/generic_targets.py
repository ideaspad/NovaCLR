"""Map observed generic references to .NET 10 reference definitions.

Use the generic_contexts.py arguments. The NovaCLR evidence remains native
dispatch. The reference process only reads metadata and interface maps.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys

from generic_contexts import IMAGES, digest, replay, require
from generic_sites import priority


# The 171 ordered interface-map results for the 10.0.14 reference CoreLib.
# Pin overloads, receiver substitutions, defaults and method body digests.
REFERENCE = "66e9a9da987985fbbff6a7c7a81199d5d408da40d7c1801244d9fa9f95f3cfde"


def oracle(work, capture):
    work.mkdir()
    shutil.copyfile(Path(__file__).resolve().parents[1] / "generic_targets/Reference.cs", work / "Reference.cs")
    shutil.copyfile(priority.HERE.parent / "surface/Surface.csproj", work / "Surface.csproj")
    (work / "global.json").write_text(
        json.dumps({"sdk": {"version": priority.SDK, "rollForward": "disable"}}), encoding="utf-8")
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="utf-8")
    priority.invoke(work, "build", "Surface.csproj", "-m:1", "-c", "Release", "-o", "out",
                    "-p:Platform=AnyCPU", "-p:NuGetAudit=false", "--configfile", "NuGet.Config")
    lines = priority.invoke(work, "exec", "--fx-version", priority.PACK_VERSION, "out/Surface.dll",
                            capture / "Priority.dll", capture / "contexts.json", IMAGES["System.Private.CoreLib.dll"])
    return [json.loads(line) for line in lines.splitlines()]


def crosscheck(capture, reference):
    require(capture["status"] == "ORDERED_NATIVE_DISPATCH", "wrong execution source")
    slots, bodies, instances, rows = set(), set(), {}, []
    for site, target in zip(capture["contexts"], reference, strict=True):
        require(site["interface_slot"] == [target["module"], target["mvid"], target["slot"]],
                "interface definition mismatch")
        index = target["argument_index"]
        require(0 <= index < len(site["caller_arguments"]) and
                "System." + site["caller_arguments"][index] == target["receiver"],
                "constraint selects a different receiver")
        require(target["il_bytes"] > 0 and target["il_sha256"], "reference target missing IL")
        key = (*site["interface_slot"], tuple(site["type_arguments"]), tuple(site["method_arguments"]),
               target["receiver"])
        definition = (target["module"], target["mvid"], target["target"])
        require(instances.setdefault(key, definition) == definition, "conflicting closed interface maps")
        slots.add(tuple(site["interface_slot"]))
        bodies.add(definition)
        rows.append({"observed_native": site, "reference_definition": target})
    data = json.dumps(reference, sort_keys=True, separators=(",", ":")).encode()
    require(hashlib.sha256(data).hexdigest() == REFERENCE, "reference interface map changed")
    require((len(slots), len(instances)) == (capture["counts"]["interface_slots"],
                                            capture["counts"]["closed_references"]), "reference coverage drift")
    return dict(status="REFERENCE_MAP_ONLY", reference_method_defs=len(bodies),
                observed_counts=capture["counts"], contexts=rows)


def run(signed, hosts, runtime, caller, out):
    out = out.resolve()
    out.mkdir()
    capture = out / "capture"
    replay(signed, hosts, runtime, caller, capture)
    reference = oracle(out / "reference", capture)
    file = capture / "contexts.json"
    result = crosscheck(json.loads(file.read_bytes()), reference)
    result.update(contexts_sha256=digest(file), reference_sha256=REFERENCE)
    with (out / "targets.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(result, stream, indent=2)
        stream.write("\n")
    print(result["status"], "reference MethodDefs", result["reference_method_defs"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("signed", "hosts", "runtime", "caller", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    try:
        run(**vars(parser.parse_args()))
    except subprocess.CalledProcessError as exc:
        sys.exit(f"generic reference rejected: {exc.stdout}")
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        sys.exit(f"generic targets rejected: {exc}")
