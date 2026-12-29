"""TASK-048/054. Differential and managed IL audit for System.Version via CoreLib IL.

python -B tests/compat/bcl_audit/version_linked.py --hosts HOSTS --runtime FX --out NEW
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
if not (ROOT / "tests/compat/bcl_audit/decimal_cases.py").exists():
    ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests/compat/bcl_audit"))
sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))

from decimal_cases import CORE, INPUTS, digest
from joint_pe import Image
from linked_events import LinkedFrame, parse_events
from migration import require

RUNTIME_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
SDK = "10.0.403"
PATCH = "10.0.14"

CASES = (
    "ConstructorsAndProps", "CompareAndEquality", "ComparisonOperators",
    "ToStringAllFields", "TryFormatCharCases", "TryFormatUtf8Cases",
    "ParseAndTryParseString", "ParseAndTryParseCharSpan", "ParseAndTryParseUtf8Span",
    "ConstructorAndFormatExceptions", "ParseExceptionsExact", "RecoveryAndGC",
)

# Pure value/formatting/parsing cases using only standalone-supported BCL APIs
# (Clone/Math.Sign require CoreLib; legacy bare-load exception messages also differ from CoreLib SR).
BARE_CASES = (
    "ComparisonOperators", "ToStringAllFields", "TryFormatCharCases",
    "TryFormatUtf8Cases", "ParseAndTryParseCharSpan",
)

# Constrained virtual Object::ToString calls inside CoreLib IL (Version::ToString, Number::ThrowFormatException).
VIRTUAL_CALLS = {
    (CORE, "06000ACC", "IL_0001", "06000ACD", CORE, "06000880", "System.RuntimeType::IsValueTypeImpl"),
    (CORE, "06002AFB", "IL_002A", "060006EF", CORE, "06001E8A", "System.Span`1::ToString"),
    (CORE, "06001B56", "IL_0056", "060006EF", CORE, "06001CE8", "System.ReadOnlySpan`1::ToString"),
}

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
            "ConstructorsAndProps", "CompareAndEquality", "ComparisonOperators",
            "ToStringAllFields", "TryFormatCharCases", "TryFormatUtf8Cases",
            "ParseAndTryParseString", "ParseAndTryParseCharSpan", "ParseAndTryParseUtf8Span",
            "ConstructorAndFormatExceptions", "ParseExceptionsExact", "RecoveryAndGC"
        })
        {
            var m = typeof(VersionLinkedCases).GetMethod(name, BindingFlags.Public | BindingFlags.Static)!;
            var f = m.CreateDelegate<Converter<int, int>>();
            Console.WriteLine($"VersionLinkedCases\t{name}\t" + string.Join("\t", Array.ConvertAll(inputs, f)));
        }
    }
}
"""


def read_tsv(path):
    with path.open(encoding="utf-8", newline="") as f:
        return list(csv.reader(f, delimiter="\t"))


def compile_caller(dotnet, source, out):
    csc = dotnet.parent / "sdk" / SDK / "Roslyn/bincore/csc.dll"
    refs = dotnet.parent / "packs/Microsoft.NETCore.App.Ref" / PATCH / "ref/net10.0"
    src_copy = out / "VersionLinkedCases.cs"
    src_copy.write_bytes(source.read_bytes())
    (out / "Oracle.cs").write_text(DRIVER, encoding="utf-8")
    dll = out / "VersionLinkedCases.dll"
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
    rows = read_tsv(oracle)
    require(tuple(r[1] for r in rows) == CASES and all(len(r) == 7 and r[0] == "VersionLinkedCases" for r in rows),
            "incomplete VersionLinkedCases oracle")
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
    return read_tsv(disp), read_tsv(managed)


def patch_bytes(out, label, source, pattern_hex, offset, value):
    data = bytearray(source.read_bytes())
    pat = bytes.fromhex(pattern_hex)
    pos = data.find(pat)
    require(pos >= 0 and data.find(pat, pos + 1) < 0, f"non-unique patch pattern for {label}")
    require(data[pos + offset] != value, f"no-op patch for {label}")
    data[pos + offset] = value
    dest = out / (label + source.suffix)
    dest.write_bytes(data)
    return dest


def check_evidence(caller, core_path, dispatch, events):
    client = digest(caller)
    # Zero legacy AppDomain/AppDomainCtor native dispatch in VersionLinkedCases!
    require(all(row[2] not in ("10084", "100C1") for row in dispatch),
            "legacy AppDomain/AppDomainCtor 10084/100C1 dispatch observed")

    # Full structural validation using official linked_events.parse_events
    all_roots = list(parse_events(events, virtual_calls=VIRTUAL_CALLS))
    ver_roots = [f for f in all_roots if isinstance(f, LinkedFrame) and f.row[7].startswith("System.Version::")]
    require(len(ver_roots) >= 500, f"too few Version root frames: {len(ver_roots)}")

    # Verify dispatch.tsv pairs 1:1 with every System.Version root enter/exit
    disp_ver = [
        (r[4], r[5], r[1], r[3], r[0], r[2])
        for r in dispatch if r[2] in ("20000", "20001") and r[0].startswith("System.Version::")
    ]
    mng_ver = [
        (f.row[0], f.row[2], f.row[3], f.row[6], f.row[7], "20001" if f.outcome == "unwind" else "20000")
        for f in ver_roots
    ]
    require(disp_ver == mng_ver, f"dispatch/managed mismatch disp={len(disp_ver)} mng={len(mng_ver)}")

    # Count all entered symbols and distinct public System.Version tokens
    names = Counter()
    pub_tokens = set()
    for row in events:
        if len(row) == 9:
            names[row[7], row[8]] += 1
    for f in ver_roots:
        require(f.row[1] == client and f.row[5] == CORE and f.row[4].startswith("0A"),
                f"invalid Version root frame {f.row}")
        pub_tokens.add(f.row[6])

    # All 35 public System.Version MethodDefs in .NET 10.0.14 CoreLib (27 LinkedVersion + 8 LinkedRecord)!
    core = Image(core_path, CORE)
    try:
        for tok in pub_tokens:
            m = core.method(tok)
            require(m.owner == "System.Version" and m.ordinary_il(), f"bad core Version method {tok}")
    finally:
        core.close()
    require(len(pub_tokens) == 35, f"expected all 35 public System.Version MethodDefs, got {len(pub_tokens)}: {sorted(pub_tokens)}")

    # Verify key internal CoreLib IL helpers and audited services actually ran
    must_enter = (
        "System.Version::.ctor",
        "System.Version::Clone",
        "System.Version::CompareTo",
        "System.Version::Equals",
        "System.Version::GetHashCode",
        "System.Version::op_Equality",
        "System.Version::op_Inequality",
        "System.Version::op_LessThan",
        "System.Version::op_LessThanOrEqual",
        "System.Version::op_GreaterThan",
        "System.Version::op_GreaterThanOrEqual",
        "System.Version::ToString",
        "System.Version::TryFormat",
        "System.Version::TryFormatCore",
        "System.Version::Parse",
        "System.Version::TryParse",
        "System.Version::ParseVersion",
        "System.Version::TryParseComponent",
        "System.Number::TryFormatUInt32",
        "System.Number::TryUInt32ToDecStr",
        "System.Number::UInt32ToDecChars",
        "System.Number::WriteTwoDigits",
        "System.Number::ParseBinaryInteger",
        "System.Number::TryParseBinaryInteger",
        "System.Number::TryParseBinaryIntegerStyle",
        "System.Number::ThrowOverflowOrFormatException",
        "System.Number::ThrowFormatException",
        "System.Number::ThrowOverflowException",
        "System.Number::TrailingZeros",
        "System.Buffers.Text.FormattingHelpers::CountDigits",
        "System.Numerics.BitOperations::Log2",
        "System.Numerics.BitOperations::Log2SoftwareFallback",
        "System.MemoryExtensions::ContainsAnyExcept",
        "System.MemoryExtensions::IndexOfAnyExcept",
        "System.SpanHelpers::IndexOfAnyExceptValueType",
        "System.SpanHelpers::NonPackedIndexOfValueType",
        "System.Span`1::ToString",
        "System.ReadOnlySpan`1::ToString",
        "System.ArgumentOutOfRangeException::ThrowIfNegative",
        "System.ArgumentOutOfRangeException::ThrowNegative",
        "System.ArgumentNullException::ThrowIfNull",
        "System.SR::get_Arg_MustBeVersion",
        "System.SR::get_Arg_VersionString",
        "System.SR::get_ArgumentOutOfRange_Bounds_Lower_Upper",
        "System.SR::get_ArgumentOutOfRange_Generic_MustBeNonNegative",
        "System.SR::get_Format_InvalidString",
        "System.SR::get_Format_InvalidStringWithValue",
        "System.SR::get_Overflow_Int32",
    )
    for sym in must_enter:
        require(names[sym, "enter"] > 0, f"missing CoreLib IL enter for {sym}")
    require(names["System.SR::GetResourceString", "service"] > 0, "missing SR.GetResourceString service")
    require(names["System.Text.Unicode.Utf8::IsValid", "service"] > 0, "missing Utf8.IsValid service")
    require(names["System.Text.Encoding::GetString", "service"] > 0, "missing Encoding.GetString service")
    throws = sum(c for (_, ev), c in names.items() if ev == "throw")
    require(throws >= 50, f"expected >=50 real CoreLib IL throws, got {throws}")
    return len(ver_roots), len(events), len(pub_tokens), throws


def verify(hosts, runtime, out, source):
    dotnet = Path(shutil.which("dotnet")).resolve()
    facade = runtime / "System.Runtime.dll"
    core = runtime / "System.Private.CoreLib.dll"
    require(digest(facade) == RUNTIME_SHA and digest(core) == CORE,
            "unexpected .NET 10.0.14 runtime image digests")
    out.mkdir(parents=True)
    caller, rows = compile_caller(dotnet, source, out)

    forward = run_hosts(hosts, [facade, core], caller, out, "forward", rows)
    root_count, ev_count, pub_count, throw_count = check_evidence(caller, core, *forward)

    reverse = run_hosts(hosts, [core, facade], caller, out, "reverse", rows)
    require(reverse == forward, "reverse load order changed dispatch or managed trace")

    # Bare-load preservation check (no framework images loaded -> standalone native fallback passes cleanly)
    bare_rows = [r for r in rows if r[1] in BARE_CASES]
    bare_disp, bare_mng = run_hosts(hosts, [], caller, out, "bare", bare_rows)
    require(not bare_mng, "bare-load unexpectedly emitted managed CoreLib events")
    require(any(r[2] in ("10084", "100C1") for r in bare_disp), "bare-load did not use standalone native fallback")

    # Negative pre-execution refusals (status=5, 0 managed frames, 0 dispatch rows)
    probes = rows[:2]
    for label, images in (
        ("no-core", [facade]),
        ("no-facade", [core]),
        ("duplicate-core", [facade, core, core]),
    ):
        run_hosts(hosts, images, caller, out, label, probes, rejected=True, expected_status=5)

    # Tamper caller System.Runtime public key token (b03f5f7f11d50a3a -> b03f5f7f11d50a3b)
    wrong_key = patch_bytes(out, "wrong-key", caller, "08B03F5F7F11D50A3A", 8, 0x3B)
    run_hosts(hosts, [facade, core], wrong_key, out, "wrong-key", probes, rejected=True, expected_status=5)

    # Tamper CoreLib System.Version field layout (clear initonly 0x20 on _Major)
    core_img = Image(core, CORE)
    try:
        owner = next(i for i in range(1, core_img.counts[2] + 1) if core_img.type_name(i) == "System.Version")
        field = core_img.row(2, owner)[4]
        require(core_img.row(4, field)[0] == 0x21, "missing readonly _Major field")
        start, stride, _ = core_img.tables[4]
        layout_bytes = bytearray(core.read_bytes())
        layout_bytes[start + stride * (field - 1)] = 1
        tampered_layout = out / "tampered-layout" / core.name
        tampered_layout.parent.mkdir()
        tampered_layout.write_bytes(layout_bytes)

        # Tamper CoreLib System.Version::CompareTo(Version) IL (06002AF7)
        cmp_m = core_img.method("06002AF7")
        il_bytes = bytearray(core.read_bytes())
        pos = il_bytes.find(cmp_m.code)
        require(pos >= 0 and il_bytes.find(cmp_m.code, pos + 1) < 0, "non-unique CompareTo IL")
        il_bytes[pos] = 0x01  # break opcode
        tampered_il = out / "tampered-il" / core.name
        tampered_il.parent.mkdir()
        tampered_il.write_bytes(il_bytes)
    finally:
        core_img.close()

    run_hosts(hosts, [facade, tampered_layout], caller, out, "tampered-layout", [rows[0]], rejected=True, expected_status=5)
    run_hosts(hosts, [facade, tampered_il], caller, out, "tampered-il", [rows[0]], rejected=True, expected_status=5)

    print(f"PASS VersionLinkedCases {len(rows) * 5} rows per host, {pub_count}/35 public Version MethodDefs, "
          f"{root_count} root Version IL calls, {ev_count} managed events, {throw_count} CoreLib throws, "
          f"0 legacy 10084/100C1, bare-load {len(bare_rows) * 5} rows OK, 6 negative refusals, forward==reverse")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--hosts", type=Path, required=True)
    parser.add_argument("--runtime", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--source", type=Path, default=Path(__file__).with_name("VersionLinkedCases.cs.in"))
    opts = parser.parse_args()
    verify(opts.hosts.resolve(), opts.runtime.resolve(), opts.out.resolve(), opts.source.resolve())
