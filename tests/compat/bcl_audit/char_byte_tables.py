"""TASK-054. Compare CoreLib Char byte tables and trace the Span dependencies independently.

python -B tests/compat/bcl_audit/char_byte_tables.py --hosts DIR --runtime FX --out NEW [--before OLD]
SDK 10.0.403, Windows x64 .NET 10.0.14. DIR must contain priority_plain.exe,
bcl_audit_host.exe, bcl_core_field_data.exe and bcl_linked_byte_table.exe.
Standalone builds may omit bcl_ on the last two tools. OLD optionally supplies
the two pre-migration hosts. Mismatch, missing input or build failure exits nonzero.
The table getter delegates run only on Microsoft's reference runtime.
"""
import argparse
from pathlib import Path
import subprocess

from decimal_cases import CORE, INPUTS, PROJECT, answers, digest, invoke
from external_cases import build
from migration import require
from scalar_cases import framework


NAMES = ("ArrayItem", "Slice", "Stack", "Bounds", "ReadOnly", "Length", "Mutable")
OWNER = "System.ReadOnlySpan`1::"
ITEM = "06001CD9"
LENGTH = "06001CDA"


def prepare(out, reader, evaluator, core):
    source = Path(__file__).with_name("CharByteTables.cs").read_text(encoding="utf-8")
    caller = build(out / "caller", "CharByteTables", source, "<OutputType>Exe</OutputType>" + PROJECT)
    proc = subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", caller, out],
                          capture_output=True, timeout=90, check=True)
    (out / "oracle.tsv").write_bytes(proc.stdout)
    path, getters, body, *metadata = proc.stderr.decode("utf8").splitlines()
    require(digest(Path(path)) == CORE, "reference CoreLib mismatch")
    require(getters.split("\t") == [ITEM, LENGTH, "886", "0", "027B1E08000A2A"], "getter drift")
    (out / "sites.tsv").write_text("\n".join([getters, body, *metadata]) + "\n", encoding="ascii")
    rows, sites, tables = {}, {}, {}
    triples = []
    for entry, line in zip(NAMES, proc.stdout.decode("ascii").splitlines(), strict=True):
        owner, method, *values = line.split("\t")
        require((owner, method) == ("Entry", entry) and len(values) == len(INPUTS), "result inventory")
        rows[entry] = list(map(int, values))
    for line in metadata:
        if line.startswith("SITE\t"):
            _, name, method, il, raw, token, member = line.split("\t")
            if name == "Mutable":
                continue
            wanted = (LENGTH, "get_Length") if name == "Length" else (ITEM, "get_Item")
            require((token, member) == wanted and name not in sites, "wrong getter " + name)
            sites[name] = (method, il, raw, token, OWNER + member)
        else:
            getter, name, field, size, il = line.split("\t")
            require(getter not in tables and field.startswith("04") and il.startswith("7F"), name)
            table = out / (getter + ".bin")
            require(table.stat().st_size == int(size), "table size mismatch " + name)
            tables[getter] = table
            triples.extend([getter, field, table])
    require(tuple(sites) == NAMES[:-1], "wrong site count")
    require(set(tables) == {"06000E17", *(f"{i:08X}" for i in range(0x06003392, 0x0600339E))},
            "Char and CharUnicodeInfo table inventory")
    comparison = subprocess.run([reader, core, *(x for item in tables.items() for x in item)],
                                capture_output=True, timeout=180)
    (out / "tables.log").write_bytes(comparison.stdout + comparison.stderr)
    require(comparison.returncode == 0 and b"PASS CoreLib byte tables=13 bytes=38671" in comparison.stdout,
            "byte table mismatch, see tables.log")
    folded = subprocess.run([evaluator, core, *triples], capture_output=True, timeout=180)
    (out / "initializer.log").write_bytes(folded.stdout + folded.stderr)
    require(folded.returncode == 0 and b"PASS 13 tables, 38671 bytes" in folded.stdout and
            b"PASS 13 rejections and recoveries" in folded.stdout and
            b"PASS 13 frames, 4 mutations each" in folded.stdout, "initializer mismatch, see initializer.log")
    print("PASS 13 CoreLib byte tables, 38671 bytes, 13 IL and 52 frame mutations", flush=True)
    return caller, rows, sites, bytes.fromhex(body)


def helper_events(entry, failure):
    if not failure:
        return [[entry, CORE, ITEM, "IL_0016", "2B0004B3", CORE, "06008364",
                 "System.Runtime.CompilerServices.Unsafe::Add", "service"]]
    name = "System.ThrowHelper::ThrowIndexOutOfRangeException"
    helper = [entry, CORE, ITEM, "IL_0009", "06002449", CORE, "06002449", name]
    return [helper + ["enter"],
            [entry, CORE, "06002449", "IL_0000", "060015B8", CORE, "060015B8",
             "System.IndexOutOfRangeException::.ctor", "service"],
            [entry, CORE, "06002449", "IL_0005", "00000000", CORE, "06002449", name, "throw"],
            helper + ["unwind"]]


def check(hosts, out, label, images, caller, rows, sites, route):
    actual, dispatch, trace = invoke(hosts, out, label, images, caller, rows)
    client = digest(caller)
    events = []
    for name, values in rows.items():
        entry = "Entry::" + name
        selected = [line for line in dispatch if line[4] == entry]
        if name == "Mutable":
            require([actual[name, x] for x in INPUTS] == [(v, 0) for v in values], label + " mutable")
            require(sum(line[2:4] == ["10087", "000D0000"] for line in selected) == 10, "mutable route")
            continue
        expected = answers(name, values, "reject") if route == "reject" else [(v, 0) for v in values]
        if label.endswith("readonly-store") and name == "ReadOnly":
            # The verifier reports a readonly ByteAddress store as unsupported.
            expected = answers(name, values, "reject")
            log = (out / (label + ".priority_plain.log")).read_bytes()
            require(log.count(b"readonly byte address") == len(INPUTS), label + " wrong failure")
        require([actual[name, x] for x in INPUTS] == expected, f"{label}/{name} status, value or sentinel")
        if expected[0][1]:
            require(not selected, f"{label}/{name} rejected method ran")
            continue
        method, il, raw, token, target = sites[name]
        projected = []
        for x in INPUTS:
            projected.append([entry, il, "28", raw, entry, method])
            if route == "legacy":
                op = "00020000" if token == LENGTH else "000D0000"
                projected.append([entry, il, "10087", op, entry, method])
                continue
            unwind = name == "Bounds" and x not in (0, 1)
            projected.append([target, il, "20001" if unwind else "20000", token, entry, method])
            frame = [entry, client, method, il, raw, CORE, token, target]
            events.append(frame + ["enter"])
            if token == ITEM:
                events.extend(helper_events(entry, unwind))
            events.append(frame + ["unwind" if unwind else "return"])
        require([line for line in selected if line[1] == il] == projected, f"{label}/{name} dispatch")
    observed = [s.split("\t") for s in trace.read_text(encoding="ascii").splitlines()]
    require(observed == events, label + " managed path")
    print("PASS", label, len(actual), "rows", len(events), "events", flush=True)


def verify(hosts, runtime, out, before):
    fx = framework(runtime)
    out.mkdir(parents=True)
    reader, evaluator = (hosts / tool for tool in ("bcl_core_field_data.exe", "bcl_linked_byte_table.exe"))
    if not reader.exists() and not evaluator.exists():
        reader = hosts / "core_field_data.exe"
        evaluator = hosts / "linked_byte_table.exe"
    caller, rows, sites, body = prepare(out, reader, evaluator, fx[1])
    paths = [caller, *fx, reader, evaluator, Path(__file__), Path(__file__).with_name("CharByteTables.cs")]
    for root in ([hosts, before] if before else [hosts]):
        paths.extend(root / exe for exe in ("priority_plain.exe", "bcl_audit_host.exe"))
    hashes = {p: digest(p) for p in paths}
    (out / "inputs.sha256").write_text("".join(f"{h}  {p.parent.name}/{p.name}\n" for p, h in hashes.items()),
                                       encoding="utf-8")
    if before:
        check(before, out, "before", fx, caller, rows, sites, "legacy")
    for label, images, route in (("full", fx, "managed"), ("no-core", fx[:1], "reject"),
                                 ("no-facade", fx[1:], "legacy"), ("absent", [], "legacy")):
        check(hosts, out, label, images, caller, rows, sites, route)

    original = caller.read_bytes()
    require(body.endswith(b"\x47\x17\x58\x2a") and original.count(body) == 1, "readonly IL drift")
    changed = out / "store.dll"
    # Keep the same return and replace ldind.u1 / ldc.i4.1 / add with a store through the borrow.
    changed.write_bytes(original.replace(body, body[:-4] + b"\x17\x52\x17\x2a"))
    probes = {key: rows[key] for key in ("ReadOnly", "Slice")}
    if before:
        check(before, out, "before-readonly-store", fx, changed, probes, sites, "legacy")
    check(hosts, out, "readonly-store", fx, changed, probes, sites, "managed")
    check(hosts, out, "restored", fx[::-1], caller, rows, sites, "managed")
    require(all(digest(p) == h for p, h in hashes.items()), "input drift")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("hosts", "runtime", "out"):
        parser.add_argument("--" + arg, type=Path, required=True)
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    verify(args.hosts.resolve(), args.runtime.resolve(), args.out.resolve(), args.before and args.before.resolve())
