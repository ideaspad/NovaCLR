"""Validate trace rejection rules independently of the production fixture."""

import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[2] / "tools/compat/coverage"))
import delegate_refs
import priority
import srm
import span_refs
import numeric_refs
import isa_refs
import isa_pointer_refs
from evidence import KEY, compare_candidate, probe_archives, resolve, traced_sites


ENTRY = "ObjectCases::Probe"
IDENTITY = "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a"
METHOD = "06000005"
CALL = dict(suite="priority", caller="Base::Read", method=METHOD, site="IL_0002",
            op="73", token="0A000002", identity=IDENTITY, flags=0,
            type="System.ArgumentException", name=".ctor",
            signature="cc=20 arity=0 required=1 (String)->Void", instantiation="")
TRACE = dict(caller=CALL["caller"], method=METHOD, site=CALL["site"], entry=ENTRY,
             opcode=CALL["op"], token=CALL["token"])
WRAPPER = dict(caller=ENTRY, method="06000001", entry=True)


class PriorityChecks(unittest.TestCase):
    def test_delegate_slots(self):
        data = delegate_refs.archived()
        bindings = delegate_refs.bindings()
        base, multi = bindings["delegate_base"], bindings["delegate_multi"]
        self.assertEqual((len(base), len(multi)), (3, 6))
        # Same caller, IL offsets and tokens, but different declaring types.
        self.assertLess({b[:3] for b in base}, {b[:3] for b in multi})
        self.assertTrue(base.isdisjoint(multi))
        for mode, sites in data["sites"].items():
            with self.assertRaisesRegex(ValueError, "incomplete delegate"):
                delegate_refs.verify_sites(mode, sites[:-1], data["tokens"], data["trace"])
            token = sites[0]["token"]
            trace = [line for line in data["trace"] if line.split("\t")[3] != token]
            with self.assertRaisesRegex(ValueError, "delegate trace mismatch"):
                delegate_refs.verify_sites(mode, sites, data["tokens"], trace)

    def test_probe_batch(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            self.assertEqual(probe_archives(folder), priority.ARCHIVE)
            changed = folder / delegate_refs.ARCHIVE.name
            data = delegate_refs.archived()
            data["native"] = "a" * 64
            changed.write_text(json.dumps(data), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "incomplete explicit"):
                probe_archives(folder)
            for name in ("priority-summary.json", "priority-sites.csv", srm.ARCHIVE.name,
                         span_refs.ARCHIVE.name, numeric_refs.ARCHIVE.name, isa_refs.ARCHIVE.name,
                         isa_pointer_refs.ARCHIVE.name):
                shutil.copyfile(priority.ARCHIVE / name, folder / name)
            with self.assertRaisesRegex(ValueError, "different priority host"):
                traced_sites(folder)

    def test_numeric_probe_batch(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in ("priority-summary.json", "priority-sites.csv", srm.ARCHIVE.name,
                         delegate_refs.ARCHIVE.name, span_refs.ARCHIVE.name, isa_refs.ARCHIVE.name,
                         isa_pointer_refs.ARCHIVE.name):
                shutil.copyfile(priority.ARCHIVE / name, folder / name)
            with self.assertRaisesRegex(ValueError, "incomplete explicit"):
                probe_archives(folder)
            data = numeric_refs.archived()
            bindings = numeric_refs.bindings()
            self.assertEqual(len(bindings), 41)
            self.assertEqual(len({stamp for _, _, _, stamp in bindings}), 29)
            path = folder / numeric_refs.ARCHIVE.name
            path.write_text(json.dumps(dict(data, plain=data["native"])), encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "different priority host"):
                traced_sites(folder)
            for field, value in (("raw", "0" * 64), ("sites", data["sites"][:-1])):
                path.write_text(json.dumps(dict(data, **{field: value})), encoding="utf-8")
                with self.subTest(field=field), self.assertRaises(ValueError):
                    numeric_refs.archived(path)
            rows = data["sites"]
            target = next(i for i, row in enumerate(rows) if numeric_refs.is_target(row))
            helper = next(row for row in rows if not numeric_refs.is_target(row))
            altered = rows.copy()
            altered[target] = dict(rows[target], binding=helper["binding"], token=helper["token"])
            with self.assertRaises(ValueError):
                numeric_refs.check_rows(altered)

    def test_writable_span_targets(self):
        data = span_refs.archived()
        self.assertEqual(len(span_refs.bindings()), 54)
        rows = data["sites"]
        targets = [i for i, row in enumerate(rows) if span_refs.is_target(row)]
        getter, = [r for r in rows if r["opcode"] == "28" and not span_refs.is_target(r)
                   and r["caller"] not in span_refs.CHARACTERS]
        self.assertEqual(getter["caller"], "SpanRefs::BinarySearch_XD")
        altered = [r if r != getter else dict(r, token="2B000035") for r in rows]
        with self.assertRaisesRegex(ValueError, "missing SpanRefs comparer"):
            span_refs.check_rows(altered)
        for caller in span_refs.CHARACTERS:
            modified = [dict(r, token="0A000039") if r["caller"] == caller and span_refs.is_target(r) else r
                        for r in rows]
            with self.assertRaisesRegex(ValueError, "wrong SpanRefs character target"):
                span_refs.check_rows(modified)
        a, b = targets[:2]
        for change in (dict(token=rows[b]["token"]), dict(binding=rows[b]["binding"]),
                       dict(opcode="73"), dict(entry="NativeOps::Addition")):
            altered = rows.copy()
            altered[a] = dict(rows[a], **change)
            with self.assertRaises(ValueError):
                span_refs.check_rows(altered)
        with self.assertRaisesRegex(ValueError, "site count"):
            span_refs.check_rows(rows[1:])

    def test_module_isolation(self):
        modules = srm.archived()
        obj = modules["object_refs"]["sites"]
        native = modules["native_ops"]["sites"]
        null = modules["native_null"]["sites"]
        self.assertEqual(len({row["binding"] for row in null}), 4)
        self.assertTrue({r["binding"] for r in native}.isdisjoint(r["binding"] for r in null))
        for name, count in (("tuple_refs", 51), ("value_refs", 16), ("text_refs", 9),
                            ("memory_refs", 12), ("dynamic_refs", 26), ("exception_refs", 4),
                            ("attribute_refs", 2), ("binder_refs", 1), ("search_refs", 2), ("domain_refs", 2),
                            ("base_refs", 2), ("delegate_protected", 13), ("date_refs", 1),
                            ("contract_refs", 1), ("decimal_refs", 5),
                            ("decimal_operator_refs", 9), ("platform_refs", 8)):
            record = modules[name]
            self.assertEqual(len(record["sites"]), count)
            self.assertEqual(srm.check_rows(name, record["sites"]), record["target"])
            self.assertNotEqual(record["raw"], record["target"])
            with self.assertRaisesRegex(ValueError, "explicit call count"):
                srm.check_rows(name, record["sites"][1:])
        with self.assertRaisesRegex(ValueError, "base caller"):
            base = modules["base_refs"]["sites"]
            swapped = dict(base[1], caller="Inside::Exercise", entry="Inside::Exercise")
            srm.check_rows("base_refs", [base[0], swapped])
        with self.assertRaisesRegex(ValueError, "domain override"):
            domain = modules["domain_refs"]["sites"]
            swapped = dict(domain[0], caller="DomainRefs::DomainSlot", entry="DomainRefs::DomainSlot")
            srm.check_rows("domain_refs", [swapped, domain[1]])
        family = modules["delegate_protected"]["sites"]
        witness = next(row for row in family if "Callback+Nested" in row["caller"])
        with self.assertRaisesRegex(ValueError, "wrong explicit call"):
            srm.check_rows("delegate_protected", [dict(r, caller=r["entry"]) if r is witness else r for r in family])
        for suite in ("decimal_operator_refs", "platform_refs"):
            items = modules[suite]["sites"]
            for change in (dict(opcode="6F"), dict(method="06000000"), dict(site="IL_0000"),
                           dict(token=items[1]["token"])):
                with self.assertRaisesRegex(ValueError, "wrong explicit call"):
                    srm.check_rows(suite, [dict(items[0], **change), *items[1:]])
        fields = modules["decimal_refs"]["sites"]
        for change in (dict(opcode="28"), dict(opcode="7F"), dict(site="IL_0001"),
                       dict(token=fields[1]["token"]), dict(method=fields[1]["method"])):
            with self.assertRaisesRegex(ValueError, "wrong explicit call"):
                srm.check_rows("decimal_refs", [dict(fields[0], **change), *fields[1:]])
        contract, = modules["contract_refs"]["sites"]
        for change in (dict(site="IL_003C"), dict(token="0A000011")):
            with self.assertRaisesRegex(ValueError, "wrong explicit call"):
                srm.check_rows("contract_refs", [dict(contract, **change)])
        text = modules["text_refs"]["sites"]
        virtual, = [row for row in text if row["opcode"] == "6F"]
        self.assertEqual(virtual["entry"], "TextRefs::StringToString")
        with self.assertRaisesRegex(ValueError, "wrong explicit call module"):
            srm.check_rows("text_refs", [dict(r, opcode="28") for r in text])
        with self.assertRaisesRegex(ValueError, "wrong explicit call module"):
            srm.check_rows("object_refs", [dict(obj[0], entry=native[0]["entry"]), *obj[1:]])
        with self.assertRaisesRegex(ValueError, "explicit call count"):
            srm.check_rows("native_ops", native[1:])
        with self.assertRaisesRegex(ValueError, "explicit call count"):
            srm.check_rows("object_refs", [dict(obj[0], binding=native[0]["binding"]), *obj[1:]])

    def test_candidate_delta(self):
        key = [IDENTITY, CALL["type"], "constructor", ".ctor", CALL["signature"]]
        original = dict(zip(KEY, key), task="TASK-030", source="earlier", level="MANAGED_CASE")
        duplicate = dict(original, source=priority.SOURCE)
        fresh = dict(duplicate, signature="cc=20 arity=0 required=0 ()->Void")
        delta = compare_candidate([original], [original, duplicate, fresh])
        self.assertEqual(delta, [["added", "TASK-030", *key[:-1], fresh["signature"]]])
        self.assertEqual(compare_candidate([original, duplicate], [original]), [])
        self.assertEqual(compare_candidate([fresh], [])[0][0], "removed")
        with self.assertRaisesRegex(ValueError, "changed another"):
            compare_candidate([original], [duplicate])
        span = dict(original, source=span_refs.LABEL, site="IL_0001")
        added = dict(fresh, source=span_refs.LABEL, site="IL_0032")
        self.assertEqual(compare_candidate([span], [added, span]), delta)
        for source in (span_refs.LABEL, "compat_priority_value_refs", "compat_priority_text_refs"):
            first, second = dict(span, source=source), dict(added, source=source)
            self.assertEqual(compare_candidate([first], [first, second]), delta)
            with self.assertRaisesRegex(ValueError, "existing explicit site"):
                compare_candidate([first], [second, dict(first, site="IL_0002")])

    def test_observed_site(self):
        # A second overload, a skipped branch and a local field must not be
        # promoted by the wrapper's success.
        decoded = [WRAPPER, CALL, dict(CALL, method="06000006"), dict(CALL, site="IL_0007")]
        local = dict(TRACE, token="04000001", opcode="7B", site="IL_0010")
        observed, records = priority.join(decoded, [local, TRACE], [ENTRY])
        self.assertEqual(observed, [CALL])
        self.assertEqual(len(records), 1)
        replay = dict(zip((*priority.TRACE, "binding"), records[0], strict=True))
        self.assertEqual(priority.join(decoded, [replay], [ENTRY])[0], [CALL])
        self.assertIn(priority.site(CALL), priority.bindings([replay]))
        for change in (dict(identity="Other"), dict(name="Other"),
                       dict(signature="cc=20 arity=0 required=0 ()->Void"), dict(instantiation="other"),
                       dict(type="System.Exception"), dict(flags=1)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                priority.join([WRAPPER, dict(CALL, **change)], [replay], [ENTRY])
        for change in (dict(token="0A000003"), dict(token="06000001"), dict(method="06000002"),
                       dict(opcode="6F"), dict(entry="OtherCases::M"), dict(caller="Other::M"),
                       dict(site="IL_0003"), dict(site="-1")):
            with self.subTest(change=change), self.assertRaises(ValueError):
                priority.join([WRAPPER, CALL], [dict(TRACE, **change)], [ENTRY])
        with self.assertRaisesRegex(ValueError, "duplicate traced"):
            priority.join(decoded, [TRACE, TRACE], [ENTRY])
        with self.assertRaisesRegex(ValueError, "entry sets differ"):
            priority.join(decoded, [TRACE], [ENTRY, "OtherCases::Missing"])
        with self.assertRaisesRegex(ValueError, "no external"):
            priority.join(decoded, [local], [ENTRY])
        for malformed in (dict(TRACE, site=None), {**TRACE, None: ["extra"]}):
            with self.assertRaisesRegex(ValueError, "invalid trace"):
                priority.join(decoded, [malformed], [ENTRY])

    def test_host_summary(self):
        passed = f"PASS {ENTRY} 5"
        result = "NovaCLR priority methods=1 rows=5 exceptions=0"
        self.assertEqual(priority.check_pass(passed + "\n" + result), [ENTRY])
        for log in (passed, result, passed + "\n" + passed + "\n" + result,
                    passed + "\n" + result.replace("=5", "=4"),
                    passed + "\n" + result.replace("=0", "=1")):
            with self.assertRaises(ValueError):
                priority.check_pass(log)

    def test_local_method_spec(self):
        local = dict(caller=CALL["caller"], method=METHOD, site="IL_0010", op="28",
                     token="2B000001", local="method")
        invocation = dict(TRACE, opcode="28", site=local["site"], token=local["token"])
        observed, rows = priority.join([WRAPPER, CALL, local], [TRACE, invocation], [ENTRY])
        self.assertEqual(observed, [CALL])
        self.assertEqual(len(rows), 1)
        for change in (dict(token="2B000002"), dict(binding="a" * 64)):
            with self.assertRaises(ValueError):
                priority.join([WRAPPER, CALL, local], [TRACE, dict(invocation, **change)], [ENTRY])

    def test_local_vararg_memberref(self):
        local = dict(caller=CALL["caller"], method=METHOD, site="IL_0010", op="28",
                     token="0A000003", local="vararg")
        invocation = dict(TRACE, opcode="28", site=local["site"], token=local["token"])
        observed, rows = priority.join([WRAPPER, CALL, local], [TRACE, invocation], [ENTRY])
        self.assertEqual(observed, [CALL])
        self.assertEqual(len(rows), 1)
        for op, token in (("73", "0A000003"), ("28", "2B000003")):
            with self.assertRaisesRegex(ValueError, "non-declaration"):
                priority.join([WRAPPER, CALL, dict(local, op=op, token=token)],
                              [TRACE, dict(invocation, opcode=op, token=token)], [ENTRY])
        with self.assertRaisesRegex(ValueError, "non-declaration"):
            priority.join([WRAPPER, CALL, local], [TRACE, dict(invocation, binding="a" * 64)], [ENTRY])

    def test_non_declaration_owners(self):
        for kind in ("array", "type"):
            local = dict(caller=CALL["caller"], method=METHOD, site="IL_0010", op="73",
                         token="0A000003", local=kind)
            invocation = dict(TRACE, site=local["site"], token=local["token"])
            observed, _ = priority.join([WRAPPER, CALL, local], [TRACE, invocation], [ENTRY])
            self.assertEqual(observed, [CALL])
            for change in (dict(site="IL_0012"), dict(binding="a" * 64)):
                with self.assertRaises(ValueError):
                    priority.join([WRAPPER, CALL, local], [TRACE, dict(invocation, **change)], [ENTRY])

    def test_exact_member_and_storage(self):
        key = IDENTITY, CALL["type"], "constructor", ".ctor", CALL["signature"]
        index = {key: ("TASK-030", "", "", ())}, {}
        self.assertEqual(resolve(CALL, index), key)
        for change in (dict(identity="System.Runtime"), dict(op="6F"), dict(name="Ctor"),
                       dict(signature="cc=20 arity=0 required=0 ()->Void")):
            with self.assertRaises(ValueError):
                resolve(dict(CALL, **change), index)
        field = dict(CALL, type="System.String", name="Empty", signature="String", op="7E")
        key = IDENTITY, "System.String", "field", "Empty", "String"
        index = {key: ("TASK-032", "", "", 0x36)}, {}
        for op in ("7E", "7F", "80"):
            self.assertEqual(resolve(dict(field, op=op), index), key)
        for op in ("7B", "7C", "7D", "28"):
            with self.assertRaises(ValueError):
                resolve(dict(field, op=op), index)
        with self.assertRaisesRegex(ValueError, "field storage"):
            resolve(field, ({key: ("TASK-032", "", "", 0x56)}, {}))

    def test_protected_field_storage(self):
        field = dict(CALL, type="System.MissingMemberException", name="MemberName",
                     signature="String", op="7B")
        key = IDENTITY, field["type"], "field", "MemberName", "String"
        verified = {key: ("TASK-030", "", "Family", 0x04)}, {}
        for op in ("7B", "7C", "7D"):
            self.assertEqual(resolve(dict(field, op=op), verified), key)
        for op in ("7E", "7F", "80"):
            with self.assertRaisesRegex(ValueError, "field storage"):
                resolve(dict(field, op=op), verified)
        for flags in (None, 0x14, 0x44):
            with self.assertRaisesRegex(ValueError, "field storage"):
                resolve(field, ({key: ("TASK-030", "", "Family", flags)}, {}))
        for changes in (dict(signature="Byte[]"), dict(type="OtherException")):
            with self.assertRaisesRegex(ValueError, "unknown priority field"):
                resolve(dict(field, **changes), verified)

    def test_event_semantics(self):
        name = "DomainUnload"
        delegate = "[System.Runtime]System.EventHandler"
        key = IDENTITY, "System.AppDomain", "event", name, delegate
        items = {key: ("TASK-024", "", "", ["01", "02"])}
        for prefix, token in (("add_", "01"), ("remove_", "02")):
            call = dict(CALL, type=key[1], name=prefix + name, op="6F",
                        signature=f"cc=20 arity=0 required=1 (class {delegate})->Void")
            accessor = IDENTITY, key[1], "accessor", call["name"], call["signature"]
            self.assertEqual(resolve(call, (items, {accessor: token})), key)
            with self.assertRaisesRegex(ValueError, "unique event"):
                resolve(call, (items, {accessor: "03"}))

    def test_property_semantics(self):
        getter = dict(CALL, type="System.Exception", op="6F", name="get_Source",
                      signature="cc=20 arity=0 required=0 ()->String")
        setter = dict(getter, name="set_Source", signature="cc=20 arity=0 required=1 (String)->Void")
        key = IDENTITY, "System.Exception", "property", "Source", "cc=28 arity=0 required=0 ()->String"
        items = {key: ("TASK-030", "", "", ["01", "02"])}
        for call, token in ((getter, "01"), (setter, "02")):
            accessor = IDENTITY, "System.Exception", "accessor", call["name"], call["signature"]
            self.assertEqual(resolve(call, (items, {accessor: token})), key)
            with self.assertRaisesRegex(ValueError, "unique property"):
                resolve(call, (items, {accessor: "03"}))
            row = dict(caller=call["caller"] + "#" + METHOD, site=call["site"],
                       opcode=call["op"], assembly_identity=IDENTITY, type=call["type"],
                       kind="property", name="Source", signature=key[-1], member_ref=call["name"],
                       call_signature=call["signature"], instantiation="")
            priority.check_claim(row, {priority.site(call)})
            with self.assertRaisesRegex(ValueError, "property signature"):
                priority.check_claim(dict(row, signature=key[-1].replace("String", "Int32")),
                                     {priority.site(call)})

    def test_init_only_setter(self):
        modifier = "modreq([System.Runtime]System.Runtime.CompilerServices.IsExternalInit)"
        call = dict(CALL, type="System.Runtime.CompilerServices.CompilerFeatureRequiredAttribute",
                    name="set_IsOptional", op="6F",
                    signature=f"cc=20 arity=0 required=1 (Boolean)->{modifier} Void")
        row = dict(caller=call["caller"] + "#" + METHOD, site=call["site"], opcode=call["op"],
                   assembly_identity=IDENTITY, type=call["type"], kind="property", name="IsOptional",
                   member_ref=call["name"], call_signature=call["signature"], instantiation="",
                   signature="cc=28 arity=0 required=0 ()->Boolean")
        priority.check_claim(row, {priority.site(call)})
        with self.assertRaisesRegex(ValueError, "unverified priority claim"):
            priority.check_claim(dict(row, call_signature=call["signature"].replace(modifier + " ", "")),
                                 {priority.site(call)})
        for wrong in ("modopt", "OtherModifier", "System.Memory"):
            replace = {"modopt": "modreq", "OtherModifier": "IsExternalInit", "System.Memory": "System.Runtime"}
            signature = call["signature"].replace(replace[wrong], wrong)
            with self.assertRaisesRegex(ValueError, "property signature mismatch"):
                priority.check_claim(dict(row, call_signature=signature),
                                     {priority.site(dict(call, signature=signature))})


if __name__ == "__main__":
    unittest.main()
