"""Capture explicit MemberRef probes in separate, deterministic ECMA-335 modules."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

from assign import PACK_VERSION, SDK, digest, require
from protected import invoke
import priority
import replay


# module, entry methods, distinct declarations, owner
SUITES = {"native_ops": ("NativeOps", 18, 16, 26), "object_refs": ("ObjectRefs", 8, 1, 27),
          "native_null": ("NativeNull", 4, 4, 26), "tuple_refs": ("TupleRefs", 51, 51, 28),
          "value_refs": ("ValueRefs", 16, 16, 28), "text_refs": ("TextRefs", 9, 9, 32),
          "memory_refs": ("MemoryRefs", 12, 12, 31), "dynamic_refs": ("DynamicRefs", 26, 26, 33),
          "exception_refs": ("ExceptionRefs", 4, 4, 30), "attribute_refs": ("AttributeRefs", 2, 2, 33),
          "binder_refs": ("BinderRefs", 1, 1, 33), "search_refs": ("SearchRefs", 2, 2, 31),
          "domain_refs": ("DomainRefs", 2, 2, 24), "base_refs": ("BaseRefs", 2, 2, 28),
          "delegate_protected": ("DelegateAccess", 13, 13, 33), "date_refs": ("DateRefs", 1, 1, 50),
          "contract_refs": ("ContractRefs", 1, 1, 30), "decimal_refs": ("DecimalRefs", 5, 5, 34),
          "decimal_operator_refs": ("DecimalOperatorRefs", 9, 9, 34),
          "platform_refs": ("PlatformRefs", 8, 8, 48)}
ARCHIVE = priority.ARCHIVE / "explicit-refs.json"
FILTERED = {"tuple_refs", "value_refs", "text_refs", "memory_refs", "dynamic_refs",
            "exception_refs", "attribute_refs", "binder_refs", "search_refs", "domain_refs",
            "base_refs", "delegate_protected", "date_refs", "contract_refs", "decimal_refs",
            "decimal_operator_refs", "platform_refs"}


def source(suite):
    return replay.source_digest("priority/" + suite)


def inputs():
    return {name: digest(priority.FIXTURE / name) for name in ("consumer.c", "verify.py")}


def reference_files(module):
    names = (module + ".dll", "cases.tsv", "sites.tsv")
    if module == "DelegateAccess":
        return *names, "family.tsv", "family-sites.tsv"
    return (*names, "slots.tsv") if module == "DomainRefs" else names


def reference(folder, module):
    return {name: digest(folder / name) for name in reference_files(module)}


OPERATORS = ("FromByte", "FromChar", "FromInt16", "FromInt64", "FromSByte", "FromUInt16",
             "FromUInt32", "FromUInt64", "UnaryPlus")
PLATFORMS = ("PlatformText", "PlatformHash", "PlatformEquals", "SystemText", "VersionText",
             "VersionHash", "VersionEquals", "VersionCompare")
PLATFORM_OFFSETS = (8, 2, 18, 13, 7, 7, 14, 14)
DECIMAL_FIELDS = ("Zero", "One", "MinusOne", "MaxValue", "MinValue")
DELEGATE_FAMILY = [prefix + suffix for prefix in ("Delegate", "MulticastDelegate")
                   for suffix in ("ObjectCtor", "TypeCtor", "CombineImpl", "RemoveImpl", "Method")]
DELEGATE_FAMILY.append("DelegateDynamic")


def entries(suite, rows):
    names = {r["entry"] for r in rows}
    if suite == "decimal_refs":
        require(names == {"DecimalRefs::" + name for name in DECIMAL_FIELDS}, "wrong decimal entry")
    elif suite == "contract_refs":
        require(names == {"ContractCases::ListenerFailure"}, "wrong contract entry")
    elif suite == "domain_refs":
        # Only the two overrides count. The same PE includes Object.ToString
        # control wrappers whose MethodDefs must also be present in the image.
        require(names == {"DomainRefs::Domain", "DomainRefs::Context"}, "domain override changed")
        names.update(("DomainRefs::DomainSlot", "DomainRefs::ContextSlot"))
    elif suite == "base_refs":
        require(names == {"ValueTypeBase::Exercise", "EnumBase+Inside::Exercise"}, "wrong base caller")
    elif suite == "delegate_protected":
        positive = {"DelegateAccess::DelegateSerialize", "DelegateAccess::MulticastDelegateSerialize"}
        require(names == positive | {"DelegateAccess::Allow" + m for m in DELEGATE_FAMILY},
                "wrong delegate caller")
        names.update("DelegateAccess::" + lead + m for lead in ("", "Reject") for m in DELEGATE_FAMILY)
        names.add("DelegateAccess::Mixed")
    return names


def expected_call(suite, module, row):
    if suite in ("decimal_operator_refs", "platform_refs"):
        numeric = suite == "decimal_operator_refs"
        names = OPERATORS if numeric else PLATFORMS
        rid = int(row["method"][2:], 16)
        if not 1 <= rid <= len(names):
            return False
        offset = (6 if names[rid - 1] == "UnaryPlus" else 2) if numeric else PLATFORM_OFFSETS[rid - 1]
        return (row["entry"] == row["caller"] == module + "::" + names[rid - 1] and
                row["opcode"] == "28" and row["site"] == f"IL_{offset:04X}" and
                row["token"] == f"{0x0A000000 + rid + (2 if numeric else 0):08X}")
    if suite == "decimal_refs":
        rid = DECIMAL_FIELDS.index(row["entry"].split("::")[1]) + 1
        return (row["caller"] == row["entry"] and row["opcode"] == "7E" and
                row["site"] == "IL_0000" and row["token"] == f"{0x0A000001 + rid:08X}" and
                row["method"] == f"{0x06000000 + rid:08X}")
    if suite == "contract_refs":
        return (row["caller"] == row["entry"] and row["opcode"] == "28" and
                row["site"] == "IL_003D" and row["token"] == "0A000012")
    if suite == "delegate_protected" and row["entry"].startswith("DelegateAccess::Allow"):
        name = row["entry"].split("::Allow", 1)[1]
        return (row["caller"] == "Callback+Nested::" + name and
                row["opcode"] == ("28" if name.endswith("Ctor") else "6F"))
    virtual = suite in ("exception_refs", "attribute_refs", "domain_refs", "delegate_protected")
    virtual |= row["entry"] == "TextRefs::StringToString"
    return (row["caller"] == row["entry"] and
            (suite == "base_refs" or row["entry"].startswith(module + "::")) and
            row["opcode"] == ("6F" if virtual else "28"))


def check_rows(suite, rows):
    module, count, keys, _ = SUITES[suite]
    entry_names = {r["entry"] for r in rows}
    require(len(entry_names) == len(rows) == count and len({r["binding"] for r in rows}) == keys,
            "explicit call count drift")
    entries(suite, rows)
    priority.check_trace(rows, entry_names)
    require(all(expected_call(suite, module, r) and
                r["token"].startswith("0A") and
                re.fullmatch("[a-f0-9]{64}", r["binding"]) for r in rows), "wrong explicit call module")
    # Generated programs enumerate public wrappers in MethodDef order.
    # Each input executes exactly one targeted external call.
    trace = hashlib.sha256()
    rids = (2, 8, *range(44, 55)) if suite == "delegate_protected" else range(1, count + 1)
    if suite == "contract_refs":
        rids = (2,)
    for rid, row in zip(rids, sorted(rows, key=lambda r: r["method"]), strict=True):
        require(row["method"] == f"{0x06000000 + rid:08X}", "wrong explicit MethodDef")
        line = "\t".join(row[k] for k in priority.TRACE) + "\n"
        trace.update(line.encode("ascii") * priority.SAMPLES)
    return trace.hexdigest()


def archived(path=ARCHIVE):
    data = json.loads(path.read_bytes())
    require(data["sdk"] == SDK and data["runtime"] == PACK_VERSION and
            data["inputs"] == inputs() and set(data["suites"]) == set(SUITES),
            "explicit input or SDK drift")
    require(data["native"] != data["plain"], "duplicate explicit host")
    for suite, record in data["suites"].items():
        module = SUITES[suite][0]
        require(record["source"] == source(suite), "explicit fixture drift")
        require(set(record["reference"]) == set(reference_files(module)),
                "wrong explicit reference files")
        for stamp in (data["native"], data["plain"], *record["reference"].values(), record["raw"]):
            require(re.fullmatch("[0-9a-f]{64}", stamp) and stamp != "0"*64, "invalid explicit digest")
        if suite == "domain_refs":
            entries(suite, record["sites"])
            require(re.fullmatch("[a-f0-9]{64}", record["controls"]) and
                    record["controls"] not in ("0" * 64, record["raw"]), "invalid control digest")
        if suite == "delegate_protected":
            require(re.fullmatch("[a-f0-9]{64}", record["family_raw"]) and
                    record["family_raw"] not in ("0" * 64, record["raw"]), "invalid family trace")
        stamp = record["target"] if suite in FILTERED else record["raw"]
        require(check_rows(suite, record["sites"]) == stamp, "explicit trace digest mismatch")
    return data["suites"]


def compile_references(work, groups):
    # Keep duplicate Oracle.csproj names in their own directories. A single
    # MSBuild process restores and compiles these projects sequentially.
    projects = {}
    for suite in groups:
        if suite == "contract_refs":
            continue
        project = "Probe" if suite == "delegate_protected" else "Oracle"
        folder = work / suite / "priority"
        folder.mkdir(parents=True)
        src = priority.FIXTURE / suite
        for file in [src / (project + ".csproj"), *src.glob("*.cs")]:
            shutil.copyfile(file, folder / file.name)
        projects[suite] = project
    if projects:
        includes = "".join(f'    <Fixture Include="{suite}/priority/{name}.csproj" />\n'
                           for suite, name in projects.items())
        build = work / "References.proj"
        build.write_text(f"""<Project>
  <ItemGroup>
{includes}  </ItemGroup>
  <Target Name="Compile">
    <MSBuild Projects="@(Fixture)" Targets="Restore" />
    <MSBuild Projects="@(Fixture)" Targets="Build" />
  </Target>
</Project>""", encoding="utf-8")
        invoke(work, "msbuild", build, "-t:Compile", "-m:1", "-v:q", "-p:Configuration=Release",
               "-p:Platform=AnyCPU", "-p:NuGetAudit=false", f"-p:RestoreConfigFile={work/'NuGet.Config'}",
               "-p:OutputPath=out/", "-p:AppendTargetFrameworkToOutputPath=false")
    return projects


def rebuild_reference(work, folder, suite, record, projects):
    _, count, _, _ = SUITES[suite]
    if suite == "contract_refs":
        # The contract fixture is only supported via its guarded oracle.
        # Its PE may be inspected, never invoked here as an application.
        subprocess.run([sys.executable, "-B", priority.FIXTURE / suite / "verify.py",
                        "--reference-only",
                        "--output", folder], cwd=work, timeout=480, check=True,
                       stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return
    project = projects[suite]
    result = invoke(folder, "exec", "--fx-version", PACK_VERSION, folder / "out" / (project + ".dll"))
    expected = f"{PACK_VERSION} {len(entries(suite, record['sites']))}"
    if suite == "base_refs":
        expected += " accepted"
    if suite == "delegate_protected":
        expected = f"{PACK_VERSION} {count}"
    require(result.strip() == expected, "wrong reference count")


def rebuild(work, reader, path=ARCHIVE):
    calls = []
    groups = archived(path)
    projects = compile_references(work, groups)
    for suite, record in groups.items():
        module = SUITES[suite][0]
        folder = work / suite / "priority"
        rebuild_reference(work, folder, suite, record, projects)
        require(reference(folder, module) == record["reference"],
                "explicit DLL, sites or reference mismatch")
        # Decode each module separately. MethodDef tokens overlap across modules.
        lines = invoke(work, "exec", "--fx-version", PACK_VERSION, reader, folder / (module + ".dll"))
        decoded = [r for r in map(json.loads, lines.splitlines()) if r["suite"] == "priority"]
        rows = record["sites"]
        selected, _ = priority.join(decoded, rows, entries(suite, rows))
        calls.extend(dict(call, suite=suite) for call in selected)
    return calls


def capture(native, plain, out, jobs=1):
    require(type(jobs) is int and 1 <= jobs <= 4, "invalid explicit capture worker count")
    out.mkdir(parents=True)
    (out / "global.json").write_text(json.dumps({"sdk": {"version": SDK, "rollForward": "disable"}}),
                                     encoding="utf-8")
    env = {k: v for k, v in os.environ.items() if k.upper() not in ("PLATFORM", "LIB")}
    traced, control = out / "compat_priority.exe", out / "priority_plain.exe"
    shutil.copyfile(native, traced)
    shutil.copyfile(plain, control)
    require(digest(traced) != digest(control), "duplicate explicit host")
    archive = {"sdk": SDK, "runtime": PACK_VERSION, "inputs": inputs(), "native": digest(traced),
               "plain": digest(control), "suites": {}}
    reader = priority.build_reader(out / "reader")

    def collect(suite):
        module, count, keys, _ = SUITES[suite]
        folder = out / suite
        prior = source(suite)
        args = (["--native", control, "--trace-host", traced] if suite in ("native_ops", "native_null") else
                ["--native", traced, "--plain", control])
        with (out / (suite + ".log")).open("xb") as stream:
            subprocess.run([sys.executable, "-B", priority.FIXTURE / suite / "verify.py", *args,
                            "--output", folder], cwd=out, env=env, timeout=480, stdout=stream,
                           stderr=subprocess.STDOUT, check=True)
        raw = folder / "raw.tsv"
        target = raw
        if suite in FILTERED:
            # Construction, value setup and result conversion are also
            # traced. Only the exact declared target is indexed.
            declared = set((folder / "sites.tsv").read_text(encoding="ascii").splitlines())
            selected = [line for line in raw.read_text(encoding="ascii").splitlines() if line in declared]
            target = folder / "target.tsv"
            if suite == "delegate_protected":
                legal = set((folder / "family-sites.tsv").read_text(encoding="ascii").splitlines())
                family = (folder / "family-raw.tsv").read_text(encoding="ascii").splitlines()
                require(len(legal) == 11 and not declared & legal, "wrong delegate family set")
                selected.extend(line for line in family if line in legal)
                declared.update(legal)
                target.write_text("\n".join(selected) + "\n", encoding="ascii", newline="\n")
            declared_count = count + 2 if suite == "domain_refs" else count
            require(len(declared) == declared_count and
                    target.read_text(encoding="ascii").splitlines() == selected,
                    "explicit targets differ from raw trace")
        hits = Counter(target.read_text(encoding="ascii").splitlines())
        require(len(hits) == count and set(hits.values()) == {priority.SAMPLES}, "missing explicit hits")
        trace = [dict(zip(priority.TRACE, row.split("\t"), strict=True)) for row in hits]
        calls = priority.inspect(folder / (module + ".dll"), folder, reader)
        _, stamps = priority.join(calls, trace, entries(suite, trace))
        sites = [dict(zip((*priority.TRACE, "binding"), row, strict=True)) for row in stamps]
        check_rows(suite, sites)
        require(source(suite) == prior, "explicit fixture changed during capture")
        record = {"source": prior, "reference": reference(folder, module), "raw": digest(raw), "sites": sites}
        if suite == "domain_refs":
            record["controls"] = digest(folder / "controls-raw.tsv")
        if suite == "delegate_protected":
            record["family_raw"] = digest(folder / "family-raw.tsv")
        if target != raw:
            record["target"] = digest(target)
        print(module, "executions", hits.total(), "declarations", keys, flush=True)
        return record

    # Each verifier writes under its own suite. Commit only after all have passed.
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        archive["suites"] = dict(zip(SUITES, pool.map(collect, SUITES), strict=True))
    require(digest(traced) == archive["native"] and digest(control) == archive["plain"],
            "explicit hosts changed during capture")
    target = out / ARCHIVE.name
    target.write_text(json.dumps(archive, sort_keys=True, indent=2) + "\n", encoding="utf-8", newline="\n")
    archived(target)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("native", "plain", "out"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--jobs", type=int, choices=range(1, 5), default=1)
    options = parser.parse_args()
    try:
        capture(options.native.resolve(strict=True), options.plain.resolve(strict=True), options.out.resolve(), options.jobs)
    except (OSError, TypeError, KeyError, ValueError, subprocess.SubprocessError) as exc:
        sys.exit(f"Explicit reference evidence rejected: {exc}")
