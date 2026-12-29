"""TASK-032/041/054. Differential and managed CoreLib IL audit for System.String.Format
and System.Text.CompositeFormat (all 18 public entry points).

python -B tests/compat/bcl_audit/string_format_linked.py --hosts HOSTS --runtime FX --out NEW
"""
import argparse
from collections import Counter
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from decimal_cases import CORE, INPUTS, digest
from joint_pe import Image
from priority_virtual_calls import verifies_slot
from linked_events import LinkedFrame, parse_events
from migration import require

RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
SDK = "10.0.403"
PATCH = "10.0.14"

CASES = (
    "FormatNoProviderOverloads",
    "FormatProviderOverloads",
    "SpecifiersAlignmentEscapes",
    "CompositeAllOverloads",
    "PooledBufferGrowth",
    "FormatExceptionsExact",
    "ArgumentNullExceptionsExact",
    "GcRootingAndRecovery",
)

# All 18 public CoreLib MethodDefs (15 String.Format + 3 CompositeFormat)
PUBLIC_ROOTS = {
    "060009F8": "System.String::Format",
    "060009F9": "System.String::Format",
    "060009FA": "System.String::Format",
    "060009FB": "System.String::Format",
    "060009FC": "System.String::Format",
    "060009FD": "System.String::Format",
    "060009FE": "System.String::Format",
    "060009FF": "System.String::Format",
    "06000A00": "System.String::Format",
    "06000A01": "System.String::Format",
    "06000A03": "System.String::Format",
    "06000A04": "System.String::Format",
    "06000A05": "System.String::Format",
    "06000A06": "System.String::Format",
    "06000A07": "System.String::Format",
    "06004902": "System.Text.CompositeFormat::Parse",
    "06004903": "System.Text.CompositeFormat::get_Format",
    "06004904": "System.Text.CompositeFormat::get_MinimumArgumentCount",
}

LEGACY_OPS = {"1006B", "1006C", "100AA"}  # StringFormatObjects, StringFormatProviderObjects, Composite

DRIVER = r"""
using System;
using System.Reflection;

public static class Oracle
{
    public static void Main()
    {
        if (Environment.Version.ToString() != "10.0.14") throw new Exception("wrong runtime");
        int[] inputs = [0, 1, -1, int.MinValue, int.MaxValue];
        foreach (string name in new[] {
            "FormatNoProviderOverloads",
            "FormatProviderOverloads",
            "SpecifiersAlignmentEscapes",
            "CompositeAllOverloads",
            "PooledBufferGrowth",
            "FormatExceptionsExact",
            "ArgumentNullExceptionsExact",
            "GcRootingAndRecovery"
        })
        {
            var m = typeof(StringFormatLinkedCases).GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
            var f = m.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"StringFormatLinkedCases\t{name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }
    }
}
"""


def read_tsv(path):
    with path.open(encoding="utf-8", newline="") as f:
        yield from csv.reader(f, delimiter="\t")


def compile_caller(dotnet, source, out):
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    src_copy = out / "StringFormatLinkedCases.cs"
    src_copy.write_bytes(source.read_bytes())
    (out / "Oracle.cs").write_text(DRIVER, encoding="utf-8")
    dll = out / "StringFormatLinkedCases.dll"
    cfg = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                              "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}
    dll.with_suffix(".runtimeconfig.json").write_text(json.dumps(cfg), encoding="ascii")
    subprocess.run([str(dotnet), str(csc), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-optimize+", "-deterministic+", "-warnaserror+", "-out:" + str(dll),
                    *["-r:" + str(r) for r in sorted(refs.glob("*.dll"))],
                    str(src_copy), str(out / "Oracle.cs")],
                   cwd=out, check=True, timeout=150)
    oracle_bytes = subprocess.check_output([str(dotnet), "--fx-version", PATCH, str(dll)],
                                           cwd=out, timeout=90)
    oracle = out / "oracle.tsv"
    oracle.write_bytes(oracle_bytes)
    rows = list(read_tsv(oracle))
    require(tuple(r[1] for r in rows) == CASES and
            all(len(r) == 7 and r[0] == "StringFormatLinkedCases" for r in rows),
            "incomplete StringFormatLinkedCases oracle")
    return dll, rows


def run_hosts(hosts, images, caller, out, label, rows, rejected=False, expected_status=5):
    cases = out / (label + ".tsv")
    cases.write_text("".join("\t".join(r) + "\n" for r in rows), encoding="ascii")
    disp = out / (label + ".dispatch.tsv")
    managed = out / (label + ".managed.tsv")
    loads = [x for img in images for x in ("--load", str(img))]
    outputs = []
    for name, extra in (("priority_plain", []), ("bcl_audit_host", [str(disp), str(managed)])):
        proc = subprocess.run([str(hosts / (name + ".exe")), *loads, str(caller), str(cases), *extra],
                              cwd=out, capture_output=True, timeout=180)
        combined = proc.stdout + proc.stderr
        (out / f"{label}.{name}.log").write_bytes(combined)
        require(proc.returncode == (1 if rejected else 0),
                f"{label} {name} rc={proc.returncode}\n{combined.decode('utf-8', errors='replace')[:1200]}")
        outputs.append(combined.decode("utf-8", errors="replace").splitlines())
    require(outputs[0] == outputs[1], label + " dual-host output mismatch")
    n = len(rows)
    counts = f"NovaCLR priority methods={n} rows={n * 5} exceptions=0"
    if rejected and expected_status == 3:
        # With the wrong identity CoreLib loses its UnsafeAccessor qualification.
        # read_body rejects the first bodyless accessor during image loading,
        # before the consumer opens audit files or calls an entry point.
        require(not disp.exists() and not managed.exists(), label + " opened an audit stream")
        require(outputs[0] == ["load failed status=3 handle=ffffffffffffffff",
                               "  load: file_offset=10572172: MethodDef RVA inconsistent with method flags"],
                f"{label} wrong load rejection: {outputs[0]}")
        return [], []
    if rejected:
        require(not disp.read_bytes() and not managed.read_bytes(), label + " unexpectedly executed")
        observed = [line for line in outputs[0] if not line.startswith("  ")]
        expected_lines = [counts] + [
            f"{r[0]}::{r[1]} input={x} expected={v} actual=-2147483648 status={expected_status}"
            for r in rows for x, v in zip(INPUTS, r[2:])
        ]
        require(observed == expected_lines, f"{label} wrong refusal: {observed[:6]}")
        return [], []
    passed = [f"PASS {r[0]}::{r[1]} 5" for r in rows]
    require(outputs[0] == [*passed, counts], label + " mismatched pass rows")
    return disp, managed


def patch_byte(out, label, source, position, value):
    data = bytearray(source.read_bytes())
    require(data[position] != value, f"no-op patch for {label}")
    data[position] = value
    dest = out / (label + source.suffix)
    dest.write_bytes(data)
    return dest


def wrong_runtime_reference(out, caller):
    image = Image(caller, digest(caller))
    try:
        references = [image.row(35, i + 1) for i in range(image.counts[35])]
        (runtime,) = [row for row in references if image.string(row[6]) == "System.Runtime"]
        token = image.blob(runtime[5])
        require(token.hex() == "b03f5f7f11d50a3a", "wrong Runtime reference token")
        offset = image.streams["#Blob"][0] + runtime[5] + 1
        require(image.block(offset, 8) == token, "unexpected token offset")
        return patch_byte(out, "wrong_reference", caller, offset, token[0] ^ 1)
    finally:
        image.close()


def malformed_images(out, source):
    image = Image(source, CORE)
    try:
        key_index = image.row(32, 1)[6]
        key = image.blob(key_index)
        key_start = image.streams["#Blob"][0] + key_index
        width = 1 if image.data[key_start] < 128 else 2 if image.data[key_start] < 192 else 4
        require(key and image.block(key_start + width, len(key)) == key, "unexpected CoreLib public key")
        wrong_key = patch_byte(out, "wrong_key_core", source, key_start + width + len(key) - 1, key[-1] ^ 1)

        strings, size = image.streams["#Strings"]
        name = b"\0_segments\0"
        location = image.data.find(name, strings, strings + size)
        require(location >= 0 and image.data.find(name, location + 1, strings + size) < 0,
                "missing or ambiguous _segments field")
        layout = patch_byte(out, "tampered_layout_core", source, location + 2, ord("X"))

        method = image.method("06004902")
        require(method.full_name == "System.Text.CompositeFormat::Parse" and method.code[0] == 2,
                "unexpected CompositeFormat.Parse IL")
        start = image.offset(method.rva)
        header = 1 if image.data[start] & 3 == 2 else 4 * (image.u16(start) >> 12)
        il = patch_byte(out, "tampered_il_core", source, start + header, 3)
        return wrong_key, layout, il
    finally:
        image.close()


# Pinned CoreLib callvirt sites. The test verifies each site's operand and the
# target's actual virtual slot using the PE, independently of the event log.
TRY_FORMAT = ("06000E23", "06001662", "060016F4", "060027E8", "06002879")
OBJECT_STRING = ("060009C5", "06000D57")
VIRTUAL_SITES = (
    ("06000615", "IL_0017", "06000B0D", ("060008C0",)),
    ("06000A02", "IL_004F", "060006EF", ("06004C07",)),
    ("06000ACA", "IL_0001", "06000ACB", ("060008DB",)),
    ("06000ACC", "IL_0001", "06000ACD", ("06000880",)),
    ("06004906", "IL_004B", "060006EF", ("06004C07",)),
    ("06004906", "IL_00B7", "060006EF", ("06004C07",)),
    ("06004906", "IL_020D", "060006EF", ("06001CE8",)),
    ("06004BFD", "IL_001C", "060015A6", ("0600350A", "060037DE")),
    ("06004BFD", "IL_023D", "060018D5", TRY_FORMAT),
    ("06004BFD", "IL_029B", "060015A7", ("06000E25", "06001661", "060016F3", "060027E7", "06002878")),
    ("06004BFD", "IL_02AD", "060006EF", OBJECT_STRING),
    ("06004C07", "IL_001B", "060006EF", ("06001E8A",)),
    ("060080FA", "IL_001C", "060007C3", ("060007C5",)),
    ("0600812F", "IL_000B", "06000B0D", ("060008C0",)),
    ("06008170", "IL_000A", "06000B0D", ("060008C0",)),
    ("060082BD", "IL_00B2", "060018D5", TRY_FORMAT),
    ("060082BD", "IL_00EA", "060006EF", OBJECT_STRING),
    ("060082C6", "IL_0022", "060015A6", ("060037DE",)),
)


def verified_slots(path):
    image = Image(path, CORE)
    interfaces = {image.row(9, n + 1) for n in range(image.counts[9])}
    implementations = {image.row(25, n + 1) for n in range(image.counts[25])}
    allowed = set()
    for caller, site, slot, targets in VIRTUAL_SITES:
        require(image.site(caller, site, slot)[0].startswith("6f"), "expected callvirt")
        for token in targets:
            verifies_slot(image, slot, token, interfaces, implementations)
            allowed.add((CORE, caller, site, slot, CORE, token, image.method(token).full_name))
    image.close()
    return allowed


def check_evidence(caller, dispatch, events, virtual_calls):
    client = digest(caller)
    dispatch_counts = Counter()
    for row in read_tsv(dispatch):
        require(len(row) >= 3 and row[2].upper() not in LEGACY_OPS, f"legacy or malformed row: {row}")
        if len(row) >= 4 and row[3].upper() in PUBLIC_ROOTS:
            dispatch_counts[row[2].upper()] += 1

    total_events = 0

    def counted_events():
        nonlocal total_events
        for row in read_tsv(events):
            total_events += 1
            yield row

    parsed = parse_events(counted_events(), virtual_calls=virtual_calls)
    root_tokens = Counter()
    all_core_names = Counter()
    root_enters = 0
    root_returns = 0
    root_unwinds = 0

    def walk(node):
        if isinstance(node, LinkedFrame):
            if node.row[5] == CORE:
                all_core_names[node.row[7]] += 1
            for ch in node.children:
                walk(ch)

    for item in parsed:
        if isinstance(item, LinkedFrame) and item.row[1] == client and item.row[5] == CORE:
            tok = item.row[6]
            if tok in PUBLIC_ROOTS:
                require(item.row[7] == PUBLIC_ROOTS[tok], f"wrong symbol for {tok}: {item.row[7]}")
                root_tokens[tok] += 1
                root_enters += 1
                if item.outcome == "return":
                    root_returns += 1
                elif item.outcome == "unwind":
                    root_unwinds += 1
            walk(item)

    # 3. Verify all 18/18 public entry MethodDefs were entered
    missing = sorted(set(PUBLIC_ROOTS.keys()) - set(root_tokens.keys()))
    require(not missing, f"missing public CoreLib entry points: {missing}")

    # 4. Verify key internal CoreLib IL methods ran (not bypassed!)
    for required_sym in (
        "System.String::FormatHelper",
        "System.Text.ValueStringBuilder::AppendFormatHelper",
        "System.Text.ValueStringBuilder::Grow",
        "System.Text.ValueStringBuilder::Dispose",
        "System.Text.CompositeFormat::TryParseLiterals",
        "System.Text.CompositeFormat::ValidateNumberOfArgs",
        "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::AppendLiteral",
        "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::AppendFormatted",
        "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::GrowCore",
        "System.Runtime.CompilerServices.DefaultInterpolatedStringHandler::ToStringAndClear",
        "System.Buffers.SharedArrayPool`1::Rent",
        "System.Buffers.SharedArrayPool`1::Return",
        "System.Int32::TryFormat",
        "System.UInt32::TryFormat",
        "System.Int64::TryFormat",
        "System.UInt64::TryFormat",
        "System.Char::System.ISpanFormattable.TryFormat",
        "System.Boolean::ToString",
        "System.ThrowHelper::ThrowFormatInvalidString",
        "System.ThrowHelper::ThrowFormatIndexOutOfRange",
        "System.SR::Format",
    ):
        require(all_core_names[required_sym] > 0, f"missing CoreLib internal frame: {required_sym}")

    # 5. Verify 1:1 pairing between managed.tsv root exits and dispatch.tsv 20000/20001 rows for our 18 tokens
    disp_ok = dispatch_counts['20000']
    disp_unw = dispatch_counts['20001']
    require(disp_ok == root_returns and disp_unw == root_unwinds,
            f"dispatch/managed mismatch: disp=({disp_ok},{disp_unw}) managed=({root_returns},{root_unwinds})")

    return {
        "public_roots_hit": len(root_tokens),
        "root_enters": root_enters,
        "root_returns": root_returns,
        "root_unwinds": root_unwinds,
        "total_events": total_events,
        "pool_rent": all_core_names["System.Buffers.SharedArrayPool`1::Rent"],
        "pool_return": all_core_names["System.Buffers.SharedArrayPool`1::Return"],
        "sr_format": all_core_names["System.SR::Format"],
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("StringFormatLinkedCases.cs.in"))
    opts = parser.parse_args()

    hosts, runtime, out = opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    dotnet = Path(shutil.which("dotnet")).resolve()

    core = runtime / "System.Private.CoreLib.dll"
    facade = runtime / "System.Runtime.dll"
    require(digest(core) == CORE, "unexpected System.Private.CoreLib.dll digest")
    require(digest(facade) == RUNTIME_SHA, "unexpected System.Runtime.dll digest")

    virtual_calls = verified_slots(core)
    caller, rows = compile_caller(dotnet, opts.source.resolve(), out)

    # 1. Forward load order: CoreLib + Runtime
    disp_fwd, ev_fwd = run_hosts(hosts, [core, facade], caller, out, "forward", rows)
    stats_fwd = check_evidence(caller, disp_fwd, ev_fwd, virtual_calls)

    # 2. Reverse load order: Runtime + CoreLib (order invariance)
    disp_rev, ev_rev = run_hosts(hosts, [facade, core], caller, out, "reverse", rows)
    stats_rev = check_evidence(caller, disp_rev, ev_rev, virtual_calls)
    require(stats_fwd == stats_rev, f"forward/reverse stats mismatch: {stats_fwd} != {stats_rev}")

    # 3. Six binding refusals (status 5) and one load refusal (status 3), no execution
    probe = [rows[0]]  # FormatNoProviderOverloads
    run_hosts(hosts, [facade], caller, out, "no_core", probe, rejected=True, expected_status=5)
    run_hosts(hosts, [core], caller, out, "no_facade", probe, rejected=True, expected_status=5)
    core_dup = out / "CoreLibDup.dll"
    shutil.copyfile(core, core_dup)
    run_hosts(hosts, [core, core_dup, facade], caller, out, "duplicate_core", probe, rejected=True, expected_status=5)
    wrong_key, tampered_layout, tampered_il = malformed_images(out, core)
    run_hosts(hosts, [wrong_key, facade], caller, out, "wrong_key", probe, rejected=True, expected_status=3)
    bad_caller = wrong_runtime_reference(out, caller)
    run_hosts(hosts, [core, facade], bad_caller, out, "wrong_reference", probe, rejected=True, expected_status=5)
    for label, image in (("tampered_layout", tampered_layout),
                         ("tampered_il", tampered_il)):
        run_hosts(hosts, [image, facade], caller, out, label, probe, rejected=True, expected_status=5)

    # 4. Bare-load preservation check (no --load at all) on a simple format + CompositeFormat case
    bare_src = out / "BareCompat.cs"
    bare_src.write_text(r"""
using System;
using System.Text;
public static class BareCompat {
    public static int Basic(int x) {
        string a = string.Format("a={0};b={1}", "x", "y");
        var cf = CompositeFormat.Parse("c={0};d={1}");
        string b = string.Format(null, cf, x & 0xFF, (x & 7) + 1);
        return a.Length * 100 + b.Length + cf.MinimumArgumentCount;
    }
    public static int LinkedBuilder(int x) {
        var cf = CompositeFormat.Parse("{{{0,8:X4}}} [{1,-5:D3}]");
        var sb = new StringBuilder();
        sb.AppendFormat(null, cf, x, ~x);
        string text = sb.ToString();
        int result = text.Length;
        foreach (char c in text) result = unchecked(result * 31 + c);
        return result;
    }
    public static void Main() {
        int[] xs = [0, 1, -1, int.MinValue, int.MaxValue];
        Console.WriteLine("BareCompat\tBasic\t" + string.Join("\t", Array.ConvertAll(xs, Basic)));
        Console.WriteLine("BareCompat\tLinkedBuilder\t" + string.Join("\t", Array.ConvertAll(xs, LinkedBuilder)));
    }
}
""", encoding="utf-8")
    bare_dll = out / "BareCompat.dll"
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    bare_dll.with_suffix(".runtimeconfig.json").write_text(
        json.dumps({"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                                       "framework": {"name": "Microsoft.NETCore.App", "version": PATCH}}}),
        encoding="ascii")
    subprocess.run([str(dotnet), str(csc), "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                    "-optimize+", "-deterministic+", "-warnaserror+", "-out:" + str(bare_dll),
                    *["-r:" + str(r) for r in sorted(refs.glob("*.dll"))], str(bare_src)],
                   cwd=out, check=True, timeout=150)
    bare_oracle = subprocess.check_output([str(dotnet), "--fx-version", PATCH, str(bare_dll)],
                                          cwd=out, timeout=90)
    bare_rows = [line.split("\t") for line in bare_oracle.decode("utf-8").splitlines()]
    bare_disp, bare_ev = run_hosts(hosts, [], bare_dll, out, "bare_load", bare_rows)
    require(not bare_ev.stat().st_size, "bare load unexpectedly emitted managed CoreLib frames")

    bare_ops = {row[2].upper() for row in read_tsv(bare_disp)}
    require({"1006B", "100AA"} <= bare_ops, "bare load did not exercise the legacy format paths")

    # The builder consumes a pattern produced by managed CompositeFormat.Parse.
    _, mixed_ev = run_hosts(hosts, [core, facade], bare_dll, out, "linked_builder", bare_rows[1:])
    parsed = parse_events(read_tsv(mixed_ev), virtual_calls=virtual_calls)
    parsed_calls = [item for item in parsed if isinstance(item, LinkedFrame) and
                    item.row[5:8] == (CORE, "06004902", PUBLIC_ROOTS["06004902"])]
    require(len(parsed_calls) == 5 and all(f.outcome == "return" for f in parsed_calls),
            "builder did not consume five managed parses")

    summary = {"forward": stats_fwd, "reverse": stats_rev, "negatives_passed": 7, "bare_load": "PASS",
               "linked_builder": "PASS"}
    (out / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print("PASS string_format_linked", json.dumps(summary))


if __name__ == "__main__":
    main()
