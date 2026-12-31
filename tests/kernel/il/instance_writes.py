"""Compare instance, local field or constructor writes with .NET on identical assemblies."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent
CS = HERE.parent / "coverage/csharp"
sys.path.insert(0, str(CS))
from observe import FRAMEWORK, observe
from reference import FX, MODES, SDK, digest, oracle, require, write

OWNER = "Distribution.Recorder"
ENTRIES = ("Ordered", "Shared", "Generic", "Mixed", "NullableReceiver", "Virtual")


def reference(out, locals_only, constructors, interfaces):
    if interfaces:
        case = HERE / "InterfaceWrites.cs"
        owner = "Distribution.Sender"
        names = ("Ordered", "Shared", "Status", "Swapped", "Fault", "NullableReceiver")
    elif constructors:
        case = HERE / "ReceiverWrites.cs"
        owner = "Distribution.Receivers"
        names = ("Direct", "Branch", "Chain", "References", "Throw", "Preinitialized")
    elif locals_only:
        case = HERE / "LocalWrites.cs"
        owner = "Distribution.Parcels"
        names = ("Complete", "Partial", "Joint", "Nested", "Catch", "Different")
    else:
        case, owner, names = HERE / "InstanceWrites.cs", OWNER, ENTRIES
    dn = Path(shutil.which("dotnet")).resolve()
    csc = dn.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    pack = dn.parent / "packs/Microsoft.NETCore.App.Ref" / FX / "ref/net10.0"
    rsp = out / "references.rsp"
    rsp.write_text("".join(f'-r:"{p}"\n' for p in sorted(pack.glob("*.dll"))), encoding="utf-8")
    command = [dn, csc, "-noconfig", "-nostdlib", "-nologo", "-deterministic", "-warnaserror+",
               "-langversion:14", "@" + str(rsp)]
    subprocess.run([*command, "-out:Oracle.dll", CS / "Oracle.cs"], cwd=out, check=True, timeout=120)
    fx = dict(name="Microsoft.NETCore.App", version=FX)
    write(out / "Oracle.runtimeconfig.json",
          dict(runtimeOptions=dict(tfm="net10.0", framework=fx, rollForward="Disable")))
    images = {}
    values = {}
    for optimization in MODES:
        for variant in ("ORIGINAL", "REWRITE"):
            path = out / optimization / variant / "Gauge.dll"
            path.parent.mkdir(parents=True)
            opt = "-optimize+" if optimization == "Release" else "-optimize-"
            subprocess.run([*command, opt, "-target:library", "-unsafe+", "-define:" + variant,
                            "-out:" + str(path), case],
                           cwd=out, check=True, timeout=120)
            sha = digest(path)
            image = path.relative_to(out).as_posix()
            rows = images[image] = []
            for name, _, token, arg, value in oracle(dn, out, path, owner, names):
                require(type(value) is int and values.setdefault((name, arg), value) == value, name)
                if name in ("NullableReceiver", "Fault") and arg < 0:
                    require(value == 109, "Arguments must be evaluated before the null check")
                rows.append(dict(asm_hash=sha, image=image, entry=owner + "::" + name, argument=arg,
                                 expected=value, method_token=token))
    require(len({rows[0]["asm_hash"] for rows in images.values()}) == 4, "Repeated compiler image")
    write(out / "reference.json", dict(runtime=FX, executor="Microsoft .NET", images=images))
    return images


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--debug", type=Path, required=True)
    parser.add_argument("--release", type=Path, required=True)
    cohort = parser.add_mutually_exclusive_group()
    cohort.add_argument("--interfaces", action="store_true", help="Run the interface writer cohort")
    cohort.add_argument("--constructors", action="store_true", help="Run the value receiver cohort")
    cohort.add_argument("--locals", action="store_true", help="Run the local field cohort")
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True)
    images = reference(out, args.locals, args.constructors, args.interfaces)
    manifest = out / "reference.json"
    sha = digest(manifest)
    paths = {m: getattr(args, m.lower()).resolve() for m in MODES}
    require(len({digest(p / "lib/novaclr.lib") for p in paths.values()}) == 2, "Repeated installation")
    results = {}
    for mode in MODES:
        results[mode] = observe(out / mode / "host", out, images, paths[mode], mode, True)
        print(mode, results[mode]["counts"], flush=True)
    require(digest(manifest) == sha, "Changed reference")

    def transcript(mode):
        with (out / mode / "host/observations.jsonl").open(encoding="utf-8") as stream:
            for line in stream:
                row = json.loads(line)
                require(row.pop("abi_configuration") == mode, "Changed ABI configuration")
                yield row

    parity = all(a == b for a, b in zip(*(transcript(m) for m in MODES), strict=True))
    passed = parity and all(result["counts"] == {"match": 120} for result in results.values())
    write(out / "summary.json", dict(reference=sha, framework=FRAMEWORK, results=results,
                                     parity=parity, matrix_passed=passed))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
