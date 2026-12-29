"""Synthetic rejection tests for the independent managed target comparison."""
from collections import Counter
from pathlib import Path
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import observed_targets as audit
from observed_targets_bindings import Bindings, PRIORITY, declaration_map
from observed_targets_events import Observations, dispatch_rows, native_hits
from observed_targets_metadata import CORE, CORE_SHA, VB, VB_SHA, digest, signed


ROOT = ("Caller::Entry", signed.IMAGE, "06000001", "IL_0003", "0A000001", CORE_SHA, "06000020", "API::Call")
CHILD = (ROOT[0], CORE_SHA, ROOT[6], "IL_0010", "2B000007", CORE_SHA, "06000022", "API::Get")
SERVICE = (*CHILD[:3], "IL_0017", "06000024", CORE_SHA, "06000024", "API::Helper")
DISPATCH = (ROOT[0], *ROOT[2:5], *ROOT[6:8], "return")


def wire(*fields):
    return ("\t".join(fields) + "\n").encode()


def frames():
    return [(*ROOT, "enter"), (*CHILD, "enter"), (*CHILD, "return"), (*SERVICE, "service"), (*ROOT, "return")]


def bindings():
    fake = object.__new__(Bindings)
    methods = {}
    fake.calls = {}
    for row in (ROOT, CHILD, SERVICE):
        module = PRIORITY if row[1] == signed.IMAGE else CORE
        owner, name = row[7].split("::")
        methods[CORE, row[6]] = [owner, name, "sig", row[6], "IL", "", False, 12]
        fake.calls[(module, row[2]), row[3]] = ("call", row[4], "", [row[6]])
    # Same number and same name in another image. Only the IL binding decides.
    methods[VB, CHILD[6]] = methods[CORE, CHILD[6]].copy()
    fake.graph = SimpleNamespace(methods=methods)

    def resolve(caller, op, spec, ref):
        return "direct", (CORE, ref[0], (), ("Byte",) if ref[0] == CHILD[6] else ())

    fake.instances = SimpleNamespace(resolve=resolve)
    return fake


class TargetTests(unittest.TestCase):
    def test_calls_and_service(self):
        observed = Observations(bindings())
        observed.read(frames(), [DISPATCH])
        counted = audit.totals(observed)
        self.assertEqual(len(counted), 2)
        self.assertEqual(counted[CORE, ROOT[6]], {"direct": 1, "returned": 1})
        self.assertEqual(counted[CORE, CHILD[6]], {"nested": 1, "returned": 1})
        self.assertEqual(observed.services.total(), 1)
        self.assertNotIn((CORE, SERVICE[6]), counted)
        self.assertEqual({v.target[3] for v in observed.visits if v.node[1] == CHILD[6]}, {("Byte",)})

    def test_service_event_does_not_add_another_visit_to_same_token(self):
        observed = Observations(bindings())
        events = frames()
        events[3] = (*CHILD, "service")
        observed.read(events, [DISPATCH])
        self.assertEqual(audit.totals(observed)[CORE, CHILD[6]]["nested"], 1)
        self.assertEqual(observed.services[CORE, CHILD[6], (), ("Byte",)], 1)

    def test_wrong_module_definition_operand_and_site(self):
        for column, bad in ((5, "a" * 64), (5, VB_SHA), (7, "API::Other"), (4, "2B000005"),
                            (3, "IL_0005"), (6, ROOT[6]), (1, VB_SHA)):
            with self.subTest(column=column, bad=bad):
                items = [list(row) for row in frames()]
                for i in (1, 2):
                    items[i][column] = bad
                with self.assertRaises(ValueError):
                    Observations(bindings()).read(items, [DISPATCH])

    def test_no_body_or_unclosed_spec(self):
        fake = bindings()
        fake.graph.methods[CORE, CHILD[6]][4] = "InternalCall"
        with self.assertRaisesRegex(ValueError, "missing IL body"):
            Observations(fake).read(frames(), [DISPATCH])
        fake = bindings()
        fake.instances.resolve = lambda *args: ("direct", (CORE, ROOT[6], (), ("!!0",)))
        with self.assertRaisesRegex(ValueError, "open IL"):
            Observations(fake).read(frames(), [DISPATCH])

    def test_wrong_termination_or_dispatch(self):
        for events, routes in ((frames()[:-1], [DISPATCH]), (frames(), []), (frames(), [DISPATCH] * 2),
                               (frames(), [(*DISPATCH[:-1], "unwind")]), ([CHILD], [])):
            with self.assertRaises(ValueError):
                Observations(bindings()).read(events, routes)

    def test_unwinds_are_not_returns(self):
        fault = (ROOT[0], CORE_SHA, CHILD[6], "IL_0007", "00000000", *CHILD[5:], "throw")
        events = [*frames()[:2], fault, (*CHILD, "unwind"), (*ROOT, "unwind")]
        observed = Observations(bindings())
        observed.read(events, [(*DISPATCH[:-1], "unwind")])
        self.assertEqual(audit.totals(observed)[CORE, CHILD[6]], {"nested": 1, "unwound": 1})
        self.assertEqual(observed.faults["throw"], 1)

    def test_legacy_child_requires_its_parent(self):
        observed = Observations(bindings())
        observed.read([CHILD, ROOT], [DISPATCH])
        self.assertEqual(audit.totals(observed)[CORE, CHILD[6]]["legacy"], 1)
        with self.assertRaisesRegex(ValueError, "legacy"):
            Observations(bindings()).read([ROOT, CHILD], [DISPATCH])

    def test_dispatch_cannot_change_caller(self):
        start = wire(ROOT[0], ROOT[3], "28", ROOT[4], ROOT[0], ROOT[2])
        route = wire(ROOT[7], ROOT[3], "20000", ROOT[6], ROOT[0], ROOT[2])
        self.assertEqual(list(dispatch_rows([start, route])), [DISPATCH])
        for records in ([route], [start, route.replace(b"IL_0003", b"IL_0004")]):
            with self.assertRaises(ValueError):
                list(dispatch_rows(records))

    def test_same_handler_distinct_overloads(self):
        calls, sites = [], {}
        for i, token in enumerate(("06000022", "06000023")):
            pos, raw = f"IL_00{i}1", f"2B00000{i + 1}"
            calls.extend((wire(ROOT[0], pos, "28", raw, ROOT[0], ROOT[2]),
                          wire(ROOT[0], pos, "10087", "00140000", ROOT[0], ROOT[2])))
            sites[ROOT[2], pos, "28", raw] = CORE, token, (), ("Byte",)
        names = {"10087": "Binary"}
        hit = native_hits(calls, sites, names, {(PRIORITY, ROOT[2]): ROOT[0]})
        self.assertEqual(len(hit), 2)
        self.assertEqual({k[-1][1] for k in hit}, {"06000022", "06000023"})
        with self.assertRaisesRegex(ValueError, "missing native"):
            native_hits(calls[:-1], sites, names, {(PRIORITY, ROOT[2]): ROOT[0]})

    def test_token_collision_and_accessor_identity(self):
        nodes = [(CORE, ROOT[6]), (CORE, CHILD[6])]
        row = dict(assembly_identity="Reference, Version=10.0.0.0", type="API", kind="property", name="Item",
                   signature="index", module=CORE, tokens=ROOT[6] + " " + CHILD[6])
        graph = SimpleNamespace(
            methods=bindings().graph.methods,
            resolve=lambda asm, owner: CORE,
            find=lambda *args: nodes if args == ("Reference", "API", "property", "Item", "index") else [])
        self.assertEqual(declaration_map(graph, [row]), {nodes[0]: 0, nodes[1]: 0})
        for changed in (dict(row, module=VB), dict(row, tokens=ROOT[6]), dict(row, signature="other")):
            with self.assertRaisesRegex(ValueError, "declaration binding"):
                declaration_map(graph, [changed])
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            declaration_map(graph, [row, row])

    def test_existing_native_unknown_and_original_claims(self):
        values = ["NATIVE", "UNKNOWN", "ORIGINAL", "NATIVE+ORIGINAL", "UNKNOWN"]
        table = [dict(task="TASK-034", static="IL", after=state, handler_ids="X" if "NATIVE" in state else "",
                      module=CORE, tokens=f"0600000{i}") for i, state in enumerate(values)]
        owners = {(CORE, item["tokens"]): i for i, item in enumerate(table)}
        owners[CORE, "06000008"] = 1
        visits = {node: Counter(nested=5) for node, i in owners.items() if i != 4}
        native = {i: Counter(X=1) for i in (0, 2, 3)}
        counts, changes, tasks = audit.classify(table, owners, visits, native)
        self.assertEqual(changes, {0: "NATIVE+ORIGINAL", 1: "ORIGINAL", 2: "NATIVE+ORIGINAL"})
        self.assertEqual(counts[1]["nested"], 10)
        self.assertEqual(tasks["TOTAL"]["checked_NATIVE+ORIGINAL"], 3)
        self.assertEqual(tasks["TOTAL"]["checked_UNKNOWN"], 1)
        self.assertEqual([r["after"] for r in table], values)
        with self.assertRaisesRegex(ValueError, "missing managed"):
            audit.classify(table, owners, {}, {})
        with self.assertRaisesRegex(ValueError, "wrong native handler"):
            audit.native_evidence(table, owners, {0}, {})

    def test_manifest_cannot_be_replaced_with_the_tables(self):
        with TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in audit.TABLES:
                (folder / name).write_bytes(name.encode())
            path = folder / "outputs.sha256"
            path.write_bytes(audit.manifest(folder))
            with patch.dict(audit.MANIFESTS, {"test": digest(path)}, clear=True):
                self.assertEqual(audit.verify(folder), "test")
                (folder / "targets.csv").write_bytes(b"other")
                with self.assertRaisesRegex(ValueError, "changed comparison"):
                    audit.verify(folder)
                path.write_bytes(audit.manifest(folder))
                with self.assertRaisesRegex(ValueError, "unreviewed"):
                    audit.verify(folder)

    def test_pair_by_content_and_require_both_clean_results(self):
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            index, dispatch, managed = (root / name for name in ("declarations.csv", "audit.tsv", "managed.tsv"))
            for file in (index, dispatch, managed):
                file.write_bytes(file.name.encode())
            for program in ("audit", "plain"):
                (root / f"{program}.log").write_bytes(b"ok")
                (root / f"{program}.err").write_bytes(b"")
            pair = tuple(map(digest, (index, dispatch, managed)))
            with patch.object(signed, "RESULT", digest(root / "plain.log")), \
                    patch.dict(audit.CAPTURES, {"A": pair}, clear=True):
                self.assertEqual(audit.batch(index, root), "A")
                for file in (index, dispatch, managed, root / "audit.err", root / "plain.log"):
                    raw = file.read_bytes()
                    file.write_bytes(b"other")
                    with self.subTest(file=file.name), self.assertRaises(ValueError):
                        audit.batch(index, root)
                    file.write_bytes(raw)


if __name__ == "__main__":
    unittest.main()
