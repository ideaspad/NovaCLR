"""Recheck TASK-054 bcl-mixed or bcl-signed boundary evidence, read only. No compilation or target DLL execution.

Python 3.11+, PowerShell 7, .NET 10.0.14 x64. Use --help for inputs. The existing
coverage reader in --reader is optional when --calls names its frozen JSONL output.
Pass --typed for the exact src/vm/typed snapshot when replaying an older batch.
Exit 0 on a complete join, 1 on failed validation, 2 on CLI usage errors.
"""
import argparse
import csv
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from typing import NamedTuple

CORE = "System.Private.CoreLib"
CALLS = "2beff65affbf28c1d8148e039281f9b175a3e95590bffff7e64e942bb0b75813"
COLUMNS = "scope assembly_identity type kind name signature".split()


class Batch(NamedTuple):
    folder: str
    summary: str
    sources: str
    converter: str
    declarations: int
    methods: int
    direct: int
    witness: int
    candidates: int
    bitcasts: int
    double_to_int64: int
    single_to_int32: int


# Index follows report.check_capture. The signed migration moves two BitConverter
# methods out of this subset. Both IsNegative methods were ordinary IL candidates.
BATCHES = {
    6: Batch("bcl-mixed",
             "996ddc296e07bcff598d7df858d714bdc088c4ca4fd6982acdf298e43c185218",
             "19b448a9228f35dd59fae9fc448f4e1887574ccc8de9fa1f69223022271eb524",
             "6ed1d80f7877370e8234d70e578cf5415d450247192d0fe07dd316ce8e27233b",
             6786, 7822, 860287, 73010, 6303, 250, 5, 5),
    7: Batch("bcl-signed",
             "e31db595909a7cb5d4618576e6ef97ea1a97f25da9b8d2bf93013c50256a7a7e",
             "0591e5d57a3dd13f2c5d4ea1e0e6b8fbccbec707bf057519e6fbc4626c8785e7",
             "66b92e0cfa096c2e8d2e2c5d804cf8d3837a55a081a4bd2c013e866c37d23cfb",
             6784, 7820, 854017, 72880, 6301, 6901, 680, 5981),
}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def table(path):
    with path.open(encoding="utf8", newline="") as f:
        yield from csv.DictReader(f)


def save(path, fields, rows):
    with path.open("x", encoding="utf8", newline="") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(fields.split())
        writer.writerows(rows)


def identity(r):
    return tuple(r[k] for k in COLUMNS)


def verify_input(opts):
    repo, fresh = opts.repo, opts.fresh
    sys.path.insert(0, str(repo / "tools/compat/bcl_audit"))
    import report
    evidence = repo / "tests/compat/coverage"
    capture, root = fresh / "capture", fresh / "report"
    stage = report.check_capture(capture)
    check(report.ROOT == repo and stage in BATCHES, "wrong repository or stage")
    opts.batch = batch = BATCHES[stage]
    opts.snapshot = snapshot = repo / "docs/evidence" / batch.folder
    check(sha(root / "summary.json") == batch.summary == sha(snapshot / "summary.json"), "unreviewed report")
    check(sha(opts.typed / "bit_converter.cpp") == batch.converter, "wrong conversion table")
    summary = json.loads((snapshot / "summary.json").read_bytes())
    for name in summary["hashes"]:
        check(sha(root / name) == summary["hashes"][name], name)
    check(sha(capture / "priority/managed.tsv") == sha(snapshot / "priority-managed.tsv"), "service drift")
    preflight = json.loads((evidence / "preflight-summary.json").read_bytes())
    check(sha(evidence / "evidence.csv") == preflight["evidence_sha256"], "wrong evidence")
    priority = json.loads((evidence / "priority-summary.json").read_bytes())
    for path, key in [(evidence / "priority-sites.csv", "sites"), (capture / "priority/Priority.dll", "dll"),
                      (capture / "priority/cases.tsv", "cases"), (capture / "priority/trace.tsv", "trace")]:
        check(sha(path) == priority[key + "_sha256"], str(path))
    log = (capture / "priority/audit.log").read_text(encoding="utf8").splitlines()
    check(log == [f"PASS {entry} 5" for entry in priority["entries"]] +
          ["NovaCLR priority methods=7114 rows=35570 exceptions=0"], "audit result drift")
    rows = list(table(root / "ledger.csv"))
    subset = [r for r in rows if r["candidate"] == "review_boundary"]
    check(len(rows) == 54602 and len(subset) == summary["counts"]["review_boundary"] == batch.declarations, "scope")
    check(len(set(map(identity, subset))) == len(subset), "duplicate declaration")
    check(all("NATIVE" in r["observed"] and r["load"] == "LOADED" and r["handler_ids"] for r in subset),
          "missing observed native witness")
    return subset, rows


def metadata(opts, subset):
    tokens = {(r["module"], t) for r in subset for t in r["tokens"].split()}
    loads = {r["file"]: r for r in table(opts.fresh / "capture/loads.csv")}
    for name in {key[0] for key in tokens}:
        file = name + ".dll"
        check(loads[file]["phase"] == "LOADED" and sha(opts.runtime / file) == loads[file]["sha256"], file)
    methods = {(r["module"], r["token"]): r for r in table(opts.fresh / "report/methods.csv")
               if (r["module"], r["token"]) in tokens}
    check(methods.keys() == tokens and len(tokens) == opts.batch.methods, "missing accessor or method")
    selected = opts.out / "metadata-input.csv"
    save(selected, "module token", sorted(tokens))
    meta = opts.out / "metadata.tsv"
    with meta.open("xb") as out:
        subprocess.run(["pwsh", "-NoLogo", "-NoProfile", "-NonInteractive", "-File",
                        Path(__file__).with_name("method_flags.ps1"), "-Runtime", opts.runtime,
                        "-InputFile", selected], stdout=out, timeout=180, check=True)
    seen = set()
    for line in meta.read_text(encoding="utf8").splitlines():
        module, mvid, token, owner, meth, flags, impl, base, il, regions = line.split("\t")
        m = methods[module, token]
        check((module, token) not in seen and m["mvid"].lower() == mvid and m["name"] == meth and
              m["type"].split("+")[-1].split(".")[-1] == owner, f"metadata identity {module}/{token}")
        seen.add((module, token))
        present = il != "-"
        check(present == (m["body"] == "IL") and (not present or len(il) == 2 * int(m["size"])), token)
        check((int(impl, 16) & 0x1000 != 0) == (m["body"] == "InternalCall") and
              (int(flags, 16) & 0x400 != 0) == (m["body"] == "Abstract"), "flag mismatch " + token)
        if m["body"] == "NoBody":
            check(int(impl, 16) & 3 == 3 and base == "System.MulticastDelegate" and
                  meth in {".ctor", "Invoke", "BeginInvoke", "EndInvoke"}, "unproved delegate " + token)
        m.update(flags=flags, impl=impl, base=base, il=il, regions=int(regions))
    check(seen == tokens, "incomplete PE scan")
    for r in subset:
        ms = [methods[r["module"], t] for t in r["tokens"].split()]
        check(ms and all(m["type"] == r["type"] and m["body"] == r["static"] for m in ms), "ledger mismatch")
        r["intrinsic"] = any(m["intrinsic_attribute"] == "True" for m in ms)
        r["flags"] = " ".join(m["flags"] + "/" + m["impl"] for m in ms)
    return methods


def calls(opts):
    if opts.reader:
        file = opts.out / "priority-calls.jsonl"
        with file.open("xb") as f:
            subprocess.run(["dotnet", "exec", "--fx-version", "10.0.14", opts.reader,
                            opts.fresh / "capture/priority/Priority.dll"], stdout=f, check=True, timeout=180)
    else:
        file = opts.calls
    check(sha(file) == CALLS, "wrong SRM reader output")
    with file.open("rb") as f:
        for row in map(json.loads, f):
            if not row.get("entry") and row.get("identity"):
                yield row


def accessors(r, methods):
    """Expand only accessors listed by the mapped MethodSemantics rows."""
    if r["kind"] not in ("property", "event"):
        return
    for token in r["tokens"].split():
        method = methods[r["module"], token]
        op, _, name = method["name"].partition("_")
        check(name == r["name"], "accessor mismatch")
        if r["kind"] == "event":
            check(op in ("add", "remove"), "unsupported event")
            typ = r["signature"]
            if not typ.startswith("class "):
                typ = "class " + typ
            cc = "00" if method["static"] == "True" else "20"
            sig = f"cc={cc} arity=0 required=1 ({typ})->Void"
        else:
            check(op in ("get", "set"), "unsupported property")
            match = re.fullmatch(r"cc=(08|28) arity=0 required=(\d+) \((.*)\)->(.+)", r["signature"])
            check(match, "unsupported property signature")
            kind, count, params, result = match.groups()
            cc = "00" if kind == "08" else "20"
            if op == "set":
                params += ("," if params else "") + result
                count, result = str(int(count) + 1), "Void"
                if "IsExternalInit" in method["signature"]:
                    result = "modreq([System.Runtime]System.Runtime.CompilerServices.IsExternalInit) Void"
            sig = f"cc={cc} arity=0 required={count} ({params})->{result}"
        yield r["assembly_identity"], r["type"], method["name"], sig


def direct(opts, subset, methods):
    from report import priority
    archive = opts.repo / "tests/compat/coverage"
    declarations = {identity(r): n for n, r in enumerate(subset)}
    targets, marked = {}, defaultdict(set)
    for r in table(archive / "evidence.csv"):
        if r["source"] != "compat_priority" or identity(r) not in declarations:
            continue
        n = declarations[identity(r)]
        member = tuple(r[k] for k in ("assembly_identity", "type", "member_ref", "call_signature"))
        check(targets.setdefault(member, n) == n, "ambiguous declaration")
        raw = priority.binding(*member, r["instantiation"])
        marked[n].add((r["caller"], r["site"], r["opcode"], raw))
    check(len(marked) == len(subset), "missing priority evidence")
    for n, r in enumerate(subset):
        for member in accessors(r, methods):
            check(targets.setdefault(member, n) == n, "ambiguous overload")
    refs = {}
    for r in calls(opts):
        member = tuple(r[k] for k in ("identity", "type", "name", "signature"))
        if member in targets:
            raw = priority.binding(*member, r["instantiation"])
            key = tuple(r[k] for k in ("caller", "site", "op", "token", "method"))
            check(key not in refs, "duplicate physical site")
            refs[key] = (targets[member], raw, r["instantiation"])
    active = {}
    for r in table(archive / "priority-sites.csv"):
        visit = tuple(r[k] for k in priority.TRACE)
        key = visit[:4] + visit[5:]
        if key not in refs:
            continue
        n, raw, closed = refs[key]
        check(visit not in active and raw == r["binding"], "physical identity mismatch")
        claim = visit[0] + "#" + visit[5], visit[1], visit[2], raw
        active[visit] = n, closed, claim in marked[n]
    enum = (opts.repo / "src/vm/typed/plan.h").read_text(encoding="utf8").split(
        "enum class Builtin : uint16_t {")[1].split("};")[0]
    names = [name.strip() for name in enum.strip().rstrip(",").split(",")]
    counts = Counter()
    previous = None
    with (opts.fresh / "capture/priority/audit.tsv").open(encoding="utf8") as f:
        for line in f:
            row = tuple(line.rstrip().split("\t"))
            code = int(row[2], 16)
            if code < 65536:
                previous = row
                continue
            if previous in active and code < 131072:
                n, closed, witness = active[previous]
                check(0 < code - 65536 < len(names) and row[0] == previous[0] and row[4:] == previous[4:]
                      and int(previous[1][3:], 16) - int(row[1][3:], 16) in (0, 2, 6, 8), "dispatch pair")
                op = names[code - 65536] + "/" + row[3]
                counts[n, previous, op, closed, witness] += 1
            previous = None
    stats = defaultdict(Counter)
    handlers = defaultdict(set)
    sites, roots = defaultdict(set), defaultdict(set)
    for (n, visit, op, closed, witness), count in counts.items():
        stats[n]["direct"] += count
        sites[n].add(visit[:4] + visit[5:])
        roots[n].add(visit[4])
        if witness:
            handlers[n].add(op)
            stats[n]["witness"] += count
    for n, r in enumerate(subset):
        check(handlers[n] == set(r["handler_ids"].split()), f"wrong witness {r['type']}::{r['name']}")
        r.update(stats[n], sites=len(sites[n]), roots=len(roots[n]))
    save(opts.out / "direct.csv", "row caller site opcode member entry method handler closed marked calls",
         ([n+1, *site, op, closed, int(witness), count]
          for (n, site, op, closed, witness), count in sorted(counts.items())))
    return counts


# Source references relative to src/vm/typed. These identify the observed mechanism,
# not a claim that the full API must stay native, or that all inputs work.
INTERNAL = {
    "06007AD1": ("last_error", "marshal_memory.inc:65-69,236-247"),
    "06007AD2": ("last_error", "marshal_memory.inc:65-69,236-247"),
    "06000548": ("thread_id", "appdomain.cpp:550,811-817,840"),
    "060005EE": ("thread_allocated", "finalization.cpp:38-39 execute.cpp:3110-3111"),
    "06004D40": ("server_gc", "runtime_helper.cpp:235 finalization.cpp:74-75"),
    "0600810D": ("stack_limit", "runtime_helper.cpp:342 execute.cpp:8401"),
}
DIRECT = {
    "060006EB": ("object_type", "bind.cpp:811-812 execute.cpp:9931-9964"),
    "060006EC": ("memberwise_clone", "bind.cpp:808-809 execute.cpp:9965-9973"),
    "06000A81": ("type_from_handle", "bind.cpp:847-850 execute.cpp:10189-10214"),
    "06000B0D": ("type_handle", "runtime_helper.cpp:252-254 execute.cpp:8468-8470"),
    "060088F9": ("module_handle", "runtime_helper.cpp:302-304 execute.cpp:8527-8530"),
    "060005E0": ("keep_alive", "bind.cpp:789-795 execute.cpp:3178-3180"),
    "060009E1": ("string_units", "bind.cpp:237-238 strings.cpp:1490-1495"),
    "060009E2": ("string_units", "bind.cpp:234-235 strings.cpp:1487-1489"),
    "0600810B": ("string_offset", "runtime_helper.cpp:340 execute.cpp:8395-8397"),
    "060080F9": ("rva_array", "runtime_helper.cpp:349-351 execute.cpp:8428-8461"),
    "0600812F": ("rva_span", "bind.cpp:759-762 execute.cpp:10764-10774 linked_execute.inc:326-332"),
    "06008134": ("reference_layout", "runtime_helper.cpp:217-225 execute.cpp:8383-8384"),
    "0600831B": ("dynamic_capability", "runtime_helper.cpp:248-249 execute.cpp:8389-8394"),
    "0600831C": ("dynamic_capability", "runtime_helper.cpp:248-249 execute.cpp:8389-8394"),
    "06003EA9": ("active_thread", "sync_scope_bind.inc:26-30 sync_scope.inc:39-47"),
    "06003E64": ("active_thread", "sync_scope_bind.inc:26-30 sync_scope.inc:52-63"),
    "06003E78": ("active_thread", "sync_scope_bind.inc:26-30 sync_scope.inc:52-63"),
    "06008369": ("bit_cast", "checked_reference.h:146-149 checked_reference.inc:153-156 "
                 "linked_scalar.cpp:296-311 linked_execute.inc:393-395"),
}
DELEGATES = {
    "DelegateCtor": ("delegate_ctor", "delegate_bind.cpp:121-128 execute.cpp:10811-10833"),
    "DelegateAsync": ("delegate_async_throw", "delegate_bind.cpp:129-145 execute.cpp:10872-10876"),
    "DelegateInvoke": ("delegate_invoke", "delegate_bind.cpp:129-145 execute.cpp:11309-11322,11377-11379"),
    "Dynamic": ("delegate_dynamic", "execute.cpp:6986-7004,8645-8648"),
    "TaskValue": ("delegate_task", "task_apm_bind.inc:27-29 task_apm.inc:10-24 execute.cpp:8642-8643"),
}


def category(r):
    token, name, owner = r["tokens"], r["name"], r["type"]
    handler = r["handler_ids"].split("/")[0]
    if r["static"] == "NoBody":  # Confirmed Runtime flag AND delegate base in metadata().
        return ("runtime", *DELEGATES[handler])
    if r["static"] == "InternalCall":
        check(r["module"] == CORE, "unexpected InternalCall image")
        if token in INTERNAL:
            return ("internal", *INTERNAL[token])
        if owner in {"System.Math", "System.MathF"} and handler == "MathScalar":
            return "internal", "platform_math", "math_scalar.cpp:906-948,1157-1187 execute.cpp:9690-9761"
        check(owner == "System.String" and name == ".ctor", "unmapped InternalCall")
        if handler == "StringRepeatCtor":
            return "internal", "string_repeat", "string_bind.cpp:718-720 strings.cpp:1353-1362"
        check(handler == "StringExtraCtor", "wrong String allocation")
        if "*" in r["signature"]:
            return "internal", "string_pointer", "string_bind.cpp:443-453 execute.cpp:6692-6721,6814-6815"
        return "internal", "string_chars", "string_bind.cpp:454-458 execute.cpp:6824-6830"
    if r["static"] == "Abstract":
        return "candidate", "abstract_target", ""
    check(r["static"] == "IL", "unexpected body class")
    if r["module"] == CORE:
        if token in DIRECT:
            return ("vm_source", *DIRECT[token])
        if owner == "System.Runtime.CompilerServices.Unsafe" and handler == "RuntimeHelper":
            site = "checked_reference.h:96-193 checked_reference.inc:1-253 execute.cpp:8308"
            if token == "06008364":
                site += " linked_execute.inc:333-346"
            return "vm_source", "managed_reference", site
        if owner in {"System.Threading.Volatile", "System.Threading.Interlocked"} and handler == "Atomic":
            return "vm_source", "atomic", "atomic_access.h:33-140 execute.cpp:9603-9661"
        if (owner.startswith("System.Runtime.Intrinsics.") or owner.startswith("System.Numerics.Vector")) and \
                handler == "RuntimeHelper" and name in {"IsSupported", "IsHardwareAccelerated", "Count"}:
            site = "hardware.h:163-202 execute.cpp:8315-8324"
            if token in ("06004F37", "060077FE"):
                site += " linked_scalar.cpp:314-318 linked_execute.inc:396-398"
            return "vm_source", "vector_shape" if owner.endswith("`1") else "isa_capability", site
        if owner == "System.String":
            check(name in ("Equals", "EndsWith", "StartsWith"), "unreviewed String method")
            return "candidate", "string_algorithm", "bind.cpp:336-349 strings.cpp:1414-1425,1578-1589"
    if "ORIGINAL" in r["observed"]:
        return "candidate", "mixed_path", ""
    if r["intrinsic"]:
        return "candidate", "intrinsic_unproven", ""
    check(r["kind"] in {"property", "event"}, "unexpected non-accessor")
    return "candidate", "accessor", ""


def services(opts, subset, all_rows):
    from linked_events import parse_events
    from mixed_returns import CASTS
    from scale_meta import _SPECS
    root = opts.fresh / "capture"
    im = next(r["sha256"] for r in table(root / "loads.csv") if r["file"] == CORE + ".dll")
    methods = {r["token"]: r for r in table(opts.fresh / "report/methods.csv") if r["module"] == CORE}
    ctor = methods["06001C3F"]
    check((ctor["type"], ctor["name"], ctor["signature"]) ==
          ("System.PlatformNotSupportedException", ".ctor", "cc=20 arity=0 required=0 ()->Void"),
          "wrong throw target")
    by_token = defaultdict(list)
    for r in all_rows:
        if r["module"] == CORE and r["kind"] != "field":
            for t in r["tokens"].split():
                by_token[t].append(r)
    lines = [line.split("\t") for line in (root / "priority/managed.tsv").read_text(encoding="utf8").splitlines()]
    list(parse_events(lines))
    counts, specs, origins = Counter(), Counter(), Counter()
    for row in lines:
        if row[-1] != "service":
            continue
        entry, source, caller, site, raw, target, token, name, event = row
        m = methods[token]
        check(source == target == im and m["type"] + "::" + m["name"] == name, "service identity")
        claims = by_token.get(token, [])
        check(len(claims) <= 1, "ambiguous service")
        location = claims[0]["candidate"] if claims else "nonpublic"
        closed = ""
        if token == "06008369":
            _, src, dst, method_spec = CASTS[caller]
            check(site == "IL_0001" and raw == method_spec, "wrong cast MethodSpec")
            closed = src + "," + dst
        elif token in {"06008364", "0600812F"}:
            spec, _, closed = _SPECS[token]
            check(raw == spec, "wrong address or span MethodSpec")
        else:
            check(raw == token, "unknown service indirection")
        if closed:
            specs[name + "<" + closed + ">"] += 1
        counts[token, name, location, closed] += 1
        origins[caller, site, raw, token, name, location, closed] += 1
    linked = json.loads((opts.fresh / "report/linked.json").read_bytes())
    batch = opts.batch
    check(sum(counts.values()) == linked["services"] == batch.bitcasts + 68 and
          Counter({k: v for k, v in linked["by_instance"].items() if "ThrowMinMaxException" not in k}) == specs,
          "service instances")
    names = Counter()
    services = Counter()
    for (token, name, location, closed), count in counts.items():
        names[name] += count
        if location == "review_boundary":
            services[token] += count
    check(origins["06000D49", "IL_0001", "2B000235", "06008369", "System.Runtime.CompilerServices.Unsafe::BitCast",
                  "review_boundary", "Double,Int64"] == batch.double_to_int64 and
          origins["06000D4B", "IL_0001", "2B000237", "06008369", "System.Runtime.CompilerServices.Unsafe::BitCast",
                  "review_boundary", "Single,Int32"] == batch.single_to_int32, "signed conversion services")
    check(names == linked["by_service"] and services == {"06008369": batch.bitcasts, "06004F37": 30,
          "060077FE": 4, "06008364": 4, "0600812F": 4}, "wrong service overlap")
    for r in subset:
        r["service"] = services[r["tokens"]] if r["module"] == CORE else 0
    save(opts.out / "services.csv", "caller site operand target name ledger instance events",
         ([*key, count] for key, count in sorted(origins.items())))


def focus(opts, subset, counts):
    core = {r["tokens"]: r for r in subset if r["module"] == CORE}
    overlap = {t: r for t, r in core.items() if r["observed"] == "NATIVE+ORIGINAL"}
    expected = {"06001CD9"}
    if opts.batch.folder == "bcl-mixed":
        expected.update({"06000D49", "06000D4B"})
    check(overlap.keys() == expected, "wrong mixed partition")
    for r in table(opts.snapshot / "mixed-sites.csv"):
        if r["module"] != CORE or r["token"] not in overlap:
            continue
        row = overlap[r["token"]]
        check(r["token"] in expected and (r["type"], r["name"], r["signature"]) ==
              (row["type"], row["name"], row["signature"]), "wrong mixed-site row")
        expected.remove(r["token"])
        check([row[k] for k in ("direct", "witness", "sites", "roots")] ==
              [int(r[k]) for k in ("direct_all", "witness", "physical_sites", "roots")], "mixed-site count")
    check(not expected, "missing mixed-site row")
    casts, types, gettype = Counter(), Counter(), Counter()
    for (n, visit, op, closed, _), count in counts.items():
        r = subset[n]
        if r["module"] != CORE:
            continue
        if r["tokens"] == "060006EB":
            check(visit[3] == "0A000105" and op == "ObjectGetType/00000000", "GetType route")
            types[visit[2]] += count
            gettype[visit] += count
        if r["tokens"] == "06008369":
            check(visit[3].startswith("2B") and op.startswith("RuntimeHelper/4E01"), "BitCast route")
            casts[closed] += count
            if closed == "method<Int32,Int64>":
                check(visit[0] == "Native32Cases::WidthMismatch" and op.endswith("080A"), "negative cast")
    check(types == {"28": 25, "6F": 203} and len(gettype) == 46, "GetType total")
    check(casts == {"method<Int64,Double>": 10, "method<Int32,Single>": 10, "method<Single,Int32>": 10,
                    "method<Double,Int64>": 5, "method<UInt16,Int16>": 5, "method<Int32,Int64>": 5}, "casts")
    check([core[t]["direct"] for t in ("060009E1", "060009E2")] == [258115, 283371], "string units")
    save(opts.out / "casts.csv", "direct_instantiation dispatches",
         ([key, count] for key, count in sorted(casts.items())))
    # The edges below are static facts. Neither their presence nor their resolution proves execution.
    selected = {"060006EB", "06008369", "060009E1", "060009E2", "06000A81"}
    path = opts.fresh / "report/edges.csv"
    with path.open(encoding="utf8", newline="") as f:
        header = f.readline().strip().split(",")
        prefixes = tuple(CORE + "," + token + "," for token in selected)
        edges = list(csv.reader(line for line in f if line.startswith(prefixes)))
    check(len(edges) == 12, "unexpected reference IL edges")
    save(opts.out / "focus-edges.csv", " ".join(header), edges)
    if opts.gettype:
        folder = opts.gettype
        replay = {tuple(line.split("\t")[1:]): int(line.split("\t")[0]) for line in
                  (folder / "replay.tsv").read_text(encoding="utf8").splitlines()}
        check(gettype == replay, "GetType replay mismatch")
        limited = {"List": 3, "Exception": 5, "RuntimeId": 5}
        for tag in ("isolated", "loaded"):
            check(not (folder / (tag + ".managed.tsv")).stat().st_size, "new IL frame in GetType")
            check(sha(folder / (tag + ".priority_plain.log")) == sha(folder / (tag + ".bcl_audit_host.log")),
                  "GetType host mismatch")
            with (folder / (tag + ".results.tsv")).open(encoding="utf8") as f:
                results = list(csv.DictReader(f, delimiter="\t"))
            check(len(results) == 110 and Counter(r["entry"] for r in results if r["abi_status"] != "0")
                  == {k: 5 for k in limited}, "GetType negative inventory")
            for r in results:
                expected = limited.get(r["entry"], 0)
                check(int(r["abi_status"]) == expected and
                      r["actual_or_sentinel"] == ("-2147483648" if expected else r["expected"]), "GetType row")
            dispatch = (folder / (tag + ".dispatch.tsv")).read_text(encoding="utf8").splitlines()
            check(sum("\t10072\t" in line for line in dispatch) == 110, "GetType probe count")


def definition_basis(r, methods):
    # Exact whole-body shapes only. A recursive call somewhere inside an
    # arbitrary method or a branch to a throw helper would not establish this.
    if r["tier"] == "internal":
        return "internal_call"
    if r["tier"] == "runtime":
        return "runtime_delegate"
    if r["module"] == CORE and len(r["tokens"]) == 8:
        token = r["tokens"]
        m = methods[CORE, token]
        self_call = "28" + int(token, 16).to_bytes(4, "little").hex().upper() + "2A"
        if m["il"] == self_call:
            check(m["regions"] == 0 and m["signature"] in {"cc=00 arity=0 required=0 ()->Boolean",
                  "cc=00 arity=0 required=0 ()->Void"} and r["family"] in {"atomic", "isa_capability"},
                  "unexpected self-call")
            return "self_call_ret"
        if m["il"] in {"733F1C00067A", "D02B00001B28810A00066FEF06000626733F1C00067A"}:
            check(m["regions"] == 0 and m["type"] == "System.Runtime.CompilerServices.Unsafe" and
                  r["family"] == "managed_reference", "unexpected throw stub")
            return "platform_throw"
    return "candidate" if r["tier"] == "candidate" else "mechanism_only"


def publish(opts, subset, methods):
    batch = opts.batch
    groups = defaultdict(Counter)
    paths = set()
    fields = ("task scope assembly_identity type kind name signature module tokens static intrinsic flags "
              "observed handler_ids direct witness sites roots service tier family basis source").split()
    for r in subset:
        r["tier"], r["family"], r["source"] = category(r)
        if batch.folder == "bcl-signed":
            r["source"] = r["source"].replace("linked_scalar.cpp:296-311", "linked_scalar.cpp:298-313").replace(
                "linked_scalar.cpp:314-318", "linked_scalar.cpp:316-320")
        if r["service"]:
            check(r["tier"] == "vm_source", "unresolved nested service")
            r["tier"] = "vm_service"
        r["basis"] = definition_basis(r, methods)
        for file in r["source"].split():
            paths.add(file.split(":")[0])
        c = groups[r["tier"], r["family"]]
        c["declarations"] += 1
        for key in ("direct", "witness", "service"):
            c[key] += r[key]
    save(opts.out / "declarations.csv", "row " + " ".join(fields),
         ([i, *(r[k] for k in fields)] for i, r in enumerate(subset, 1)))
    save(opts.out / "groups.csv", "tier family declarations direct witness service",
         ([*key, c["declarations"], c["direct"], c["witness"], c["service"]] for key, c in sorted(groups.items())))
    save(opts.out / "sources.csv", "file sha256", ([p, sha(opts.typed / p)] for p in sorted(paths)))
    basis = Counter(r["basis"] for r in subset)
    check(basis == {"candidate": batch.candidates, "internal_call": 61, "runtime_delegate": 206,
                    "self_call_ret": 81, "platform_throw": 23, "mechanism_only": 112}, "IL shapes")
    save(opts.out / "basis.csv", "basis declarations direct witness service intrinsic",
         ([name, count, *(sum(int(r[k]) for r in subset if r["basis"] == name)
                          for k in ("direct", "witness", "service", "intrinsic"))]
          for name, count in sorted(basis.items())))
    check(sha(opts.out / "sources.csv") == batch.sources,
          "runtime sources differ from the reviewed snapshot")
    check(Counter(r["tier"] for r in subset) == {"candidate": batch.candidates, "internal": 61, "runtime": 206,
          "vm_service": 5, "vm_source": 211}, "boundary classification changed")
    check(sum(r["direct"] for r in subset) == batch.direct and
          sum(r["witness"] for r in subset) == batch.witness, "changed direct dispatch partition")
    print(Counter(r["tier"] for r in subset))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("repo", "fresh", "runtime", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--gettype", type=Path, help="optional completed GetType replay and probe directory")
    parser.add_argument("--typed", type=Path, help="batch-specific src/vm/typed directory (defaults to --repo)")
    reader = parser.add_mutually_exclusive_group(required=True)
    reader.add_argument("--reader", type=Path, help="existing Calls.cs Surface.dll")
    reader.add_argument("--calls", type=Path, help="pre-decoded priority-calls.jsonl")
    opts = parser.parse_args()
    opts.repo = opts.repo.resolve()
    opts.typed = opts.typed or opts.repo / "src/vm/typed"
    opts.out.mkdir(parents=True)
    subset, all_rows = verify_input(opts)
    methods = metadata(opts, subset)
    counts = direct(opts, subset, methods)
    services(opts, subset, all_rows)
    focus(opts, subset, counts)
    publish(opts, subset, methods)
    print("Verified", len(subset), len(methods), sum(counts.values()))


if __name__ == "__main__":
    main()
