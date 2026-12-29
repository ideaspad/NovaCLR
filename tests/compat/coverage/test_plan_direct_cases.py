"""Target identity and source-adapter controls for the direct-case planner."""

from argparse import Namespace
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/compat/coverage"))
import plan_direct_cases as plan


class DirectPlanTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.case = self.root / "Entry.cs.in"
        self.case.write_text("public static class Entry { public static int Run(int i) => i; }", encoding="utf-8")
        self.output = self.root / "plan"
        self.options = Namespace(out=self.output, cases=[self.case], dotnet=Path(sys.executable))
        self.target = {"original": "global::Entry::Run", "entry": "Entry_EntryCases::Run"}

    def test_repeated_inputs_and_output_names_are_rejected(self):
        duplicate = self.root / "ENTRY.cs"
        duplicate.write_text("different", encoding="utf-8")
        for paths in ([self.case, self.case], [self.case, duplicate], [self.root]):
            with self.subTest(paths=paths), self.assertRaisesRegex(ValueError, "duplicate source"):
                plan.sources(paths)

    def test_extra_image_order_follows_the_request(self):
        requested = [("Zeta.dll", "a" * 64), ("Alpha.dll", "b" * 64)]
        with patch.object(plan.dc, "additional_images") as verify:
            argv = plan.implementations(self.options.dotnet, requested)
            self.assertEqual(argv, ["--implementation", *requested[0], "--implementation", *requested[1]])
            _, dependencies, pins = verify.call_args.args
            self.assertEqual(dependencies, ())
            self.assertEqual([name for name, _ in pins[:-2]], list(plan.dc.ASSEMBLIES))
            self.assertEqual(pins[-2:], requested)
            verify.side_effect = ValueError("wrong implementation")
            with self.assertRaisesRegex(ValueError, "wrong implementation"):
                plan.implementations(self.options.dotnet, requested)

    def test_entry_collisions_never_publish_a_partial_plan(self):
        other = self.root / "Other.cs"
        other.write_text("other", encoding="utf-8")
        self.options.cases.append(other)

        def fake(dotnet, jobs, work):
            for job in jobs:
                Path(job["output"]).write_bytes(b"generated")
            return [{"file": Path(job["output"]).name, "targets": [self.target]} for job in jobs]

        with patch.object(plan, "analyze", side_effect=fake):
            with self.assertRaisesRegex(ValueError, "duplicate or invalid target"):
                plan.prepare(self.options)
        self.assertFalse(self.output.exists())

    def test_case_only_owner_or_method_changes_collide(self):
        for entry in ("entry_EntryCases::Other", "Entry_EntryCases::run"):
            row = {"source": "Entry.cs.in", "source_sha256": "pin", "fixture": "Entry.cs",
                   "fixture_sha256": "fixture", "targets": [self.target, {**self.target, "entry": entry}]}
            with self.subTest(entry=entry), self.assertRaisesRegex(ValueError, "duplicate or invalid"):
                plan.targets([row])

    def test_changed_source_before_publication_rejected(self):
        def changed(dotnet, jobs, work):
            self.case.write_bytes(b"other")
            return [{"file": "Entry.cs", "targets": []}]

        with patch.object(plan, "analyze", side_effect=changed):
            with self.assertRaisesRegex(ValueError, "inconsistent analysis"):
                plan.prepare(self.options)
        self.assertFalse(self.output.exists())

    def test_exact_targets_rechecked_against_batch_srm_and_hosts(self):
        def fake(dotnet, jobs, work):
            Path(jobs[0]["output"]).write_bytes(b"generated")
            return [{"file": "Entry.cs", "targets": [self.target]}]

        with patch.object(plan, "analyze", side_effect=fake), contextlib.redirect_stdout(io.StringIO()):
            plan.prepare(self.options)
        fixture = self.output / "cases/Entry.cs"
        args = Namespace(plan=(self.output, plan.digest(self.output / "plan.json")),
                         batch=(self.root, "pin"), dotnet=None)
        entry = self.target["entry"]
        case = {"source": "Z:/old/Entry.cs", "source_sha256": plan.digest(fixture), "folder": "case-0000",
                "entries": [entry], "rows": plan.dc.priority.SAMPLES, "status": "passed"}
        record = {"files_sha256": {"case-0000/priority/Entry.cs": plan.digest(fixture)}, "cases": [case]}
        srm = self.root / "case-0000/priority/srm.out"
        srm.parent.mkdir(parents=True)
        row = {"suite": "priority", "entry": True, "caller": entry}
        srm.write_text(json.dumps(row), encoding="utf-8")
        with patch.object(plan.union, "read_batch", return_value=record), \
                patch.object(plan.union, "local_images", return_value=()) as images, \
                patch.object(plan.union, "check_clients", return_value=[entry]) as clients, \
                contextlib.redirect_stdout(io.StringIO()):
            plan.check(args)
            record["inputs_sha256"] = {"Library.dll": "a" * 64}
            images.return_value = tuple(Path(n) for n in (*plan.dc.ASSEMBLIES, "Library.dll"))
            with self.assertRaisesRegex(ValueError, "implementation list"):
                plan.check(args)
            images.return_value = ()
            for key, value in (("status", "failed"), ("entries", []), ("rows", 1), ("source_sha256", "other")):
                with self.subTest(key=key), patch.dict(case, {key: value}), self.assertRaises(ValueError):
                    plan.check(args)
            clients.return_value = ["WrongCases::Run"]
            with self.assertRaisesRegex(ValueError, "host mismatch"):
                plan.check(args)
            clients.return_value = [entry]
            srm.write_text(json.dumps({**row, "caller": "WrongCases::Run"}), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "SRM"):
                plan.check(args)
            srm.write_text(json.dumps(row), encoding="utf-8")
            plan.check(args)
            fixture.write_bytes(b"changed")
            with self.assertRaisesRegex(ValueError, "changed plan"):
                plan.check(args)


def verify_sdk(dotnet):
    """Exercise SDK semantics explicitly, separate from ordinary offline tests."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        data = root / "inputs"
        data.mkdir()
        original = data / "LiteralCases.cs"
        original.write_bytes(b"public static class LiteralCases { public static int Read(int x) => x; }\r\n")
        (data / "Helper.cs").write_bytes(b"public static class Helper { public static int Run<T>(int i) => i; }")
        (data / "Adapt.cs.in").write_text("""
using Number = System.Int32;
namespace Example;
public static class Entry
{
    // public static int Comment(int x) => x;
    public const string Value = "public static int Literal(int x) => x;";
    public static Number Good(Number value)
    {
        static int Local(int x) => x;
        return Local(value);
    }
    public static int Property => 0;
    public static void Main() { }
    private static int Hidden(int x) => x;
    public static int Wrong(long x) => 0;
    public static int Generic<T>(int x) => x;
    public static int Pointer(ref int x) => x;
    public static int Optional(int x = 0) => x;
    public static long Wide(int x) => x;
    public static class Nested { public static int Inner(int x) => x; }
#if NEVER
    public static int Removed(int x) => x;
#endif
}
public static class Generic<T> { public static int NotClosed(int x) => x; }
""", encoding="utf-8")
        out = root / "fixtures"
        args = Namespace(dotnet=Path(dotnet), cases=[data], out=out)
        plan.prepare(args)
        record = plan.union.read_json(out / "plan.json")
        targets = [target["entry"] for item in record["sources"] for target in item["targets"]]
        plan.require(targets == ["Adapt_EntryCases::Good", "LiteralCases::Read"], "wrong SDK targets")
        plan.require(record["case_args"] == ["--cases", "cases/Adapt.cs", "--cases", "cases/LiteralCases.cs"],
                     "generated argument order")
        plan.require((out / "cases/LiteralCases.cs").read_bytes() == original.read_bytes(), "changed fixture")
        plan.require(not (out / "cases/Helper.cs").exists(), "exported non-entry")
        print("SDK selection verified")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--sdk":
        verify_sdk(sys.argv[2])
    else:
        unittest.main()
