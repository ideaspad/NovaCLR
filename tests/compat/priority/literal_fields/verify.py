"""Compare literal field operations against .NET 10.0.14 without adding direct coverage."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import tempfile

HERE = Path(__file__).resolve().parent
COMMON = HERE.parent / "all_literals"
SHARED = runpy.run_path(str(COMMON / "verify.py"))
SURFACE = SHARED["SURFACE"]
INPUTS = SHARED["INPUTS"]
digest = SHARED["digest"]
run = SHARED["run"]
MODES = {"Load": 0x7E, "Addr": 0x7F, "Handle": 0xD0}
IMAGES = "9741f32e8e603e94645af62caaf0adbade0b910cedce6bfc681bd3e8b4827ce0"
EXCEPTION = "System.MissingFieldException"
FIELDS = 5577
SIZE = 96
BATCHES = range((FIELDS + SIZE - 1) // SIZE)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def prepare(out, pack):
    refs, _, _ = SURFACE["inputs"](pack.resolve())
    sources = [COMMON / "Generator.csproj", COMMON / "Inventory.cs", HERE / "Program.cs", HERE / "Emitter.cs"]
    for source in sources:
        shutil.copyfile(source, out / source.name)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SURFACE["SDK"], "rollForward": "disable"}}))
    (out / "NuGet.Config").write_text("<configuration><packageSources><clear /></packageSources></configuration>")
    run(out, "build", "dotnet", "build", "Generator.csproj", "-c", "Release", "--nologo", "-o", "app",
        "--configfile", "NuGet.Config", "-m:1", "-p:NuGetAudit=false")
    run(out, "reference", "dotnet", "--fx-version", SURFACE["VERSION"], "app/Generator.dll", refs)
    data = (out / "inventory.tsv").read_bytes().replace(b"\r\n", b"\n")
    require(hashlib.sha256(data).hexdigest() == SHARED["INVENTORY"], "literal inventory changed")
    # Pin complete images, including all external signatures, exception tables and the control method.
    files = sorted(out / f"{mode}{i:03}.dll" for mode in MODES for i in BATCHES)
    material = b"".join(hashlib.sha256(path.read_bytes()).digest() for path in files)
    require(hashlib.sha256(material).hexdigest() == IMAGES, "field fixture images changed")
    return {source.name: digest(out / source.name) for source in sources}


def vectors(batch, op, count, rows):
    require(len(rows) == count, batch + " oracle row count")
    cases, trace, passed = [], [], []
    caught = [str(x ^ 1) for x in INPUTS]
    for index, row in enumerate(rows):
        name, token, body, direct, caller = row.split("\t")
        read = 0x06000001 + 2 * index
        field = 0x0A000002 + index
        require((name, token) == (f"Read{index:03}", f"{read:08X}"), batch + " read method")
        code = bytes([op]) + field.to_bytes(4, "little") + bytes([0x26, 2, 0x2A])
        require(bytes.fromhex(body) == code, batch + " field instruction")
        require(direct.split(",") == [EXCEPTION] * len(INPUTS) and caller.split(",") == caught,
                batch + " exception result")
        method = f"F{index:03}"
        entry = f"{batch}::{method}"
        cases.append("\t".join([batch, method, *caught]))
        passed.append(f"PASS {entry} {len(INPUTS)}")
        sites = [f"{entry}\tIL_0001\t28\t{token}\t{entry}\t{read + 1:08X}"]
        # The tracer records calls and field access. ldtoken is checked in the method body above.
        if op != 0xD0:
            sites.append(f"{batch}::{name}\tIL_0000\t{op:02X}\t{field:08X}\t{entry}\t{token}")
        trace.extend(sites * len(INPUTS))
    control = f"{batch}::Control"
    cases.append("\t".join([batch, "Control", *map(str, INPUTS)]))
    trace.extend([f"{control}\tIL_0000\t7E\t0A000001\t{control}\t{0x06000001 + 2 * count:08X}"] * len(INPUTS))
    passed.append(f"PASS {control} {len(INPUTS)}")
    passed.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * len(INPUTS)} exceptions=0")
    return ("\n".join(cases) + "\n").encode("ascii"), trace, passed


def execute(out, hosts, mode, i):
    batch = f"{mode}{i:03}"
    count = min(SIZE, FIELDS - i * SIZE)
    dll = out / (batch + ".dll")
    oracle = out / (batch + ".oracle.tsv")
    image = digest(dll)
    reference = digest(oracle)
    cases, trace, passed = vectors(batch, MODES[mode], count, oracle.read_text(encoding="ascii").splitlines())
    vector = out / (batch + ".tsv")
    vector.write_bytes(cases)
    raw = out / (batch + ".raw.tsv")
    output = {}
    for label, host in hosts.items():
        result = run(out, batch + "." + label, host, dll.name, vector.name,
                     *([raw.name] if label == "native" else []), host=True)
        require(not result.returncode and not result.stderr and result.stdout.decode("ascii").splitlines() == passed,
                f"{batch} {label} mismatch in {out}")
        require(image == digest(dll) and vector.read_bytes() == cases and reference == digest(oracle),
                batch + " inputs changed")
        output[label] = hashlib.sha256(result.stdout).hexdigest()
    require(raw.read_text(encoding="ascii").splitlines() == trace, batch + " trace mismatch")
    return batch, {"count": count, "trace_rows": len(trace), "image": image, "oracle": reference,
                   "trace": digest(raw), "output": output, "vectors": digest(vector)}


def verify(args):
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    hashes = {key: digest(path) for key, path in hosts.items()}
    require(len(set(hashes.values())) == 2, "expected distinct traced and plain hosts")
    out = args.output.resolve() if args.output else Path(tempfile.mkdtemp(prefix="novaclr-literal-fields-"))
    if args.output:
        out.mkdir(parents=True)
    print("Field operation evidence", out, flush=True)
    for key, source in hosts.items():
        path = out / (key + ".exe")
        shutil.copyfile(source, path)
        require(digest(path) == hashes[key], "host changed during copy")
        hosts[key] = path
    sources = prepare(out, args.pack or SURFACE["default_pack"]())
    selection = sorted(set(args.batch)) if args.batch else list(BATCHES)
    jobs = [(mode, i) for i in selection for mode in MODES]
    results = {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for batch, stats in pool.map(lambda job: execute(out, hosts, *job), jobs):
            results[batch] = stats
            if len(results) % 15 == 0:
                print("Verified batches", len(results), "of", len(jobs), flush=True)
    require(hashes == {key: digest(path) for key, path in hosts.items()}, "copied host changed")
    fields = {mode: sum(results[f"{mode}{i:03}"]["count"] for i in selection) for mode in MODES}
    report = {"mode": "full" if selection == list(BATCHES) else "partial", "fields": fields, "hosts": hashes,
              "invocations_per_host": sum(fields.values()) * len(INPUTS),
              "positive_controls_per_host": len(jobs) * len(INPUTS), "direct_credits_added": 0,
              "trace_rows": sum(item["trace_rows"] for item in results.values()),
              "reference": SURFACE["VERSION"], "sdk": SURFACE["SDK"], "sources": sources,
              "pack_sha256": SURFACE["PACK_HASH"], "inventory_sha256_lf": SHARED["INVENTORY"],
              "images_sha256": IMAGES, "exception": EXCEPTION, "batches": results}
    (out / "summary.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf8")
    print(report["mode"], fields, "direct credits 0", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("native", "plain"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--pack", type=Path, help="Microsoft.NETCore.App.Ref/10.0.14")
    parser.add_argument("--output", type=Path, help="new directory to retain evidence")
    parser.add_argument("--batch", type=int, choices=BATCHES, action="append", help="select a zero-based batch")
    parser.add_argument("--jobs", type=int, choices=range(1, 9), default=1)
    verify(parser.parse_args())

