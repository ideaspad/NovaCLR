"""Run isolated C# 14 files against the two Priority hosts. Candidate evidence only.

Repeat --cases PATH for individual .cs files or directories of them. Each file
is compiled separately. Use --implementation DLL SHA256 for each additional
implementation in the same pinned framework. Use one or more public XxxCases classes with public
static int methods taking one int, as in the Priority oracle. Never update the
official coverage archive or treat an unexecuted MemberRef as a witness.
"""

import argparse
from contextlib import ExitStack
import re
import csv
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

import priority
from assign import KEY, PACK_VERSION, SDK, check_input, digest, require, write_csv
from evidence import family_input, inventory

sys.path.insert(0, str(priority.ROOT / "tests/compat/typed_sdk"))
from priority_framework import ASSEMBLIES, PINNED

sys.path.insert(0, str(priority.ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image


COLUMNS = ("task", "specialty", "scope", "evidence", *KEY)
HOST_INPUTS = ("Priority.dll", "cases.tsv")
SITES = (*priority.TRACE, "binding")
GAP_PIN = "37c6a0ce96d1a57c4a5f51e05a91ffa0fd7d3a473129d411ea758aff69dbd89a"


def save_json(path, data):
    with path.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(data, stream, indent=2, sort_keys=True)
        stream.write("\n")


def source_files(paths):
    sources = []
    for item in paths:
        root = item.resolve(strict=True)
        files = sorted(root.glob("*.cs")) if root.is_dir() else [root]
        require(files and all(p.is_file() and p.suffix == ".cs" for p in files), f"no C# sources at {root}")
        sources.extend(p.resolve(strict=True) for p in files)
    require(len(set(sources)) == len(sources), "duplicate source path")
    return sources


def missing(path, pin):
    require(digest(path) == pin, "members.csv digest mismatch")
    rows = {}
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        require(tuple(reader.fieldnames or ()) == COLUMNS, "missing member schema")
        for row in reader:
            key = tuple(row[k] for k in KEY)
            require(all(key) and None not in row and key not in rows, "duplicate or malformed gap")
            rows[key] = row
    require(rows and digest(path) == pin, "changed missing members")
    return rows


def process(work, name, *argv):
    command = list(map(str, argv))
    env = {key: value for key, value in os.environ.items() if key.upper() not in {"PLATFORM", "LIB"}}
    env["DOTNET_PROCESSOR_COUNT"] = "1"
    save_json(work / (name + ".argv.json"), command)
    with (work / (name + ".out")).open("xb") as out, (work / (name + ".err")).open("xb") as err:
        result = subprocess.run(command, cwd=work, env=env, stdin=subprocess.DEVNULL,
                                stdout=out, stderr=err, timeout=180)
    save_json(work / (name + ".exit.json"), result.returncode)
    return result.returncode


def compile_source(work, compiler, name, source):
    target = "exe" if name == "Oracle" else "library"
    options = ["-target:" + target, "-out:" + name + ".dll", source]
    require(process(work, "compile", *compiler, *options) == 0, f"{name} compilation failed (compile.out)")


def prior_run(folder, pin, out, compiler):
    path = folder / "summary.json"
    require(digest(path) == pin, "prior summary pin")
    old = json.loads(path.read_bytes())
    require(old["sdk"] == SDK and old["runtime"] == PACK_VERSION and
            old["inputs_sha256"]["compiler"] == digest(compiler[1]) and
            old["files_sha256"]["references.rsp"] == digest(out / "references.rsp"),
            "prior compiler inputs")
    return old


def cached_fixtures(pairs, out, compiler):
    # Reuse binaries only. Always rerun the oracle, SRM and both C11 clients,
    # including when the prior run failed in a different runtime.
    cache = {}
    for source, pin in pairs:
        folder = Path(source).resolve(strict=True)
        old = prior_run(folder, pin, out, compiler)
        files = old["files_sha256"]
        for i, row in enumerate(old["cases"]):
            require(row["folder"] == f"case-{i:04d}", "prior case order")
            prefix = row["folder"] + "/priority/"
            key = Path(row["source"]).name, row["source_sha256"]
            artifact = prefix + "Priority.dll"
            if artifact not in files:
                continue
            require(files[prefix + key[0]] == key[1], "prior fixture source")
            require(key not in cache or cache[key][1] == files[artifact], "ambiguous cached fixture")
            cache[key] = folder / artifact, files[artifact], pin
    return cache


def prepare(out, dotnet, prior, pin):
    root = dotnet.parent
    csc = root / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = root / "packs/Microsoft.NETCore.App.Ref" / PACK_VERSION / "ref/net10.0"
    images = root / "shared/Microsoft.NETCore.App" / PACK_VERSION
    dependencies = tuple(images / name for name in ASSEMBLIES)
    require({p.name: digest(p) for p in dependencies} == PINNED["win-x64"], "wrong framework images")
    response = out / "references.rsp"
    response.write_text("".join(f'-reference:"{ref}"\n' for ref in sorted(refs.glob("*.dll"))),
                        encoding="utf-8", newline="\n")
    compiler = [dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-deterministic+", "-optimize+",
                "-langversion:14", "-unsafe+", "-platform:anycpu", "@" + str(response)]
    program = priority.FIXTURE / "oracle/Program.cs"
    shutil.copyfile(program, out / "Program.cs")
    if prior:
        old = prior_run(prior, pin, out, compiler)
        require(old["inputs_sha256"]["oracle"] == digest(out / "Program.cs"), "prior oracle source")
        shutil.copyfile(prior / "Oracle.dll", out / "Oracle.dll")
        require(digest(out / "Oracle.dll") == old["files_sha256"]["Oracle.dll"], "prior oracle DLL")
    else:
        compile_source(out, compiler, "Oracle", "Program.cs")
    save_json(out / "Oracle.runtimeconfig.json", {"runtimeOptions": {"tfm": "net10.0", "framework": {
        "name": "Microsoft.NETCore.App", "version": PACK_VERSION}}})
    return compiler, dependencies


def references(work, dotnet, oracle):
    for name in ("Oracle.dll", "Oracle.runtimeconfig.json"):
        shutil.copyfile(oracle / name, work / name)
    code = process(work, "reference", dotnet, "--fx-version", PACK_VERSION, "Oracle.dll")
    require(code == 0, "reference failed (reference.err)")
    entries = []
    with (work / "cases.tsv").open(encoding="utf-8-sig", newline="") as stream:
        for owner, method, *values in csv.reader(stream, delimiter="\t"):
            require(len(values) == priority.SAMPLES and all(-(2**31) <= int(n) < 2**31 for n in values),
                    "reference values")
            entries.append(owner + "::" + method)
    require(entries and len(set(entries)) == len(entries), "empty or duplicate reference entries")
    require((work / "reference.out").read_text(encoding="utf-8").splitlines() ==
            [f"{PACK_VERSION} {len(entries)}"], "reference runtime or method count")
    return entries


def run_clients(args, work, dependencies, entries):
    argv = [arg for file in dependencies for arg in ("--load", file)] + list(HOST_INPUTS)
    pinned = {name: digest(work / name) for name in HOST_INPUTS}
    plain = process(work, "plain", args.plain, *argv)
    require(all(digest(work / n) == sha for n, sha in pinned.items()), "changed plain inputs")
    flags = ["--trace-images"] if getattr(args, "implementation", ()) else []
    traced = process(work, "traced", args.native, *flags, *argv, "raw.tsv")
    require(all(digest(work / n) == sha for n, sha in pinned.items()), "changed traced inputs")
    require(plain == traced == 0, f"plain exit {plain}, traced exit {traced} (see .err)")
    for suffix in (".out", ".err"):
        require((work / ("plain" + suffix)).read_bytes() == (work / ("traced" + suffix)).read_bytes(),
                "different client streams")
    require(not (work / "plain.err").read_bytes(), "unexpected host diagnostic")
    log = (work / "plain.out").read_text(encoding="utf-8")
    require(priority.check_pass(log) == sorted(entries) and
            log.splitlines()[:-1] == [f"PASS {name} {priority.SAMPLES}" for name in entries],
            "missing, extra or reordered host rows")


def trace_rows(path):
    """Read a legacy six-column capture without inferring foreign sites."""
    return image_rows(path, None, (), ())[0]


def image_rows(path, application, implementations, entries, *, replay=False):
    """Keep framework calls and service records separate from application sites.

    MethodDef numbers and IL offsets can coincide in different images. The
    additional stream is evidence of nested activity, never a direct claim.
    """
    points = {}
    registered = {digest(p): p for p in implementations}
    require(application not in registered and len(registered) == len(implementations),
            "ambiguous caller image")
    images = {}
    nested = 0
    with ExitStack() as stack:
        stream = stack.enter_context(path.open(encoding="utf-8", newline=""))
        if application:
            mode = "r" if replay else "x"
            outside = stack.enter_context(path.with_name("framework.tsv").open(mode, encoding="utf-8", newline=""))
            columns = [*priority.TRACE, "caller_image"]
            if replay:
                reader = csv.reader(outside, delimiter="\t")
                require(next(reader, None) == columns, "wrong framework trace header")
            else:
                writer = csv.writer(outside, delimiter="\t", lineterminator="\n")
                writer.writerow(columns)
        for row in csv.reader(stream, delimiter="\t"):
            require(len(row) == len(priority.TRACE) + int(bool(application)), "malformed raw trace")
            if application:
                stamp = row.pop()
                if stamp != application:
                    require(stamp in registered and row[4] in entries, "unregistered trace origin")
                    if stamp not in images:
                        images[stamp] = Image(registered[stamp], stamp)
                        stack.callback(images[stamp].close)
                    check_foreign_site(images[stamp], *row)
                    if replay:
                        require(next(reader, None) == [*row, stamp], "framework trace mismatch")
                    else:
                        writer.writerow((*row, stamp))
                    nested += 1
                    continue
            value = dict(zip(priority.TRACE, row, strict=True))
            key = value["entry"], value["method"], value["site"]
            require(points.setdefault(key, value) == value, "inconsistent repeated site")
        if replay and application:
            require(next(reader, None) is None, "extra framework trace rows")
    return list(points.values()), nested


def check_foreign_site(image, caller, site, opcode, token, entry, method):
    require(re.fullmatch(r"06[0-9A-F]{6}", method) and re.fullmatch(r"IL_[0-9A-F]{4,8}", site) and
            re.fullmatch(r"[0-9A-F]{8}", token) and re.fullmatch(r"(?:[0-9A-F]{2}|1[0-9A-F]{4})", opcode),
            "invalid nested record")
    body = image.method(method)
    require(body.ordinary_il() and body.full_name == caller, "wrong nested method")
    pos = int(site[3:], 16)
    require(pos + 5 <= len(body.code), "nested site out of range")
    op = body.code[pos]
    if len(opcode) == 5:
        # The service ID is not a metadata token. Require a real call site.
        require(op in (0x28, 0x6F, 0x73), "service outside a call site")
        return
    operand = int.from_bytes(body.code[pos + 1:pos + 5], "little")
    require(opcode in priority.OPS and op == int(opcode, 16) and operand == int(token, 16),
            "nested call operand mismatch")


def decode(reader, work, dotnet):
    # The existing SRM reader derives the suite from the input directory.
    require(process(work, "srm", dotnet, "exec", "--fx-version", PACK_VERSION, reader,
                    work / "Priority.dll") == 0, "SRM failed (srm.err)")
    with (work / "srm.out").open(encoding="utf-8-sig") as stream:
        return [r for r in map(json.loads, stream) if r["suite"] == "priority"]


def declarations(surface, family):
    check_input(surface)
    family_input(family)
    return {"public": inventory(surface / "surface.jsonl", False),
            "protected": inventory(family / "protected.jsonl", True)}


def candidates(calls, stamps, gaps, indexes):
    locs = {(row["method"], row["site"]): row for row in calls}
    verified = priority.bindings([dict(zip(SITES, row, strict=True)) for row in stamps])
    selected = []
    for stamp in stamps:
        witness = dict(zip(SITES, stamp, strict=True))
        call = locs[witness["method"], witness["site"]]
        require(priority.site(call) in verified, "site binding")
        matches = []
        for scope, index in indexes.items():
            try:
                key = priority.resolve(call, index)
            except ValueError:
                continue  # Not a declaration of this visibility in the reference pack.
            if key in gaps:
                gap = gaps[key]
                require(index[0][key][0] == gap["task"] and gap["scope"] == scope, "member owner mismatch")
                matches.append(gap)
        if not matches:
            continue
        require(len(matches) == 1, "ambiguous member")
        claim = {**matches[0], **witness, "caller": call["caller"] + "#" + call["method"],
                 "member_ref": call["name"], "call_signature": call["signature"],
                 "instantiation": call["instantiation"]}
        priority.check_claim(claim, verified)
        selected.append(claim)
    return selected


def capture(args, folder, source, compiler, dependencies, gaps, indexes, cache):
    work = folder / "priority"
    work.mkdir()
    original = digest(source)
    shutil.copyfile(source, work / source.name)
    cached = cache.get((source.name, original))
    if cached:
        path, expected, pin = cached
        shutil.copyfile(path, work / "Priority.dll")
        require(digest(work / "Priority.dll") == expected, "prior fixture DLL")
        save_json(work / "reuse.json", {"prior_summary_sha256": pin, "dll_sha256": expected})
    else:
        compile_source(work, compiler, "Priority", source.name)
    require(digest(work / source.name) == original == digest(source), "changed source file")
    dll = digest(work / "Priority.dll")
    entries = references(work, args.dotnet, args.out)
    calls = decode(args.reader, work, args.dotnet)
    run_clients(args, work, dependencies, entries)
    require(digest(work / "Priority.dll") == dll, "fixture changed during capture")
    points, nested = image_rows(work / "raw.tsv", dll if getattr(args, "implementation", ()) else None, dependencies, entries)
    traced, stamps = priority.join(calls, points, entries)
    write_csv(folder / "sites.csv", SITES, stamps)
    save_json(folder / "observed.json", traced)
    claims = candidates(traced, stamps, gaps, indexes)
    return {"entries": entries, "rows": len(entries) * priority.SAMPLES,
            "observed_sites": len(traced), "framework_events": nested,
            "candidate_witnesses": len(claims)}, claims


def file_hashes(folder):
    return {path.relative_to(folder).as_posix(): digest(path)
            for path in sorted(folder.rglob("*")) if path.is_file()}


def additional_images(dotnet, dependencies, requested):
    """Resolve only explicitly pinned DLLs in the same implementation pack."""
    root = (dotnet.parent / "shared/Microsoft.NETCore.App" / PACK_VERSION).resolve(strict=True)
    known = {path.name.casefold() for path in dependencies}
    extra = []
    for name, pin in requested:
        require(name.endswith(".dll") and len(name) > 4 and name.isascii() and
                all(c.isalnum() or c in "._-" for c in name), "invalid implementation filename")
        require(name.casefold() not in known, "duplicate implementation")
        path = (root / name).resolve(strict=True)
        require(path.parent == root and path.is_file() and path.name == name and digest(path) == pin,
                f"wrong implementation {name}")
        known.add(name.casefold())
        extra.append(path)
    return (*dependencies, *extra)


def run(args):
    sources = source_files(args.cases)
    require(args.native != args.plain and digest(args.native) != digest(args.plain), "identical hosts")
    require(not args.out.is_relative_to(priority.ROOT) and
            all(not args.out.is_relative_to(p) for p in (args.members.parent, args.surface, args.family)),
            "use an external output directory")
    gaps = missing(args.members, args.members_sha256)
    indexes = declarations(args.surface, args.family)
    args.out.mkdir(parents=True)
    compiler, dependencies = prepare(args.out, args.dotnet, args.oracle_from, args.oracle_sha256)
    dependencies = additional_images(args.dotnet, dependencies, getattr(args, "implementation", ()))
    cache = cached_fixtures(args.reuse_fixtures, args.out, compiler)
    files = {"members.csv": args.members, "SRM": args.reader, "traced": args.native, "plain": args.plain,
             "compiler": Path(compiler[1]), "oracle": priority.FIXTURE / "oracle/Program.cs",
             "consumer": priority.FIXTURE / "consumer.c", **{p.name: p for p in dependencies}}
    pins = {k: digest(v) for k, v in files.items()}
    runs, witnesses = [], []
    for i, src in enumerate(sources):
        folder = args.out / f"case-{i:04d}"
        folder.mkdir()
        row = {"source": str(src), "source_sha256": digest(src), "folder": folder.name}
        try:
            stats, claims = capture(args, folder, src, compiler, dependencies, gaps, indexes, cache)
        except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
            row.update(status="failed", reason=str(exc))
        else:
            row.update(status="passed", **stats)
            witnesses.extend(({**claim, "case": folder.name} for claim in claims))
        runs.append(row)
        print(src.name, row["status"], row.get("reason", row.get("candidate_witnesses")), flush=True)
    require(all(digest(path) == pins[key] for key, path in files.items()), "changed tool or input")
    require(all(digest(src) == row["source_sha256"] for src, row in zip(sources, runs, strict=True)),
            "changed case source")
    columns = (*COLUMNS, "case", *SITES, "member_ref", "call_signature", "instantiation")
    write_csv(args.out / "witnesses.csv", columns, ([row[k] for k in columns] for row in witnesses))
    keyed = sorted({tuple(row[k] for k in KEY) for row in witnesses})
    write_csv(args.out / "candidates.csv", COLUMNS, ([gaps[key][k] for k in COLUMNS] for key in keyed))
    summary = {"scope": "incremental witnesses only", "release_approval": None,
               "prior_oracle_summary": args.oracle_sha256,
               "sdk": SDK, "runtime": PACK_VERSION, "inputs_sha256": pins, "cases": runs,
               "candidate_keys": len(keyed), "candidate_witnesses": len(witnesses),
               "files_sha256": file_hashes(args.out)}
    save_json(args.out / "summary.json", summary)
    print("candidate keys", len(keyed), "summary.json", digest(args.out / "summary.json"))
    return 0 if all(row["status"] == "passed" for row in runs) else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("native", "plain", "reader", "surface", "family", "members", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--members-sha256", default=GAP_PIN)
    parser.add_argument("--dotnet", type=Path, default=shutil.which("dotnet"))
    parser.add_argument("--oracle-from", type=Path, help="reuse only this prior run's Oracle.dll")
    parser.add_argument("--oracle-sha256", help="independent SHA-256 of that run's summary.json")
    parser.add_argument("--reuse-fixtures", action="append", nargs=2, default=[], metavar=("FOLDER", "PIN"),
                        help="reuse identical pinned source/DLL pairs, never their traces or results")
    parser.add_argument("--implementation", action="append", nargs=2, default=[], metavar=("DLL", "SHA256"),
                        help="register an extra implementation from the selected runtime, by name and pinned digest")
    parser.add_argument("--cases", action="append", type=Path, required=True)
    args = parser.parse_args()
    require(bool(args.oracle_from) == bool(args.oracle_sha256), "supply both prior oracle path and pin")
    require(args.dotnet, "a .NET 10 SDK is required")
    for key, value in vars(args).items():
        if isinstance(value, Path):
            setattr(args, key, value.resolve(strict=key != "out"))
    return run(args)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as exc:
        sys.exit(f"Direct-case batch rejected: {exc}")
