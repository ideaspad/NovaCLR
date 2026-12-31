"""Read-only inspection of trusted local SDK inputs. No approval or release path."""
import argparse
import csv
import hashlib
import io
import json
from pathlib import Path, PureWindowsPath
import re
import runpy
import struct
import subprocess
import sys
import uuid
from zipfile import BadZipFile, ZipFile

INVENTORIES = {
    "R3": "111ff878c8a2ffed0f1ef5af9a5fae8485c2e29d5f8ee0827caa3570588eb50e",
    "R4": "60e349b715220c1124ad3ffa3a6ae1b652e5f538b7e6f02a2123accf4643aebf",
    "R7": "b5ef3e578907582c21ee886ba4db288bd286fc99ac5a96d88e3fc2f8724214b2",
}
STATES = {
    "049.members": "No complete per-member differential including inherited and forwarded targets",
    "053.inputs": "No independently sealed revision, toolchain, options and full cross-target matrix",
    "053.upstream": "No complete upstream suite with reviewed differences",
    "053.application": "Missing approved real application and interpreter and AOT call traces",
    "053.deployment": "No clean machine deployment, compatibility matrix or complete access review",
    "053.symbols": "No complete package-bound archived symbols and independent symbolication replay",
    "053.safety": "Missing independent trust boundary, path exposure and diagnostic review",
    "053.licenses": "Local snapshot only, current notices describe a different package, scope not approved",
    "053.performance": "Missing matched workloads, statistics, footprint and budgets",
    "053.rollback": "No approved previous release, real host recovery or external-state verification",
    "053.approval": "No target-scoped authorization, change and difference review",
}


def check(value, reason):
    if not value:
        raise ValueError(reason)


def resolve_inventory(stage, override=None):
    check(re.fullmatch(r"R[1-9][0-9]*", stage), "invalid stage")
    pinned = INVENTORIES.get(stage)
    if override:
        listing = override.lower()
        if pinned is not None:
            check(listing == pinned, f"unreviewed member list for {stage}")
        return listing
    check(pinned, f"unreviewed member list for {stage}")
    return pinned


def sha(data):
    return hashlib.sha256(data).hexdigest()


def save(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf8")


def checksums(files, prefix=""):
    return "".join(f"{sha(files[p])}  {p[len(prefix):]}\n" for p in sorted(files)
                   if p != "SHA256SUMS.txt" and p.startswith(prefix)).encode()


def package(data, stage, pin, paths, root, match_root_notices=True):
    check(sha(data) == pin.lower(), "wrong ZIP digest")
    with ZipFile(io.BytesIO(data)) as z:
        names = z.namelist()
        check(len(names) == len(set(p.casefold() for p in names)), "duplicate Windows path")
        for entry in z.infolist():
            p = entry.filename
            check(entry.orig_filename == p and re.fullmatch(r"[A-Za-z0-9_./-]+", p) and
                  all(part and not part.endswith(".") and not PureWindowsPath(part).is_reserved()
                      for part in p.split("/")), "invalid ZIP path")
            check(not p.lower().endswith((".dll", ".obj", ".pdb", ".nupkg", ".zip")) and
                  (not p.lower().endswith((".exe", ".lib")) or
                   re.fullmatch(r"(Debug|Release)/(bin/ncr_aot\.exe|lib/novaclr\.lib)", p)),
                  "unexpected binary")
        check(paths and sha("\n".join(sorted(names)).encode()) == paths.lower(), "unreviewed member list")
        files = {p: z.read(p) for p in names}
    check(files["SHA256SUMS.txt"] == checksums(files), "payload manifest mismatch")
    check(files[f"{stage}-SHA256SUMS.txt"] == checksums(files, "sources/"), "source manifest mismatch")
    for p in ("LICENSE", "THIRD_PARTY_NOTICES.txt"):
        if match_root_notices:
            check(files[p] == files["sources/" + p] == (root / p).read_bytes(), "wrong notice " + p)
        else:
            check(files[p] == files["sources/" + p] and files[p], "wrong notice " + p)
    for cfg in ("Debug", "Release"):
        check(files[cfg + "/include/novaclr/api.h"] == files["sources/include/novaclr/api.h"], "wrong header")
        check(files[cfg + "/lib/novaclr.lib"].startswith(b"!<arch>\n"), "missing archive")
    check(b"Unpublished" in files["README.md"], "missing local scope")
    return files


def disposition(name):
    if name.startswith("Debug/"):
        return "INTERNAL_DEBUG_ONLY"
    if name.endswith(("LICENSE", "THIRD_PARTY_NOTICES.txt")):
        return "RETAIN_AND_REVIEW"
    if name.startswith(("sources/src/", "sources/tools/", "Release/share/")):
        return "INTERNAL_IMPLEMENTATION"
    if name.endswith(("novaclr.lib", "ncr_aot.exe")):
        return "BINARY_REVIEW_REQUIRED"
    if name.startswith("Release/lib/cmake/") and "Targets" in name:
        return "GENERATED_CONFIG_REVIEW"
    if name.startswith("sources/tests/") or name.startswith("sources/docs/"):
        return "LOCAL_FIXTURE"
    return "PROJECT_MATERIAL_REVIEW"


def pdb_info(data):
    # MSF 7.00, stream 1 header. Read only the identity, not symbol names.
    check(data.startswith(b"Microsoft C/C++ MSF 7.00\r\n\x1aDS\0\0\0"), "bad PDB signature")
    block, _, blocks, size, _, page = struct.unpack_from("<6I", data, 32)
    check(block in (512, 1024, 2048, 4096) and blocks * block == len(data), "bad PDB block size")
    count = (size + block - 1) // block
    check(0 < count <= block // 4, "bad PDB directory")
    indices = struct.unpack_from(f"<{count}I", data, block * page)
    directory = b"".join(data[i*block:(i+1)*block] for i in indices)[:size]
    total, first, second = struct.unpack_from("<3I", directory)
    check(total >= 2 and 28 <= second <= len(data), "missing PDB info")
    offset = 4 + total * 4 + (0 if first == 0xFFFFFFFF else (first + block - 1) // block * 4)
    info = struct.unpack_from("<I", directory, offset)[0] * block
    age, guid = struct.unpack_from("<I16s", data, info + 8)
    return str(uuid.UUID(bytes_le=guid)), age


def symbols(files, directory, work):
    output = {}
    for name, data in files.items():
        if not name.endswith((".exe", ".lib")):
            continue
        config = name.split("/")[0]
        exe = name.endswith(".exe")
        # RSDS in the linked image, LF_TYPESERVER2 in MSVC archive objects.
        tag = b"RSDS" if exe else b"\x15\x15"
        pattern = re.escape(tag) + rb"(.{16})(.{4})([^\0\r\n]{1,1024}\.pdb)\0"
        records = [(str(uuid.UUID(bytes_le=m[1])), int.from_bytes(m[2], "little"),
                    PureWindowsPath(m[3].decode("utf8", "replace")).name)
                   for m in re.finditer(pattern, data, re.S | re.I)]
        row = dict(sha256=sha(data), references=len(records), status="NO_DEBUG_REFERENCE",
                   local_path_markers=len(re.findall(rb"[A-Za-z]:[\\/]Users[\\/]", data, re.I)))
        output[name] = row
        if exe:
            target = work / (config + "-ncr_aot.exe")
            target.write_bytes(data)
            dump = subprocess.run(["dumpbin.exe", "/nologo", "/dependents", target], cwd=work,
                                  capture_output=True, check=True, timeout=120)
            (work / (config + "-imports.txt")).write_bytes(dump.stdout)
            row["imports"] = sorted(s.strip() for s in dump.stdout.decode("utf8", "replace").splitlines()
                                    if s.strip().lower().endswith(".dll"))
            check(row["imports"], "missing imported libraries")
        if not records:
            continue
        row["expected"] = sorted(set(records))
        row["status"] = "PDB_ABSENT"
        relative = "ncr_aot.pdb" if exe else "CMakeFiles/novaclr.dir/novaclr.pdb"
        if not directory or not (directory / ("build-" + config) / relative).is_file():
            continue
        data = (directory / ("build-" + config) / relative).read_bytes()
        guid, age = pdb_info(data)
        # A compiler type server is updated while objects are produced. Report
        # differing ages explicitly and never certify these as an exact match.
        exact = all(g == guid and a == age and n == Path(relative).name for g, a, n in records)
        check(all(g == guid and a <= age and n == Path(relative).name for g, a, n in records),
              "incompatible PDB reference")
        check(not exe or exact, "linked PDB age mismatch")
        (work / (sha(data) + ".pdb")).write_bytes(data)
        row.update(status="REFERENCE_MATCH" if exact else "COMPILER_AGE_REVIEW", guid=guid,
                   age=age, private_pdb_sha256=sha(data))
    return output


def rollback(args, data, older):
    # Explicitly selected, trusted test source outside both ZIPs. Invoke the
    # generic host fixture without modifying its older pinned CLI matrix.
    tool = runpy.run_path(str(args.rollback_tool))
    directory = args.out / "drill"
    directory.mkdir()
    packages = directory / "archives"
    packages.mkdir()
    old, new = int(args.prior_stage[1:]), int(args.stage[1:])
    check(3 <= old < new, "expected prior R3+ SDK")
    for stage, content in ((args.stage, data), (args.prior_stage, older)):
        (packages / f"NovaCLR-{stage}-win-x64-msvc.zip").write_bytes(content)
    for cfg in ("Debug", "Release"):
        target = directory / cfg
        target.mkdir()
        options = argparse.Namespace(configuration=cfg, cases=args.cases, framework=args.framework,
                                     packages=packages)
        activate = tool["activate"]
        baseline = activate(target, options, "baseline", old, args.prior_sha256, "none")
        candidate = activate(target, options, "candidate", new, args.sha256, baseline["generation"])
        restored = activate(target, options, "restored", old, args.prior_sha256, candidate["generation"])
        for key in ("package", "library", "header", "lines", "inputs", "imports"):
            check(baseline[key] == restored[key], f"rollback drift in {key}")
        for key in ("host", "generation"):
            check(len({r[key] for r in (baseline, candidate, restored)}) == 3, f"reused {key}")
        save(args.out / f"rollback-{cfg}.json",
             dict(baseline=baseline, candidate=candidate, restored=restored,
                  host=sha(args.rollback_tool.with_name("host.c").read_bytes()),
                  driver=sha(args.rollback_tool.read_bytes())))


def verify_performance(source, files, root):
    report_path = source / "matrix.json" if source.is_dir() else source
    check(report_path.is_file(), "missing performance matrix.json")
    raw = report_path.read_bytes()
    cost_dir = str(root / "tests/kernel/cost")
    if cost_dir not in sys.path:
        sys.path.insert(0, cost_dir)
    import matrix
    data = json.loads(raw)
    summary = matrix.verify(data)
    artifacts = data["artifacts"]
    check(artifacts["win_x64_novaclr_lib"]["sha256"] == sha(files["Release/lib/novaclr.lib"]),
          "performance report library mismatch")
    check(artifacts["api_h"]["sha256"] == sha(files["Release/include/novaclr/api.h"]),
          "performance report header mismatch")
    if "Release/bin/ncr_aot.exe" in files:
        check(artifacts["win_x64_ncr_aot_exe"]["sha256"] == sha(files["Release/bin/ncr_aot.exe"]),
              "performance report aot tool mismatch")
    return {
        "schema": data["schema"],
        "suite": data["suite"],
        "report_sha256": sha(raw),
        "budgets_approved": False,
        "host": data["host"],
        "revision": data["revision"],
        "artifacts": artifacts,
        "summary": summary,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("root", "zip", "out", "symbols", "prior", "inventory", "rollback-tool",
                 "cases", "framework", "performance"):
        parser.add_argument("--" + name, type=lambda p: Path(p).resolve(), required=name in ("root", "zip", "out"))
    parser.add_argument("--stage", required=True)
    parser.add_argument("--sha256", required=True, type=str.lower)
    parser.add_argument("--members-sha256", type=str.lower)
    parser.add_argument("--prior-sha256", type=str.lower)
    parser.add_argument("--prior-stage", default="R3")
    parser.add_argument("--prior-members-sha256", type=str.lower)
    args = parser.parse_args()
    if bool(args.prior) != bool(args.prior_sha256):
        parser.error("supply --prior and --prior-sha256 together")
    if args.prior_members_sha256 and not args.prior:
        parser.error("--prior-members-sha256 requires --prior and --prior-sha256")
    if args.rollback_tool and not (args.prior and args.cases and args.framework):
        parser.error("--rollback-tool requires --prior, --cases and --framework")
    listing = resolve_inventory(args.stage, args.members_sha256)
    data = args.zip.read_bytes()
    files = package(data, args.stage, args.sha256, listing, args.root)
    args.out.mkdir()
    checks = dict.fromkeys(STATES, "MISSING")
    with (args.root / "tests/kernel/release/inputs.csv").open(encoding="utf8") as stream:
        expected = {r[0] for r in csv.reader(stream) if r[0].startswith(("049.", "053."))}
    check(set(checks) == expected, "release requirements changed")
    with (args.out / "distribution.csv").open("x", encoding="utf8", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("path", "size", "sha256", "treatment"))
        for name in sorted(files):
            writer.writerow((name, len(files[name]), sha(files[name]), disposition(name)))
    archive = args.out / "private"
    archive.mkdir()
    records = symbols(files, args.symbols, archive)
    save(args.out / "symbols.json", records)
    for name in ("inputs", "deployment", "licenses", "safety"):
        checks["053." + name] = "PARTIAL"
    if any("private_pdb_sha256" in r for r in records.values()):
        checks["053.symbols"] = "PARTIAL"
    if args.inventory:
        sys.path.insert(0, str(args.root / "tests/kernel/inventory"))
        import gaps
        members, summary = gaps.inventory(args.inventory, [])
        check(len(members) == 54602, "wrong denominator")
        save(args.out / "inventory.json", dict(sha256=gaps.PIN, members=len(members), coverage="NOT_ASSESSED",
                                               corpus=summary["implementation_sha256"]))
        checks["049.members"] = "PARTIAL"
    if args.prior:
        check(re.fullmatch(r"R[1-9][0-9]*", args.prior_stage), "invalid prior stage")
        old, new = int(args.prior_stage[1:]), int(args.stage[1:])
        check(3 <= old < new, "expected prior R3+ SDK older than stage")
        prior_listing = resolve_inventory(args.prior_stage, args.prior_members_sha256)
        older = args.prior.read_bytes()
        previous = package(older, args.prior_stage, args.prior_sha256, prior_listing, args.root,
                           match_root_notices=False)
        check(args.prior_sha256 != args.sha256, "identical prior")
        # Damage controls run on copies in memory, before any package is linked.
        damaged = data[:-1] + bytes([data[-1] ^ 1])
        check(sha(damaged) != args.sha256, "damage control")
        mixed = files.copy()
        mixed["Release/lib/novaclr.lib"] = previous["Release/lib/novaclr.lib"]
        check(checksums(mixed) != files["SHA256SUMS.txt"], "mixed library not distinguished")
        save(args.out / "prior.json", dict(stage=args.prior_stage, digest=args.prior_sha256,
                                           members_sha256=prior_listing,
                                           changed_digest=sha(damaged), mixed_digest=sha(checksums(mixed))))
        if args.rollback_tool:
            rollback(args, data, older)
        checks["053.rollback"] = "PARTIAL"
    if args.performance:
        save(args.out / "performance.json", verify_performance(args.performance, files, args.root))
        checks["053.performance"] = "PARTIAL"
    evidence = {p.name: sha(p.read_bytes()) for p in args.out.iterdir() if p.is_file()}
    result = dict(schema=1, stage=args.stage, zip_sha256=args.sha256, target="win-x64", checks=checks,
                  blockers=[k + " " + v for k, v in STATES.items()], evidence=evidence, release=False,
                  files=len(files), members_sha256=listing, driver=sha(Path(__file__).read_bytes()))
    save(args.out / "product.json", result)
    print(f"{args.stage} {len(files)} package entries, {len(STATES)} open checks, no release")
    return 3


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (ValueError, OSError, BadZipFile, KeyError, struct.error, subprocess.SubprocessError) as error:
        sys.exit(f"Product inspection failed: {error}")
