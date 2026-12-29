"""Project a verified integer conversion graph onto the rolling declaration ledger."""
from collections import Counter, defaultdict

from integer_graph_sites import BASE, BITS, CORE, CREATE, NATIVE, observed
from joint_pe import check
from joint_report import records
from observed_targets_metadata import CORE_SHA
from paths import observed_paths
from priority_replay import FIELDS, ledger


TYPE = {
    "06000A81": ("GetTypeFromHandle", "10052", "00000000", 7385, 4360),
    "06000B35": ("op_Equality", "100B1", "0000000E", 2977, 2180),
}
SLOTS = {"0600327C", "0600327D", "0600327E"}
TERMINALS = {"20000": "return", "20001": "unwind"}


def by_task(rows):
    tasks = defaultdict(Counter)
    for row in rows:
        check(row["after"] in FIELDS, "unknown classification")
        tasks[row["task"]][row["after"]] += 1
    tasks["TOTAL"] = sum(tasks.values(), Counter())
    return [dict(task=task, declared=str(value.total()), **{key: str(value[key]) for key in FIELDS})
            for task, value in sorted(tasks.items())]


def declaration_owners(table):
    owners = {}
    for i, row in enumerate(table):
        if row["kind"] == "field":
            continue
        for token in row["tokens"].split():
            key = row["module"], token
            check(key not in owners, "ambiguous physical declaration")
            owners[key] = i
    check(len(table) == 54602 and len(owners) == 50078, "wrong declaration table")
    return owners


def entries(record, prefix):
    # A service, terminal or throw is never a new body. Historical successful
    # scalar calls are single eight-column returns instead of enter/exit pairs.
    return sum(int(record[prefix + name]) for name in ("direct", "nested", "legacy"))


def graph(table, images, folder):
    owners = declaration_owners(table)
    kept, added = Counter(), Counter()
    targets = {}
    for record in records(folder / "definitions.csv.gz"):
        image, tag = record["image"], record["method"]
        node = images[image].assembly, tag
        i = owners.get(node)
        retained, fresh = (entries(record, prefix) for prefix in ("retained_", "added_"))
        if retained or fresh:
            check(images[image].method(tag).ordinary_il(), "actual target without IL")
        if i is not None:
            kept[i] += retained
            added[i] += fresh
        if not fresh:
            continue
        check(image == CORE_SHA and node[0] == CORE and not retained and tag not in targets and
              tag not in SLOTS and not int(record["added_service"]) and not int(record["added_legacy"]),
              "unexpected conversion target")
        check(fresh == int(record["added_return"]) + int(record["added_unwind"]),
              "unbalanced target")
        method = images[image].method(tag)
        if i is None:
            check("TryConvert" in method.name and not record["task"] and not int(record["added_direct"]),
                  "unknown helper")
        else:
            row = table[i]
            check(row["tokens"] == tag and row["type"] == method.owner and row["name"] == method.name and
                  row["kind"] == "method" and row["static"] == "IL" and row["after"] == record["prior"] and
                  row["task"] == record["task"], "wrong declaration for observed target")
            if tag in TYPE:
                name, _, _, _, n = TYPE[tag]
                check(method.full_name == "System.Type::" + name and int(record["added_nested"]) == n and
                      not int(record["added_direct"]), "wrong Type target")
            else:
                check(method.owner in BITS and method.name in CREATE and int(record["added_direct"]) == fresh and
                      method.signature == bytes([16, 1, 1, BITS[method.owner], 30, 0]), "bad creator target")
        targets[tag] = record
    check(len(targets) == 81 and sum(bool(v) for v in added.values()) == 38 and
          sum(added.values()) == 320 + 4360 + 2180, "wrong declaration or internal helper census")
    for i, row in enumerate(table):
        check(bool(kept[i]) == ("ORIGINAL" in row["after"]), "predecessor IL census mismatch")
    return kept, added, targets


def type_controls(folder, targets):
    visits = Counter()
    seen = set()
    for row in records(folder / "siblings.csv.gz"):
        tag = row["method"]
        check(tag in TYPE and row["target"] == CORE_SHA, "wrong Type image")
        _, code, operation, _, _ = TYPE[tag]
        key = tuple(row[k] for k in ("caller", "site", "opcode", "operand", "entry", "caller_method"))
        check(key not in seen and row["handler"] == code and row["operation"] == operation and
              row["before"] == row["after"] and int(row["before"]) > 0, "changed native Type control")
        seen.add(key)
        visits[tag] += int(row["after"])
    check(len(seen) == 1192 and all(visits[tag] == details[3] == int(targets[tag]["native_after"])
                                   for tag, details in TYPE.items()), "missing native Type witnesses")
    return visits


def registrations(creators, hits):
    before, after = defaultdict(set), defaultdict(set)
    observations = []
    routed, direct = Counter(), Counter()
    calls = Counter()
    for (call, owner, argument, outer, handler, code, target), count in hits.items():
        row = creators[call.owner, call.name]
        slot = row["tokens"]
        node = row["module"], slot
        if call.witness:
            before[node].add(handler)
            if code not in TERMINALS:
                after[node].add(handler)
        caller, site, opcode, operand, entry, method = call.visit
        if code in TERMINALS:
            check(owner in BITS and creators[owner, call.name]["tokens"] == target,
                  "wrong implementation or generic operation")
            if call.constrained:
                routed[slot] += count
            direct[target] += count
        else:
            check(not call.constrained and owner not in BITS and handler == NATIVE[code] + "/" + target,
                  "incorrect retained adapter")
        state = TERMINALS.get(code, "native")
        calls[state] += count
        observations.append(dict(entry=entry, caller=caller, method=method, site=site, opcode=opcode,
                                 operand=operand, dispatch_site=call.pc, outer=outer, declared=call.owner,
                                 declaration_module=row["module"], declaration=slot, operation=call.name,
                                 witness=str(int(call.witness)), closed_owner=owner, argument=argument,
                                 old_handler=handler, outcome=state,
                                 implementation=target if code in TERMINALS else "",
                                 retained_handler="" if code in TERMINALS else handler, calls=str(count)))
    check(calls == {"native": 125, "return": 290, "unwind": 30} and
          set(routed) == SLOTS and routed.total() == 125 and len(direct) == 36 and direct.total() == 320,
          "incorrect dispatch totals")
    for row in creators.values():
        token = row["module"], row["tokens"]
        check(row["after"] == "NATIVE" and set(row["handler_ids"].split()) == before[token],
              "wrong registered handler for " + row["type"] + "::" + row["name"])
        changed = row["type"] in BITS or row["type"] == BASE
        check(bool(after[token]) != changed, "missing or spurious native control")
    observations.sort(key=lambda r: tuple(r.values()))
    return after, routed, direct, observations


def transition(row, old, new, handlers):
    check(row["static"] == "IL" and bool(row["handler_ids"]) == ("NATIVE" in row["before"]) and
          "+".join(observed_paths("IL", row["handler_ids"], old)) == row["before"], "bad prior path")
    row["handler_ids"] = " ".join(sorted(handlers))
    row["after"] = "+".join(observed_paths("IL", handlers, old + new))


def roll(table, kept, added, targets, controls, handlers, routed, direct):
    changes = []
    expected = Counter()
    for i, row in enumerate(table):
        row["before"] = row["after"]
        tag = row["tokens"]
        if row["module"] == CORE and (tag in SLOTS or added[i]):
            prior = row["handler_ids"]
            record = targets.get(tag, {})
            if tag in SLOTS:
                check(not kept[i] and not added[i] and row["type"] == BASE and row["name"] in CREATE and
                      row["signature"] == "cc=10 arity=1 required=1 (!!0)->!0", "default body executed")
            elif tag in TYPE:
                _, code, operation, _, _ = TYPE[tag]
                handlers[CORE, tag] = {NATIVE[code] + "/" + operation}
                check(prior in handlers[CORE, tag], "incorrect Type native registration")
            else:
                check(direct[tag] == int(record["added_direct"]) > 0, "wrong concrete root count")
            transition(row, kept[i], added[i], handlers[CORE, tag])
            expected[row["before"], row["after"]] += 1
            changes.append(dict(row, prior_handler=prior, direct=record.get("added_direct", "0"),
                                nested=record.get("added_nested", "0"), returned=record.get("added_return", "0"),
                                unwound=record.get("added_unwind", "0"), slot_dispatches=str(routed[tag]),
                                native_controls=str(controls[tag])))
        check(bool(kept[i] + added[i]) == ("ORIGINAL" in row["after"]), "result IL census mismatch")
    check(expected == {("NATIVE", "ORIGINAL"): 36, ("NATIVE", "UNKNOWN"): 3,
                       ("NATIVE", "NATIVE+ORIGINAL"): 2}, "unexpected path changes")
    return changes


def project(args, app, images, inventory, folder, output):
    table = list(records(args.index))
    check(by_task(table) == list(records(args.index.with_name("by-task.csv"))), "prior by-task mismatch")
    creators = {(row["type"], row["name"]): row for row in table if row["kind"] == "method" and row["name"] in CREATE}
    check(len(creators) == 60, "wrong creator count")
    kept, added, targets = graph(table, images, folder)
    controls = type_controls(folder, targets)
    roots = list(records(folder / "roots.csv.gz"))
    hits = observed(app, creators, inventory, roots, args.before / "audit.tsv", args.after / "audit.tsv")
    handlers, routed, direct, observations = registrations(creators, hits)
    changes = roll(table, kept, added, targets, controls, handlers, routed, direct)
    summary = by_task(table)
    for filename, rows in (("by-task.csv", summary), ("changes.csv", changes),
                           ("declarations.csv", table), ("observed-calls.csv", observations)):
        ledger.write(output / filename, list(rows[0]), rows)
    return summary[-1]
