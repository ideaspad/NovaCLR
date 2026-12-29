"""Reconcile physical INumber<int> order calls against the previous Priority declaration ledger.

Use --input PRIOR --index PREVIOUS/declarations.csv --before OLD --after NEW
--out FRESH. Pass --metadata FOLDER for a pinned metadata replay. Without it,
the reference tool reads Priority and the installed Windows x64 .NET 10.0.14.
--exercise selects the independent Y30 experiment, never the official batch.
--verify FOLDER checks an archived output without executing the VM.
"""
import argparse
from collections import Counter, defaultdict
from pathlib import Path
import shutil
import tempfile

from constrained_order_priority import CLIENT, CASES, digest, edges
from priority_constrained_records import (BINDINGS, IMAGES, CONTROLS, FLOAT_CALL, INTERFACE, OWNER,
                                          bindings, dispatch, managed, reference)
from priority_replay import FIELDS, TABLES, ledger, require
from paths import observed_paths
from report import ARCHIVE, priority, rows


# Predecessor ledger plus four capture digests. The independent Y30 pair
# exercises exactly the same checks with a different, isolated library.
EXERCISE = (
    "9efd1561a96b8845e1a753d9f50cf74fd457f788e108289e17ea75607a1c81c7",
    "cc08538f3dab289485ec35cc3ea5830209f2db2916d6fb64e488200c7df38ce2",
    "80d0143b68b5340765237a9577ec3a7826599ec3872ac676dec24e851e7db6d7",
    "896a68601b2fca74535c6c34d3fe9a4790f3774a68afc8bc8c19a9cd5d51cbc2",
    "66ca71662e25466a0ebdd660967880fed58031137680750a9cc97563bcb19ac6",
)
EXPERIMENT_OUTPUTS = {
    "by-task.csv": "4483c44d97f9719661597bc6c2d5c93ea88d5638d50af27c304b70e15b3629a4",
    "changes.csv": "3319d433306252190686c66daa80c1a0ed6d1871b48c784aa12194e0c82fc5e2",
    "declarations.csv": "f74c94653d5d24017a6d5e30341f1ea470fb73136a1b22035a28b098f34e965a",
    "observed-calls.csv": "ecbb8ce855f0a9ace90abeff01535072f4c1753d9c6cc552bf4752a6057e630e",
    "sites.tsv": "509e135427349c1104b0c3fe7d72e3ff54f338adbe80b962bb01820e0b091cc6",
    "images.tsv": "8cca4863c1407d5970cae7ccbe5c216aad943192388d6d24a8cd6b1c128ad7af",
    "inputs.sha256": "518f07c715396f9e782707adc38dccac1c2b161b1edb5ef8868e98140848dd38",
}
OFFICIAL = (
    "299dd66afe37d5a59515b8260d2a59916b56f7422e26f9cf47e456f35505fe95",
    "2a48a40a169352f12f08dd98d5e08c3894b29d17e6705257487f7fa1b39c1a93",
    "05668091780d722a330ad16a14e542832f3e3d379e39c8cdf3b678eb3fa7eaf0",
    "4e5205d2d3f5343a8fd893bfcb848c776ade7d9fdcc325711b346f75243c6d42",
    "f4ab7e7e6847d2514e3a6bdf2484f6d4fbd1840b819c348a6ff03e12ec5baab5",
)
OUTPUTS = {
    "by-task.csv": "6dfec370fcddc5c6086657b5ab71058b5356be838399241897c1e9f861d68c74",
    "changes.csv": "3319d433306252190686c66daa80c1a0ed6d1871b48c784aa12194e0c82fc5e2",
    "declarations.csv": "bdca4d86c819e25ee077adee4323670a8087724ee5a85fc30da0273097a002c8",
    "observed-calls.csv": "ecbb8ce855f0a9ace90abeff01535072f4c1753d9c6cc552bf4752a6057e630e",
    "sites.tsv": "509e135427349c1104b0c3fe7d72e3ff54f338adbe80b962bb01820e0b091cc6",
    "images.tsv": "8cca4863c1407d5970cae7ccbe5c216aad943192388d6d24a8cd6b1c128ad7af",
    "inputs.sha256": "8cabe230c6d163dee051ab5ffc1b7ca7f917fef2f7c88e0434de52e1bf2c61d9",
}
RESULT = "92c36897a1a31c5eb42832a0a6e72d931be80774d0251bf299d623acabb48c8d"
INPUTS = {
    "Priority.dll": CLIENT, "cases.tsv": CASES,
    "trace.tsv": "38f07b40a7d471e860d337e82adb15e1a68db1e722997a3e7563f609a716e6c5",
}
INVENTORY = {
    "priority-sites.csv": "ac7bd97c28f51a9a451bcc0b860579723fc031409c405fca745a5c630acfc068",
    "evidence.csv": "dd99299090f4d7a658135bd446eb33dc49bd7d79c13ba01ee48f497e7f17054a",
}
EXTRA = ("observed-calls.csv", "sites.tsv", "images.tsv", "inputs.sha256")
ASSEMBLY = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
MODULE = "System.Private.CoreLib"
FLOAT_IDS = sorted("GenericNumber/" + row.decode().split("\t")[3] for row in CONTROLS)


def source_lines(pins):
    keys = ("previous/declarations.csv", "before/audit.tsv", "before/managed.tsv",
            "after/audit.tsv", "after/managed.tsv")
    sources = {**INPUTS, **INVENTORY, "sites.tsv": BINDINGS, "images.tsv": IMAGES, **dict(zip(keys, pins))}
    for prefix in ("before", "after"):
        for host in ("plain", "audit"):
            sources[f"{prefix}/{host}.log"] = RESULT
    return "".join(f"{value}  {key}\n" for key, value in sorted(sources.items())).encode()


def check_sources(args, pins):
    require(pins and len(pins) == 5, "formal inputs not yet sealed")
    for name, expected in INPUTS.items():
        require(digest(args.input / name) == expected, "wrong Priority " + name)
    for name, expected in INVENTORY.items():
        require(digest(ARCHIVE / name) == expected, "wrong inventory " + name)
    require(args.index.name == "declarations.csv" and digest(args.index) == pins[0], "wrong predecessor")
    manifest = args.index.with_name("outputs.sha256")
    require(manifest.read_bytes() == manifest_bytes(args.index.parent, TABLES), "wrong predecessor manifest")
    for i, capture in enumerate((args.before, args.after)):
        for host in ("plain", "audit"):
            require(digest(capture / (host + ".log")) == RESULT and not (capture / (host + ".err")).stat().st_size,
                    "failed Priority host")
        for j, name in enumerate(("audit.tsv", "managed.tsv")):
            require(digest(capture / name) == pins[1 + i * 2 + j], f"wrong capture {capture.name}/{name}")


def registered_sites(mapping):
    """Check representative declaration bindings, including Min's floating witness."""
    declaration = {}
    for witness in rows(ARCHIVE / "evidence.csv"):
        name = witness["name"]
        if witness["type"] != INTERFACE or name not in mapping:
            continue
        require(name not in declaration and witness["assembly_identity"] == ASSEMBLY and
                witness["source"] == "compat_priority" and witness["opcode"] == "28", "wrong numeric witness")
        site = FLOAT_CALL if name == "Min" else mapping[name].call()
        caller, il, _, _, _, token = site.decode().strip().split("\t")
        require(witness["caller"] == caller + "#" + token and witness["site"] == il, "wrong registered caller")
        declaration[name] = priority.binding(*(witness[k] for k in (
            "assembly_identity", "type", "member_ref", "call_signature", "instantiation")))
    require(declaration.keys() == mapping.keys(), "missing representative")
    selected = Counter()
    for site in rows(ARCHIVE / "priority-sites.csv"):
        if site["binding"] in declaration.values():
            key = tuple(site[k] for k in ("caller", "site", "opcode", "token", "entry", "method"))
            selected[key, site["binding"]] += 1
    expected = Counter()
    for record in mapping.values():
        expected[tuple(record.call().decode().strip().split("\t")), declaration[record.name]] += 1
    expected[tuple(FLOAT_CALL.decode().strip().split("\t")), declaration["Min"]] += 1
    require(selected == expected, "wrong site binding inventory")


def summary(table):
    counts = defaultdict(Counter)
    for item in table:
        require(item["after"] in FIELDS, "unknown path")
        counts[item["task"]][item["after"]] += 1
    counts["TOTAL"] = sum(counts.values(), Counter())
    return [dict(task=key, declared=str(counter.total()), **{k: str(counter[k]) for k in FIELDS})
            for key, counter in sorted(counts.items())]


def checked_declarations(index, mapping):
    table = list(rows(index))
    require(len(table) == 54602 and summary(table) == list(rows(index.with_name("by-task.csv"))),
            "wrong declaration count or per-task totals")
    required = {}
    for edge in mapping.values():
        for token, owner in ((edge.slot, INTERFACE), (edge.concrete, "System.Int32"), (edge.helper, "System.Math")):
            required[token] = (owner, edge.name)
    selected = {}
    for record in table:
        token = record["tokens"]
        if record["module"] != MODULE or token not in required:
            continue
        owner, op = required[token]
        slot = owner == INTERFACE
        arg = "!0" if slot else "Int32"
        tail = f"1 ({arg})->Int32" if op == "Sign" else f"2 ({arg},{arg})->{arg}"
        require(token not in selected and record["type"] == owner and record["name"] == op and
                record["task"] == "TASK-034" and record["scope"] == "public" and record["kind"] == "method" and
                record["assembly_identity"] == ASSEMBLY and record["static"] == "IL" and record["indexed"] == "1" and
                record["signature"] == "cc=00 arity=0 required=" + tail, "wrong declaration " + token)
        require(slot or (record["after"] == "ORIGINAL" and not record["handler_ids"]), "unexpected physical class")
        selected[token] = record
    require(selected.keys() == required.keys(), "missing physical or interface declarations")
    return table, selected


def project(index, mapping, old, added, folder):
    table, selected = checked_declarations(index, mapping)
    for record in table:
        record["before"] = record["after"]
    changes = []
    actual = []
    services = {call: old_row.decode().split("\t")[3] for old_row, (call, *_) in edges()}
    for name, edge in sorted(mapping.items()):
        count = added[edge.concrete]
        require(not old[edge.slot] and not added[edge.slot] and count == added[edge.helper] and
                count == (4 if name == "Sign" else 5), "unexpected implementation visits")
        for target in (edge.concrete, edge.helper):
            record = selected[target]
            for visits in (old[target], old[target] + added[target]):
                require(observed_paths(record["static"], [], visits) == ["ORIGINAL"], "new physical class")
        record = selected[edge.slot]
        service = "GenericNumber/" + services[edge.call()]
        before = FLOAT_IDS if name == "Min" else [service]
        after = FLOAT_IDS if name == "Min" else []
        require(record["handler_ids"].split() == before and
                observed_paths(record["static"], before, old[edge.slot]) == [record["before"]],
                "prior representative handler changed")
        record["handler_ids"] = " ".join(after)
        record["after"] = "+".join(observed_paths(record["static"], after, old[edge.slot] + added[edge.slot]))
        if record["before"] != record["after"]:
            changes.append(dict(record, prior_handler=service, direct="0", nested="0",
                                sites=f"{edge.method}/{edge.site}/{edge.member}/{count}",
                                implementation=edge.concrete, implementation_returns=str(count)))
        actual.append(dict(entry=OWNER + edge.entry, entry_method=edge.public, outer_il=edge.invoke,
                           method_spec=edge.spec, caller=OWNER + edge.caller, method=edge.method,
                           constrained=edge.constraint, site=edge.site, member=edge.member, operation=name,
                           slot=edge.slot, slot_before=record["before"], slot_after=record["after"],
                           slot_body_returns="0", previous_i4_handler=service, i4_before=str(count), i4_after="0",
                           retained_other_handlers=record["handler_ids"],
                           retained_other_visits=str(sum(CONTROLS.values()) if name == "Min" else 0),
                           implementation=edge.concrete, implementation_before=str(old[edge.concrete]),
                           implementation_added=str(count), helper_il=edge.offset, helper=edge.helper,
                           helper_before=str(old[edge.helper]), helper_added=str(added[edge.helper])))
    require([(row["name"], row["before"], row["after"]) for row in changes] ==
            [("Max", "NATIVE", "UNKNOWN"), ("Sign", "NATIVE", "UNKNOWN")], "wrong interface transitions")
    counts = summary(table)
    ledger.write(folder / "declarations.csv", list(table[0]), table)
    ledger.write(folder / "changes.csv", list(changes[0]), changes)
    ledger.write(folder / "by-task.csv", list(counts[0]), counts)
    ledger.write(folder / "observed-calls.csv", list(actual[0]), actual)
    return counts[-1]


def manifest_bytes(folder, files):
    return "".join(f"{digest(folder / name)}  {name}\n" for name in files).encode()


def verify(folder, pins, hashes):
    require(set(hashes) == set(TABLES + EXTRA), "missing sealed outputs")
    for files, filename in ((TABLES, "outputs.sha256"), (EXTRA, "observations.sha256")):
        expected = "".join(f"{hashes[name]}  {name}\n" for name in files).encode()
        require((folder / filename).read_bytes() == expected, "wrong " + filename)
        for name in files:
            path = folder / name
            if name != "declarations.csv" or path.exists():
                require(digest(path) == hashes[name], "wrong " + name)
    require((folder / "inputs.sha256").read_bytes() == source_lines(pins), "wrong input seals")
    bindings(folder)


def produce(args, pins):
    require(not args.out.exists(), "use a new output directory")
    check_sources(args, pins)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent) as temp:
        work = Path(temp)
        meta = args.metadata or work
        mapping = bindings(meta) if args.metadata else reference(args.input / "Priority.dll", work)
        registered_sites(mapping)
        with (args.before / "audit.tsv").open("rb") as first, (args.after / "audit.tsv").open("rb") as second:
            added_rows = dispatch(first, second, mapping)
        with (args.before / "managed.tsv").open("rb") as first, (args.after / "managed.tsv").open("rb") as second:
            old, added, retained = managed(first, second, mapping, added_rows)
        print(f"PASS exact dispatch replacements=14 retained managed={retained} added={len(added_rows)}", flush=True)
        output = work / "ledger"
        output.mkdir()
        for name in ("sites.tsv", "images.tsv"):
            shutil.copyfile(meta / name, output / name)
        totals = project(args.index, mapping, old, added, output)
        print("TOTAL", *list(totals.values())[1:], flush=True)
        (output / "inputs.sha256").write_bytes(source_lines(pins))
        (output / "outputs.sha256").write_bytes(manifest_bytes(output, TABLES))
        (output / "observations.sha256").write_bytes(manifest_bytes(output, EXTRA))
        check_sources(args, pins)
        hashes = EXPERIMENT_OUTPUTS if args.exercise else OUTPUTS
        verify(output, pins, hashes)
        for name, value in hashes.items():
            print(name, value)
        output.rename(args.out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("input", "index", "before", "after", "out", "metadata", "verify"):
        parser.add_argument("--" + name, type=Path)
    parser.add_argument("--exercise", action="store_true")
    args = parser.parse_args()
    required = (args.input, args.index, args.before, args.after, args.out)
    if args.verify:
        require(not any(required) and not args.metadata, "use --verify with optional --exercise only")
        verify(args.verify, EXERCISE if args.exercise else OFFICIAL,
               EXPERIMENT_OUTPUTS if args.exercise else OUTPUTS)
        print("PASS archive", "isolated experiment" if args.exercise else "batch 42")
    elif all(required):
        produce(args, EXERCISE if args.exercise else OFFICIAL)
        print("PASS", "isolated experiment" if args.exercise else "batch 42")
    else:
        parser.error("provide all input files or only --verify")


if __name__ == "__main__":
    main()
