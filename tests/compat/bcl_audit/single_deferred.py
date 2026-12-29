"""Audit Enumerable.Single and SingleOrDefault on deferred projections and partitions."""
import argparse
from collections import Counter
from pathlib import Path
import sys

ROOT_DIR = Path(__file__).resolve()
for _parent in ROOT_DIR.parents:
    if (_parent / "tests/compat/bcl_audit/sum_int64.py").is_file():
        sys.path.insert(0, str(_parent / "tests/compat/bcl_audit"))
        sys.path.insert(0, str(_parent / "tools/compat/bcl_audit"))
        break

from element_at_index import child
from linked_events import LinkedEvent, LinkedFrame, parse_events
from list_endpoint_values import check_error
from migration import require
from single_predicate import exception_path, prepare as compile_cases
from sum_cases import INPUTS, PROBES, caller, digest, oracle
from sum_int64 import CORE, LINQ, dependencies, hosts_run, read_rows, verify_host


ROOTS = {
    "Single": "060000FE",
    "Default": "06000100",
    "Explicit": "06000101",
    "PredSingle": "060000FF",
    "PredDefault": "06000102",
    "PredExplicit": "06000103",
}
NON_PRED = ("Single", "Default", "Explicit")
PRED = ("PredSingle", "PredDefault", "PredExplicit")
LEGACY_OPS = {"00000003", "00000009", "00000017", "0000001A"}
LIMIT = ("RangeLarge", "RepeatLarge")

SWITCH = 'AppContext.SetSwitch("System.Linq.Enumerable.IsSizeOptimized", true);'


def _call_expr(kind, target="q", pred="match"):
    if kind == "Single":
        return f"{target}.Single()"
    if kind == "Default":
        return f"{target}.SingleOrDefault()"
    if kind == "Explicit":
        return f"{target}.SingleOrDefault(~x)"
    if kind == "PredSingle":
        return f"{target}.Single({pred})"
    if kind == "PredDefault":
        return f"{target}.SingleOrDefault({pred})"
    return f"{target}.SingleOrDefault({pred}, ~x)"


def source(small=False):
    methods = {}
    prefix = (SWITCH + "\n        ") if small else ""
    if small:
        # Compact Where and Select iterators under IsSizeOptimized=true.
        for kind in NON_PRED:
            call = _call_expr(kind)
            no_elem = (
                f"int result; try {{ {call}; return -201; }} "
                f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
                if kind == "Single" else f"int result = {call};"
            )
            multi = (
                f"int result; try {{ {call}; return -202; }} "
                f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
            )
            for shape, ctor in (("Array", "int[]"), ("List", "List<int>")):
                for case, vals, pred, body in (
                    ("One", "7, x, 17", "return ++calls == 2;", f"int result = {call};"),
                    ("Miss", "7, x, 17", "return ++calls < 0;", no_elem),
                    ("Many", "7, x, 17", "return ++calls <= 2;", multi),
                    ("Empty", "", "return ++calls >= 0;", no_elem),
                    ("Retry", "7, x, 17", "if (++calls == 2) throw new FormatException(); return calls == 5;",
                     f"try {{ {call}; return -203; }} catch (FormatException) {{ }} int result = {call};"),
                ):
                    methods[f"{kind}SmallWhere{shape}{case}"] = f"""{prefix}var a = new {ctor} {{ {vals} }};
        int calls = 0;
        var q = a.Where(n => {{ {pred} }});
        {body}
        return unchecked(result + calls * 100);"""
                for case, vals, body in (
                    ("One", "x", f"int result = {call};"),
                    ("Empty", "", no_elem),
                    ("Many", "7, x, 17", multi),
                ):
                    methods[f"{kind}SmallSelect{shape}{case}"] = f"""{prefix}var a = new {ctor} {{ {vals} }};
        int calls = 0;
        var q = a.Select(n => {{ ++calls; return unchecked(n + 5); }});
        {body}
        return unchecked(result + calls * 100);"""
        for kind in PRED:
            call = _call_expr(kind)
            no_match = (
                f"int result; try {{ {call}; return -204; }} "
                f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
                if kind == "PredSingle" else f"int result = {call};"
            )
            for shape, ctor in (("Array", "int[]"), ("List", "List<int>")):
                methods[f"{kind}SmallWhere{shape}One"] = f"""{prefix}var a = new {ctor} {{ 7, x, 17 }};
        int calls = 0, mcalls = 0;
        var q = a.Where(n => {{ ++calls; return calls != 1; }});
        Func<int, bool> match = n => ++mcalls == 1;
        int result = {call};
        return unchecked(result + calls * 100 + mcalls * 1000);"""
                methods[f"{kind}SmallWhere{shape}Empty"] = f"""{prefix}var a = new {ctor} {{ }};
        int calls = 0, mcalls = 0;
        var q = a.Where(n => {{ ++calls; return true; }});
        Func<int, bool> match = n => {{ ++mcalls; return true; }};
        {no_match}
        return unchecked(result + calls * 100 + mcalls * 1000);"""
        code, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
        marker = "        Console.Error.WriteLine"
        code = code.replace(marker, "        " + SWITCH + "\n" + marker)
        return "using System.Collections.Generic;\n" + code, names

    # Default (non-size-optimized) deferred projections and partitions.
    for kind in NON_PRED:
        call = _call_expr(kind)
        no_elem = (
            f"int result; try {{ {call}; return -101; }} "
            f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
            if kind == "Single" else f"int result = {call};"
        )
        multi = (
            f"int result; try {{ {call}; return -102; }} "
            f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
        )
        # 1. Where on Array and List
        for shape, ctor in (("Array", "int[]"), ("List", "List<int>")):
            for case, vals, pred, body in (
                ("One", "7, x, 17", "++calls; GC.Collect(); return calls == 2;", f"int result = {call};"),
                ("Miss", "7, x, 17", "++calls; return false;", no_elem),
                ("Empty", "", "throw new FormatException();", no_elem),
                ("Many", "7, x, 17, 29", "if (++calls > 3) throw new FormatException(); return calls == 1 || calls == 3;", multi),
                ("Retry", "7, x, 17", "if (++calls == 2) throw new FormatException(); return calls == 5;",
                 f"try {{ {call}; return -103; }} catch (FormatException) {{ }} int result = {call};"),
                ("Twice", "7, x, 17", "return ++calls == 2 || calls == 5;",
                 f"int first = {call}; a[1] = ~x; int result = unchecked(first * 3 + {call});"),
            ):
                methods[f"{kind}Where{shape}{case}"] = f"""var a = new {ctor} {{ {vals} }};
        int calls = 0;
        var q = a.Where(n => {{ {pred} }});
        if (calls != 0) return -104;
        {body}
        return unchecked(result + calls * 100);"""
            # Chained Where.Where
            methods[f"{kind}WhereChain{shape}"] = f"""var a = new {ctor} {{ 1, 2, 3, 4 }};
        int c1 = 0, c2 = 0;
        var q = a.Where(n => {{ ++c1; return n >= 2; }}).Where(n => {{ ++c2; return n == 3; }});
        int result = {call};
        return unchecked(result + c1 * 100 + c2 * 1000);"""
            # 2. Select on Array and List (including short-circuit on Many: only 2 items mapped!)
            for case, vals, body in (
                ("One", "x", f"int result = {call};"),
                ("Empty", "", no_elem),
                ("Many", "7, x, 17", multi),
                ("Retry", "x",
                 f"try {{ {call}; return -105; }} catch (FormatException) {{ }} int result = {call};"),
            ):
                map_body = (
                    "if (++calls == 1) throw new FormatException(); return unchecked(n + 11);"
                    if case == "Retry" else
                    "if (++calls > 2) throw new ArgumentException(); GC.Collect(); return unchecked(n + 11);"
                )
                methods[f"{kind}Select{shape}{case}"] = f"""var a = new {ctor} {{ {vals} }};
        int calls = 0;
        var q = a.Select(n => {{ {map_body} }});
        if (calls != 0) return -106;
        {body}
        return unchecked(result + calls * 100);"""
            methods[f"{kind}SelectChain{shape}"] = f"""var a = new {ctor} {{ x }};
        int c1 = 0, c2 = 0;
        var q = a.Select(n => {{ ++c1; return unchecked(n + 3); }}).Select(n => {{ ++c2; return ~n; }});
        int result = {call};
        return unchecked(result + c1 * 100 + c2 * 1000);"""
            # 3. Fused Where.Select
            for case, vals, pred, body in (
                ("One", "7, x, 17", "++pcalls; return pcalls == 2;", f"int result = {call};"),
                ("Empty", "", "throw new FormatException();", no_elem),
                ("Many", "7, x, 17, 29", "if (++pcalls > 3) throw new FormatException(); return pcalls == 1 || pcalls == 3;", multi),
                ("SelRetry", "7, x, 17", "++pcalls; return pcalls % 3 == 2;",
                 f"try {{ {call}; return -107; }} catch (FormatException) {{ }} int result = {call};"),
            ):
                sel_body = (
                    "if (++scalls == 1) throw new FormatException(); return unchecked(n + 19);"
                    if case == "SelRetry" else
                    "++scalls; GC.Collect(); return unchecked(n + 19);"
                )
                methods[f"{kind}WhereSelect{shape}{case}"] = f"""var a = new {ctor} {{ {vals} }};
        int pcalls = 0, scalls = 0;
        var q = a.Where(n => {{ {pred} }}).Select(n => {{ {sel_body} }});
        {body}
        return unchecked(result + pcalls * 100 + scalls * 1000);"""
            # 4. Nested Select.Where and Select.Where.Select
            for case, pred, body in (
                ("One", "++pcalls; return pcalls == 2;", f"int result = {call};"),
                ("Many", "if (++pcalls > 3) throw new FormatException(); return pcalls == 1 || pcalls == 3;", multi),
            ):
                methods[f"{kind}SelectWhere{shape}{case}"] = f"""var a = new {ctor} {{ 7, x, 17, 29 }};
        int scalls = 0, pcalls = 0;
        var q = a.Select(n => {{ ++scalls; return unchecked(n + 5); }}).Where(n => {{ {pred} }});
        {body}
        return unchecked(result + scalls * 100 + pcalls * 1000);"""
                methods[f"{kind}SelectWhereSelect{shape}{case}"] = f"""var a = new {ctor} {{ 7, x, 17, 29 }};
        int s1 = 0, p1 = 0, s2 = 0;
        var q = a.Select(n => {{ ++s1; return unchecked(n + 5); }})
                 .Where(n => {{ {pred.replace('pcalls', 'p1')} }})
                 .Select(n => {{ ++s2; return unchecked(n ^ 3); }});
        {body}
        return unchecked(result + s1 * 100 + p1 * 1000 + s2 * 10000);"""

        # 5. List mutation version throw & deferred Add visibility
        methods[f"{kind}ListAdded"] = f"""var a = new List<int>();
        int calls = 0;
        var q = a.Where(n => {{ ++calls; return true; }});
        a.Add(x);
        int result = {call};
        return unchecked(result + calls * 100);"""
        methods[f"{kind}ListMutate"] = f"""var a = new List<int> {{ 5, 6, 7 }};
        int calls = 0;
        var q = a.Select(n => {{ if (++calls == 1) {{ a.Add(x); GC.Collect(); }} return n; }});
        try {{ {call}; return -108; }}
        catch (InvalidOperationException e) {{ return unchecked(e.Message.Length * 100 + calls); }}"""
        # 6. Reentrant Single on a nested deferred query inside its own callback
        methods[f"{kind}Reentrant"] = f"""var a = new int[] {{ 7, x, 17 }};
        int calls = 0, inner = 0;
        var q = a.Where(n => {{
            int c = ++calls;
            GC.Collect();
            if (c == 1) inner = a.Where(m => m == 17).SingleOrDefault(-9);
            return c == 2;
        }});
        int result = {call};
        return unchecked(result + inner * 17 + calls * 100);"""

        # 7. Generated partitions: Range and Repeat (0, 1, 2, MaxValue wrap)
        for pkind, pcase, expr, body in (
            ("Range", "Empty", "Enumerable.Range(x, 0)", no_elem),
            ("Range", "One", "Enumerable.Range(x, 1)", f"int result = {call};"),
            ("Range", "MaxOne", "Enumerable.Range(int.MaxValue, 1)", f"int result = {call};"),
            ("Range", "Two", "Enumerable.Range(int.MaxValue - 1, 2)", multi),
            ("Repeat", "Empty", "Enumerable.Repeat(x, 0)", no_elem),
            ("Repeat", "One", "Enumerable.Repeat(x, 1)", f"int result = {call};"),
            ("Repeat", "Two", "Enumerable.Repeat(x, 2)", multi),
        ):
            methods[f"{kind}{pkind}{pcase}"] = f"""var q = {expr};
        {body}
        return result;"""

    # Predicate overloads on empty projections & partitions & null predicate
    for kind in PRED:
        call = _call_expr(kind)
        no_match = (
            f"int result; try {{ {call}; return -110; }} "
            f"catch (InvalidOperationException e) {{ result = e.Message.Length; }}"
            if kind == "PredSingle" else f"int result = {call};"
        )
        methods[f"{kind}EmptyWhere"] = f"""var a = new int[0];
        var q = a.Where(n => true);
        Func<int, bool> match = n => {{ throw new FormatException(); }};
        {no_match}
        return result;"""
        methods[f"{kind}RepeatOne"] = f"""var q = Enumerable.Repeat(x, 3);
        int calls = 0;
        Func<int, bool> match = n => ++calls == 2;
        int result = {call};
        return unchecked(result + calls * 100);"""
        methods[f"{kind}RangeNull"] = f"""var q = Enumerable.Range(1, 3);
        Func<int, bool> match = null;
        try {{ {call}; return -111; }}
        catch (ArgumentNullException e) {{ return e.ParamName == "predicate" ? 13 : -112; }}"""

    # Limit refusal cases (count > 1<<20 on Range/Repeat)
    methods["RangeLarge"] = """try { return Enumerable.Range(1, int.MaxValue).SingleOrDefault(); }
        catch (InvalidOperationException e) { return e.Message.Length; }"""
    methods["RepeatLarge"] = """try { return Enumerable.Repeat(x, int.MaxValue).Single(); }
        catch (InvalidOperationException e) { return e.Message.Length; }"""

    text, names = caller({name: f"""
    public static int {name}(int x)
    {{
        {body}
    }}""" for name, body in methods.items()})
    return "using System.Collections.Generic;\n" + text, names


def prepare(out, small=False):
    return compile_cases(out, lambda: source(small), "SingleDeferred" + ("Small" if small else ""))


def _kind_of(name):
    return max((k for k in ROOTS if name.startswith(k)), key=len)


def validate(data, dispatch, managed, dll, small=False):
    excluded = {"SumCases::" + k for k in LIMIT}
    if not small:
        for name in LIMIT:
            if name in data:
                require(not any(r[0] == "SumCases::" + name for r in managed), name + " entered despite limit")
    filtered_dispatch = [r for r in dispatch if r[4] not in excluded]
    require(not any(r[2] == "1002F" and r[3] in LEGACY_OPS for r in filtered_dispatch),
            "legacy Single/SingleOrDefault dispatch observed")
    roots = [f for f in parse_events(managed) if isinstance(f, LinkedFrame) and f.row[5] == LINQ]
    singles = [f for f in roots if f.row[6] in ROOTS.values()]
    members = {f.row[4]: f.row[6] for f in singles}
    expected_roots = set(ROOTS.values())
    require(set(members.values()) == expected_roots and
            all(f.row[1] == dll and f.row[4].startswith("2B") for f in singles),
            "missing or malformed Single MethodSpec")
    entries = [(r[4], r[5], r[1], r[3]) for r in filtered_dispatch if r[2] == "28" and r[3] in members]
    managed_enters = [(r[0], r[2], r[3], r[4]) for r in managed
                      if r[5] == LINQ and r[6] in expected_roots and r[-1] == "enter"]
    require(entries == managed_enters and len(entries) == len(singles),
            "Single entry site mismatch")
    exits = [(r[4], r[5], r[1], r[3], r[2]) for r in filtered_dispatch
             if r[0] in ("System.Linq.Enumerable::Single", "System.Linq.Enumerable::SingleOrDefault")
             and r[2] in ("20000", "20001")]
    require(exits == [(f.row[0], f.row[2], f.row[3], f.row[6], "20000" if f.outcome == "return" else "20001")
                      for f in singles], "Single exit outcome mismatch")

    totals = Counter()
    by_name = {}
    for f in singles:
        by_name.setdefault(f.row[0].removeprefix("SumCases::"), []).append(f)

    for name in data:
        if name in LIMIT:
            continue
        kind = _kind_of(name)
        is_pred = kind in PRED
        frames = by_name.get(name, [])
        if name.endswith("Reentrant"):
            # Outer Single + inner SingleOrDefault per input.
            require(len(frames) == 2 * len(INPUTS), name + " reentrant count")
            totals["reentrant"] += len(INPUTS)
        elif name.endswith(("Retry", "Twice")):
            require(len(frames) == 2 * len(INPUTS), name + " double call count")
        else:
            require(len(frames) == len(INPUTS), name + " single call count")

        for idx, frame in enumerate(frames):
            totals["entries"] += 1
            if name.endswith("Reentrant") and idx % 2 == 0:
                # Inner call completes and emits its root frame before the outer call returns.
                require(frame.row[6] == ROOTS["Explicit"], name + " inner overload")
                continue
            require(frame.row[6] == ROOTS[kind], name + " wrong root overload")
            helper = frame.children[0]
            expected_helper = ("IL_0004", "2B0000C7", LINQ, "06000105") if is_pred else (
                "IL_0003", "2B0000C6", LINQ, "06000104")
            require(isinstance(helper, LinkedFrame) and helper.row[3:7] == expected_helper,
                    name + " wrong TryGetSingle helper")
            if name.endswith("RangeNull"):
                require(frame.outcome == "unwind" and helper.outcome == "unwind", name + " null unwind")
                child(helper, 0, "IL_000F", "06000555", LINQ, "06000555", True)
                totals["null_errors"] += 1
                continue

            if not is_pred:
                if "Range" in name or "Repeat" in name:
                    is_empty = name.endswith("Empty")
                    is_two = name.endswith("Two")
                    size_tok = "06000311" if is_empty else ("06000277" if "Repeat" in name else "06000260")
                    item_tok = "06000280" if "Repeat" in name else "06000268"
                    owner_img = CORE if is_empty else LINQ
                    child(helper, 0, "IL_0015", "0A000048", owner_img, size_tok)
                    if is_two:
                        require(len(helper.children) == 2 and helper.outcome == "unwind", name + " partition many")
                        check_error(helper.children[1], True, name)
                        totals["many_errors"] += 1
                    elif is_empty:
                        require(len(helper.children) == 1 and helper.outcome == "return", name + " partition empty")
                        if kind == "Single":
                            check_error(frame.children[-1], False, name)
                            totals["empty_errors"] += 1
                    else:
                        require(len(helper.children) == 2 and helper.outcome == "return", name + " partition one")
                        child(helper, 1, "IL_0036", "0A00009C", LINQ, item_tok)
                    totals["partitions"] += 1
                    continue

                # Array.Empty degenerate projection (non-small Array Empty)
                if not small and "ArrayEmpty" in name:
                    require(len(helper.children) == 1 and helper.outcome == "return", name + " empty array proj")
                    child(helper, 0, "IL_0015", "0A000048", CORE, "06000311")
                    if kind == "Single":
                        check_error(frame.children[-1], False, name)
                        totals["empty_errors"] += 1
                    totals["empty_arrays"] += 1
                    continue

                # Non-empty deferred iterator enumeration through TryGetSingle(06000104)
                child(helper, 0, "IL_003D", "0A000043", LINQ, "060001CD")
                events = list(helper.events())
                disposes = [c for c in helper.children if isinstance(c, LinkedFrame) and c.row[3] == "IL_0078"]
                require(len(disposes) == 1 and disposes[0].outcome == "return", name + " iterator dispose")
                totals["disposals"] += 1
                if name.endswith("Many"):
                    require(helper.outcome == "unwind" and frame.outcome == "unwind", name + " many unwind")
                    # In TryGetSingle(06000104), Dispose runs BEFORE ThrowMoreThanOneElementException!
                    require(helper.children[-2] is disposes[0], name + " dispose must precede MoreThanOneElement")
                    check_error(helper.children[-1], True, name)
                    totals["many_errors"] += 1
                elif name.endswith(("Miss", "Empty")) and kind == "Single":
                    require(helper.outcome == "return" and frame.outcome == "unwind", name + " empty unwind")
                    check_error(frame.children[-1], False, name)
                    totals["empty_errors"] += 1
                elif name.endswith("ListMutate"):
                    require(helper.outcome == "unwind" and frame.outcome == "unwind", name + " version unwind")
                    require(any(e.event == "throw" and e.row[1:3] == (CORE, "06002495") for e in events),
                            name + " missing CoreLib EnumFailedVersion throw")
                    totals["version_errors"] += 1
                elif name.endswith("Retry") and idx % 2 == 0:
                    require(helper.outcome == "unwind" and frame.outcome == "unwind", name + " first attempt unwind")
                    totals["callback_unwinds"] += 1
                else:
                    require(helper.outcome == "return" and frame.outcome == "return", name + " normal return")
                totals["iterators"] += 1
            else:
                if name.endswith("EmptyWhere"):
                    child(helper, 0, "IL_0017", "2B000009", LINQ, "06000062")
                    if kind == "PredSingle":
                        exception_path(frame.children[-1], "IL_000C", False, name)
                        totals["empty_errors"] += 1
                    totals["pred_empty"] += 1
                else:
                    totals["pred_iterators"] += 1
    return dict(totals)


def check_tamper(data, dispatch, managed, dll):
    # Verify validate() rejects injected legacy dispatch and missing helper/dispose events.
    bad_dispatch = list(dispatch) + [("SumCases::SingleWhereArrayOne", "IL_0000", "1002F", "00000003", "SumCases::SingleWhereArrayOne", "06000001")]
    for label, d_arg, m_arg in (
        ("legacy_dispatch", bad_dispatch, managed),
        ("drop_dispose", dispatch, [r for r in managed if not (r[2] == "06000104" and r[3] == "IL_0078")]),
        ("drop_many_throw", dispatch, [r for r in managed if r[6] != "06000557"]),
    ):
        try:
            validate(data, d_arg, m_arg, dll, False)
        except Exception:
            continue
        raise AssertionError("tamper check failed to reject " + label)


def check(out, fx, hosts):
    images = dependencies(fx)
    for small in (False, True):
        dest = out / ("small" if small else "default")
        dll, names = prepare(dest, small)
        reference = oracle(dest, "reference", dll, names, fx / "System.Linq.dll")
        data = {k: v for k, v in reference.items() if k not in PROBES}
        rejected = LIMIT if not small else ()
        result, paths = hosts_run(dest / "loaded", hosts, dll, images, data)
        verify_host(result, data, rejected, 7, "generated sequence limit")
        dispatch, managed = map(read_rows, paths)
        sha = digest(dll)
        stats = validate(data, dispatch, managed, sha, small)
        if not small:
            check_tamper(data, dispatch, managed, sha)
        print("PASS Single deferred", dest.name, len(data) * len(INPUTS), stats)

        if not small:
            sample = {k: data[k] for k in ("SingleWhereArrayOne", "DefaultSelectListOne", "ExplicitRangeOne")}
            # Reversed dependency load order must produce byte-identical traces.
            rres, revpaths = hosts_run(dest / "reverse", hosts, dll, list(reversed(images)), sample)
            verify_host(rres, sample)
            base_res, base_paths = hosts_run(dest / "sample", hosts, dll, images, sample)
            verify_host(base_res, sample)
            require(base_paths[0].read_bytes() == revpaths[0].read_bytes() and
                    base_paths[1].read_bytes() == revpaths[1].read_bytes(),
                    "reversed load order changed trace")
            # Missing CoreLib -> status 5 refusal with zero trace rows.
            no_core = [p for p in images if p.name != "System.Private.CoreLib.dll"]
            res, rpaths = hosts_run(dest / "no-core", hosts, dll, no_core, sample)
            verify_host(res, sample, sample, 5)
            require(not any(map(read_rows, rpaths)), "executed without CoreLib")
            # Missing System.Runtime.InteropServices -> non-predicate deferred Single on List still uses original IL.
            no_interop = [p for p in images if p.name != "System.Runtime.InteropServices.dll"]
            res, ipaths = hosts_run(dest / "no-interop", hosts, dll, no_interop, sample)
            verify_host(res, sample)
            idisp, iman = map(read_rows, ipaths)
            require(not any(r[2] == "1002F" and r[3] in LEGACY_OPS for r in idisp), "legacy without interop")
            require(any(r[5:7] == (LINQ, "06000104") for r in iman), "missing TryGetSingle without interop")
            # Tampered System.Linq.dll -> status 5 refusal with zero LINQ managed rows.
            tampered_dir = dest / "tampered-linq"
            tampered_dir.mkdir(parents=True)
            bad_linq = tampered_dir / "System.Linq.dll"
            raw = bytearray((fx / "System.Linq.dll").read_bytes())
            raw[-1] ^= 0xFF
            bad_linq.write_bytes(raw)
            tampered_images = [bad_linq if p.name == "System.Linq.dll" else p for p in images]
            tres, tpaths = hosts_run(tampered_dir / "run", hosts, dll, tampered_images, sample)
            verify_host(tres, sample, sample, 5, "unverified sequence implementation package")
            require(not any(r[5] == LINQ for r in read_rows(tpaths[1])), "ran tampered System.Linq.dll")
            # Missing System.Linq -> controlled legacy path without original LINQ IL.
            no_linq = [p for p in images if p.name != "System.Linq.dll"]
            res, lpaths = hosts_run(dest / "no-linq", hosts, dll, no_linq, sample)
            verify_host(res, sample)
            require(not any(r[5] == LINQ for r in read_rows(lpaths[1])) and
                    sum(r[2] == "1002F" and r[3] in LEGACY_OPS for r in read_rows(lpaths[0])) ==
                    len(sample) * len(INPUTS), "missing legacy control without System.Linq")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("runtime", "hosts", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    args = parser.parse_args()
    check(args.out.resolve(), args.runtime.resolve(), args.hosts.resolve())
