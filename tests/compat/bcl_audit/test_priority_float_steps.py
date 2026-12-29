"""Batch 27 regression tests, including shared physical replay and archive checks."""
from collections import Counter
from pathlib import Path
from struct import pack
import tempfile
import unittest

import priority_float_steps as audit
from priority_replay import CORE_SHA, Migration, TABLES, digest, ledger, physical, signed


batch = audit.migration


def fragment():
    # An old IL root must stay at the same position relative to new calls.
    entry = "Math21Cases::DoubleBounds"
    old = [physical([entry, "IL_0107", "28", "0A002DB3", entry, "06001082"]),
           physical(["System.Double::MinNumber", "IL_0107", "20000", "0600128F", entry, "06001082"])]
    prior = [physical([entry, signed.IMAGE, "06001082", "IL_0107", "0A002DB3",
                       CORE_SHA, "0600128F", "System.Double::MinNumber", kind]) for kind in ("enter", "return")]
    new, current = old.copy(), prior.copy()
    for site in batch.sites:
        token, handler = (audit.STEPS | audit.CONTROLS)[site.key]
        owner, name = site.key.split("_")
        target = f"System.{owner}::{name}"
        inputs = [0, 1, -1, -2147483648, 2147483647]
        if name == "IsEvenInteger":
            inputs = [None] * 50
        elif owner in ("Single", "Double"):
            inputs = [0.125, 0.15625, 0.34375, 0.125, 0.34375]
        elif site.offset not in ("IL_0004", "IL_0013"):
            inputs = [-0.0 if name == "BitIncrement" else 0.0] * 5
        for value in inputs:
            call = site.dispatch("28", site.raw)
            route = site.dispatch("100E5", handler)
            old.extend([call, route])
            if site.key == "Double_IsEvenInteger":
                new.extend([call, route])
                continue
            new.extend([call, site.dispatch("20000", token, target)])
            top = [site.entry, signed.IMAGE, site.caller, site.offset, site.raw, CORE_SHA, token, target]
            fmt = "<f" if "Single" in site.entry else "<d"
            bits = int.from_bytes(pack(fmt, value), "little") if value is not None else None
            children = audit.step_children(site.entry, site.key, bits)
            current.extend(map(physical, [top + ["enter"], *children, top + ["return"]]))
    return old, new, prior, current


class StepTests(unittest.TestCase):
    def test_physical_coverage_and_forwarding(self):
        old, new, prior, current = fragment()
        counts = batch.compare(old, new, prior, current)
        self.assertEqual((len(counts), counts.total()), (18, 180))
        self.assertEqual(sum(a != b for a, b in zip(old, new, strict=True)), 130)
        kinds = Counter(row.rstrip().split(b"\t")[-1] for row in current[len(prior):])
        self.assertEqual(kinds, {b"enter": 744, b"return": 744, b"service": 346})
        changes = batch.changes(counts)
        self.assertEqual(Counter(r["direct"] for r in changes), {"10": 4, "5": 8, "50": 1})
        self.assertEqual({r["tokens"]: r["nested_target"] for r in changes if r["nested_target"]},
                         {"0600126C": "06000642", "0600126D": "06000643",
                          "06001DF4": "060006B7", "06001DF5": "060006B8"})
        self.assertEqual(sum(int(r["nested_count"]) for r in changes), 20)
        self.assertNotIn("0600129A", {r["tokens"] for r in changes})
        self.assertEqual(next(r["sites"] for r in changes if r["tokens"] == "06000643"),
                         "06000701/IL_0004/0A00166F/5 06000701/IL_0047/0A00166F/5")

    def test_zero_sign_and_short_paths(self):
        edges = batch.edges(batch.expected)
        self.assertEqual(edges["06000643", "IL_003E", "0600120F"], 10)
        self.assertEqual(edges["06000642", "IL_0035", "0600120F"], 9)
        self.assertEqual(edges["060006B8", "IL_002E", "06001D97"], 10)
        self.assertEqual(edges["060006B7", "IL_0029", "06001D97"], 9)
        self.assertEqual(edges["06001E22", "IL_0001", "06001E1C"], 50)
        for site in batch.sites:
            if site.offset in ("IL_0047", "IL_003B"):
                self.assertEqual(audit.sample(site, 4), 1 << (63 if site.offset == "IL_0047" else 31))
            elif site.offset in ("IL_0029", "IL_0025"):
                self.assertEqual(audit.sample(site, 4), 0)
        old, new, prior, current = fragment()
        # Swap the first two visits at the same decrement offset. This
        # preserves all row totals but applies the zero exit to +1.
        roots = [i for i, row in enumerate(current) if b"\t06000701\tIL_0013\t" in row]
        a, b, c = roots[0], roots[2], roots[4]
        self.assertLess(b - a, c - b)
        swapped = current[:a] + current[b:c] + current[a:b] + current[c:]
        self.assertRaises(ValueError, batch.compare, old, new, prior, swapped)

    def test_wrong_owner_width_controls_and_raw_operand(self):
        old, new, prior, current = fragment()
        for original, other in ((b"06000643", b"0600126D"), (b"06001DF4", b"0600126C"),
                                (b"MathF::", b"Math::"), (b"00003B0D", b"00003B0C"),
                                (b"06001E22", b"0600129A"), (b"060012C0", b"060012C1"),
                                (b"0600128F", b"0600128C")):
            index = next(i for i, row in enumerate(new) if original in row)
            damaged = new.copy()
            damaged[index] = damaged[index].replace(original, other)
            self.assertRaises(ValueError, batch.compare, old, damaged, prior, current)
        for original, other in ((b"00003B0D", b"00003B0C"), (b"0000120D", b"0000120C"),
                                (b"0A00166F", b"0A001670"), (b"IL_0047", b"IL_0004"),
                                (b"06001085", b"06001082")):
            index = next(i for i, row in enumerate(old) if original in row)
            before, after = old.copy(), new.copy()
            before[index] = before[index].replace(original, other)
            after[index] = after[index].replace(original, other)
            self.assertRaises(ValueError, batch.compare, before, after, prior, current)

    def test_malformed_sequence_and_missing_native_control(self):
        old, new, prior, current = fragment()
        i = next(i for i, row in enumerate(old) if b"00003B0D" in row) - 1
        for left, right in ((old, old), (old, new[:-1]), (old[:-1], new[:-1]), (old[:-2], new[:-2]),
                            (old[:i] + old[i+2:], new[:i] + new[i+2:]),
                            (old + old[i:i+2], new + new[i:i+2])):
            self.assertRaises(ValueError, batch.compare, left, right, prior, current)
        for events in (current[2:] + prior, current[:-1], current + current[-1:],
                       [current[0].replace(b"\n", b"\r\n"), *current[1:]]):
            self.assertRaises(ValueError, batch.compare, old, new, prior, events)
        self.assertRaises(ValueError, batch.compare, old, new, prior[:-1], current)

    def test_nested_identity_and_service(self):
        old, new, prior, current = fragment()
        for marker in (b"\t0600126D\tIL_0001", b"System.MathF::Abs\treturn", b"::IsFinite\tenter",
                       b"::BitCast\tservice", b"::RadiansToDegrees\treturn", b"::IsEvenInteger\tenter"):
            index = next(i for i, row in enumerate(current) if marker in row)
            for field in range(9):
                damaged = current.copy()
                parts = damaged[index].split(b"\t")
                parts[field] = b"unwind\n" if field == 8 else b"wrong"
                damaged[index] = b"\t".join(parts)
                self.assertRaises(ValueError, batch.compare, old, new, prior, damaged)

    def test_classify_by_identity(self):
        def table():
            return [row.copy() for row in audit.DECLARATIONS.values()]

        foreign = dict(table()[0], module="Other")
        delta, tasks = batch.classify([foreign, *table()], batch.expected)
        self.assertEqual((len(delta), tasks["TOTAL"]["NATIVE"], foreign["after"]), (13, 2, "NATIVE"))
        for index in (0, -1):
            for field in ("module", "assembly_identity", "tokens", "type", "name", "signature", "after", "handler_ids"):
                rows = table()
                rows[index][field] = "wrong"
                self.assertRaises(ValueError, batch.classify, rows, batch.expected)
            missing = table()
            missing.pop(index)
            self.assertRaises(ValueError, batch.classify, missing, batch.expected)
            self.assertRaises(ValueError, batch.classify, [*table(), table()[index]], batch.expected)
        self.assertRaises(ValueError, batch.changes, Counter())

    def test_inventory_and_archive_integrity(self):
        first = next(iter(audit.DECLARATIONS.values()))
        self.assertRaises(ValueError, Migration, {"a": first, "b": first}, (), audit.visits, audit.children)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source, out = root / "index.csv", root / "archive"
            out.mkdir()
            ledger.write(source, list(first), list(audit.DECLARATIONS.values()))
            batch.project(source, batch.expected, out)
            outputs = {name: digest(out / name) for name in TABLES}
            batch.verify(out, outputs)
            for name in (*TABLES, "outputs.sha256"):
                path = out / name
                original = path.read_bytes()
                path.write_bytes(original + b"\n")
                self.assertRaises(ValueError, batch.verify, out, outputs)
                path.write_bytes(original)
            (out / "declarations.csv").unlink()
            batch.verify(out, outputs)
            self.assertRaises(ValueError, batch.verify, out, {})

    def test_shared_helper_rejects_invalid_child_specification(self):
        key = "Single_IsEvenInteger"

        def broken(site, visit):
            for child in audit.children(site, visit):
                # Both sides could agree with a mistaken fixture that
                # records a sibling as a parent. Check nesting separately.
                yield [*child[:2], "0600129A", *child[3:]]

        wrong = Migration({key: audit.DECLARATIONS[key]}, (), audit.visits, broken)
        with self.assertRaises(ValueError):
            list(wrong.events(wrong.sites[0], 0))
        edges = batch.edges(batch.expected)
        edges.clear()
        self.assertEqual(batch.edges(batch.expected).total(), 614)


if __name__ == "__main__":
    unittest.main()
