"""Independent small-tree tests. Run from the checkout root with Python -B."""
import csv
from io import BytesIO
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path.cwd() / "tools/compat/bcl_audit"))

from joint_pe import Image, Method
from joint_report import build_tables, records, replay_into, verify
from joint_stream import Replay
from priority import binding


APP, CORE, OTHER = "a" * 64, "b" * 64, "c" * 64
ENTRY, CHILD, SERVICE = "06000001", "06000002", "06000003"
VISIT = ("Case::Run", "IL_0006", "28", "2B000001", "Case::Run", ENTRY)
OLD = ("Case::Run", "IL_0000", "10001", "00000007", "Case::Run", ENTRY)
NEW = ("Public::Root", "IL_0000", "20000", ENTRY, "Case::Run", ENTRY)
ROOT = ("Case::Run", APP, ENTRY, "IL_0000", "2B000001", CORE, ENTRY, "Public::Root")
INNER = ("Case::Run", CORE, ENTRY, "IL_0000", CHILD, CORE, CHILD, "Help::Body")
VM = ("Case::Run", CORE, ENTRY, "IL_0005", SERVICE, CORE, SERVICE, "Help::Service")
PREFIX = "fe160100001b"


def rows(*items):
    return b"".join(("\t".join(item) + "\n").encode() for item in items)


def events(*inner):
    return rows((*ROOT, "enter"), *inner, (*ROOT, "return"))


def sample():
    return events((*INNER, "enter"), (*INNER, "return"), (*VM, "service"))


class TinyImage:
    # The fixture uses the real PE site's checks, including the operand bytes.
    site = Image.site
    counts = [4] * 64
    version = "1.0"
    mvid = "j"

    def __init__(self, key, name, definitions):
        self.sha, self.assembly, self.methods = key, name, definitions

    def method(self, token):
        return self.methods[token]

    def reference(self, token):
        return ("Body" if token == "0A000002" else "Root", "000001", "")


def method(owner, name, body):
    return Method(owner, name, b"\x00\x00\x01", 0, 0x96, 1, bytes.fromhex(body))


def new_replay(prefix=PREFIX):
    app = TinyImage(APP, "App", {ENTRY: method("Case", "Run", prefix + "280100002b2a")})
    core = TinyImage(CORE, "Lib", {
        ENTRY: method("Public", "Root", "280200000628030000062a"),
        CHILD: method("Help", "Body", "2a"),
        SERVICE: method("Help", "Service", "2a"),
    })
    return Replay(app, {APP: app, CORE: core})


def run_case(new_data, *, old_data=b"", old=OLD, new=NEW, visit=VISIT, prefix=PREFIX, change=None):
    result = new_replay(prefix)
    if change:
        change(result)
    dispatch = result.routes(BytesIO(rows(visit, old)), BytesIO(rows(visit, new)))
    result.consume(dispatch, BytesIO(old_data), BytesIO(new_data), lambda *_: None)
    return result


class JointStreamTests(unittest.TestCase):
    def test_verified_prefix_same_token_and_service_with_body(self):
        data = run_case(sample())
        self.assertEqual(data.counts["added_roots"], 1)
        self.assertEqual(data.calls[True, CORE, ENTRY, "direct"], 1)
        self.assertEqual(data.calls[True, CORE, CHILD, "nested"], 1)
        self.assertEqual(data.calls[True, CORE, SERVICE, "service"], 1)
        self.assertFalse(data.calls[True, CORE, SERVICE, "nested"])
        self.assertFalse(data.calls[True, APP, ENTRY, "direct"])

    def test_direct_no_prefix(self):
        data = run_case(events(), prefix="", visit=(VISIT[0], "IL_0000", *VISIT[2:]))
        self.assertEqual(data.counts["added_rows"], 2)

    def test_only_adjacent_checked_prefix(self):
        for prefix in ("000000000000", "fe160000001b", "fe1601000006", "fe160500001b"):
            with self.subTest(prefix=prefix), self.assertRaises(ValueError):
                run_case(events(), prefix=prefix)
        for label, opcode, operand in (("IL_0005", "28", "2B000001"),
                                       ("IL_0006", "6F", "2B000001"),
                                       ("IL_0006", "28", "2B000002")):
            with self.subTest(label=label, opcode=opcode), self.assertRaises(ValueError):
                run_case(events(), visit=(VISIT[0], label, opcode, operand, *VISIT[4:]))

    def test_renumbered_handler_is_not_a_frame(self):
        changed = (*OLD[:3], "00000009", *OLD[4:])
        result = run_case(b"", new=changed)
        self.assertEqual(sum(result.renumbered.values()), 1)
        self.assertFalse(result.calls)
        with self.assertRaises(ValueError):
            run_case(b"", new=(*changed[:2], "10004", *changed[3:]))

    def test_delegate_invoke_is_not_a_managed_call(self):
        dispatch = (*OLD[:2], "1000A", *OLD[3:])
        result = run_case(b"", old=dispatch, new=dispatch)
        self.assertEqual(sum(result.delegates.values()), 1)
        self.assertFalse(result.calls)
        with self.assertRaisesRegex(ValueError, "delegate dispatch"):
            run_case(events(), old=dispatch)

    def test_unreviewed_callback_and_moved_site(self):
        for event in ("callback", "suspend", "resume"):
            with self.subTest(event=event), self.assertRaisesRegex(ValueError, "unsupported evidence"):
                run_case(events((*INNER, event)))
        with self.assertRaisesRegex(ValueError, "dispatch moved"):
            run_case(events(), old=(OLD[0], "IL_0001", *OLD[2:]))

    def test_same_image_redirected_methoddef(self):
        wrong = (*INNER[:6], SERVICE, VM[-1])
        with self.assertRaisesRegex(ValueError, "invalid local MethodDef"):
            run_case(events((*wrong, "enter"), (*wrong, "return")))

    def test_same_output_wrong_exit(self):
        with self.assertRaisesRegex(ValueError, "wrong dispatch outcome"):
            run_case(events(), new=(*NEW[:2], "20001", *NEW[3:]))

    def test_cross_image_reuse_fails(self):
        wrong = (*INNER[:1], OTHER, *INNER[2:])
        with self.assertRaises(ValueError):
            run_case(events((*wrong, "enter"), (*wrong, "return")))
        wrong = (*ROOT[:5], OTHER, *ROOT[6:])
        with self.assertRaises(ValueError):
            run_case(rows((*wrong, "enter"), (*wrong, "return")))

    def test_non_il_body_fails(self):
        def remove(data):
            data.images[CORE].methods[CHILD] = method("Help", "Body", "")
        with self.assertRaisesRegex(ValueError, "without a real IL"):
            run_case(sample(), change=remove)

    def test_wrong_methodspec_name(self):
        def redirect(data):
            data.app.reference = lambda _token: ("Other", "000001", "")
        with self.assertRaisesRegex(ValueError, "physical method name"):
            run_case(sample(), change=redirect)

    def test_existing_tree_must_preserve_services_and_order(self):
        result = run_case(sample(), old=NEW, old_data=sample())
        self.assertEqual(result.calls[False, CORE, SERVICE, "service"], 1)
        self.assertFalse(result.counts["added_rows"])
        moved = events((*VM, "service"), (*INNER, "enter"), (*INNER, "return"))
        for bad in (moved, events(), sample() + sample()):
            with self.subTest(length=len(bad)), self.assertRaises(ValueError):
                run_case(sample(), old=NEW, old_data=bad)

    def test_legacy_cannot_be_promoted(self):
        data = run_case(rows(ROOT), old=NEW, old_data=rows(ROOT))
        self.assertEqual(data.calls[False, CORE, ENTRY, "legacy"], 1)
        with self.assertRaisesRegex(ValueError, "legacy return"):
            run_case(rows(ROOT))

    def test_truncated_reordered_or_repeated_exit(self):
        for bad in (rows((*ROOT, "enter")), rows((*ROOT, "enter"), (*INNER, "return")),
                    events() + rows((*ROOT, "return")), b""):
            with self.subTest(bad=bad), self.assertRaises(ValueError):
                run_case(bad)

    def test_fault_and_two_unwinds(self):
        fault = (ROOT[0], CORE, CHILD, "IL_0000", "00000000", CORE, CHILD, INNER[-1], "throw")
        data = rows((*ROOT, "enter"), (*INNER, "enter"), fault, (*INNER, "unwind"), (*ROOT, "unwind"))
        failed = (*NEW[:2], "20001", *NEW[3:])
        result = run_case(data, new=failed)
        self.assertEqual(result.calls[True, CORE, CHILD, "throw"], 1)
        self.assertEqual(result.calls[True, CORE, CHILD, "unwind"], 1)
        self.assertEqual(result.calls[True, CORE, ENTRY, "unwind"], 1)
        with self.assertRaisesRegex(ValueError, "without a propagating throw"):
            run_case(data.replace(rows(fault), b""), new=failed)


class CompactTests(unittest.TestCase):
    def setUp(self):
        space = tempfile.TemporaryDirectory()
        self.addCleanup(space.cleanup)
        self.root = Path(space.name)
        self.before, self.after, self.out = (self.root / tag for tag in ("before", "after", "out"))
        for folder in (self.before, self.after, self.out):
            folder.mkdir()
        self.index, self.inventory = self.root / "decl.csv", self.root / "sites.csv"
        self.index.write_text("module,kind,tokens,type,name,static,assembly_identity,signature,task,after\n"
                              "Lib,method,06000002,Help,Body,IL,Facade,()->Void,TASK-001,NATIVE\n",
                              encoding="utf8")
        self.other = ("Case::Run", "IL_000C", "28", "0A000002", "Case::Run", ENTRY)
        self.handler = (self.other[0], self.other[1], *OLD[2:])
        self.identity = binding("Facade", "Help", "Body", "()->Void", "")
        with self.inventory.open("w", encoding="utf8", newline="") as stream:
            writer = csv.writer(stream)
            writer.writerow(("caller", "site", "opcode", "token", "entry", "method", "binding"))
            writer.writerow((*self.other, self.identity))
        for folder, record, calls in ((self.before, OLD, b""), (self.after, NEW, sample())):
            (folder / "audit.tsv").write_bytes(rows(VISIT, record, self.other, self.handler))
            (folder / "managed.tsv").write_bytes(calls)
        self.data = new_replay()
        self.data.app.methods[ENTRY] = method("Case", "Run", PREFIX + "280100002b00280200000a2a")
        replay_into(self.out, self.data, self.before, self.after)

    def project(self):
        return build_tables(self.out, self.data, {"Priority.dll": APP}, self.index,
                            self.inventory, self.before, self.after)

    def test_mixed_by_signature_not_handler_id(self):
        summary = self.project()
        self.assertEqual(verify(self.out), summary)
        self.assertEqual(summary["mixed_definitions"], 1)
        self.assertEqual(summary["added_definitions"], 2)
        table = {row["method"]: row for row in records(self.out / "definitions.csv.gz")}
        self.assertEqual(table[CHILD]["observation"], "MIXED")
        self.assertEqual(table[SERVICE]["observation"], "")
        self.assertEqual(table[ENTRY]["observation"], "IL_OBSERVED")

    def test_sibling_signature_must_be_exact(self):
        text = self.inventory.read_text(encoding="utf8")
        overloaded = binding("Facade", "Help", "Body", "(String)->Void", "")
        self.inventory.write_text(text.replace(self.identity, overloaded), encoding="utf8")
        self.assertEqual(self.project()["mixed_definitions"], 0)

    def test_zero_additions_still_round_trip(self):
        (self.after / "audit.tsv").write_bytes((self.before / "audit.tsv").read_bytes())
        (self.after / "managed.tsv").write_bytes(b"")
        self.data = new_replay()
        replay_into(self.out, self.data, self.before, self.after)
        result = self.project()
        self.assertEqual(verify(self.out), result)
        self.assertEqual(result["added_definitions"], 0)
        self.assertEqual(result["records"]["added_rows"], 0)

    def test_missing_native_adjacency(self):
        (self.after / "audit.tsv").write_bytes(rows(self.other))
        with self.assertRaisesRegex(ValueError, "missing native dispatch"):
            self.project()

    def test_manifest_or_table_tamper(self):
        self.project()
        with self.assertRaisesRegex(ValueError, "unexpected compact"):
            verify(self.out, "0" * 64)
        (self.out / "renumbered.csv").write_text("wrong\n", encoding="utf8")
        with self.assertRaisesRegex(ValueError, "wrong digest"):
            verify(self.out)


if __name__ == "__main__":
    unittest.main()
