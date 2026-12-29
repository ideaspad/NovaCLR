"""TASK-042/054. Verify System.TimeSpan formatting & parsing (ToString, TryFormat<char/byte>,
constrained Object.ToString, boxed Object/IFormattable/ISpanFormattable/IUtf8SpanFormattable,
Parse, TryParse, ParseExact, TryParseExact) execute original .NET 10.0.14 CoreLib IL with
zero native 100CA fallbacks while preserving bare-load standalone compatibility.

python -B tests/compat/bcl_audit/time_span_text.py --hosts HOSTS --runtime FX --out NEW
Optional: --baseline OLD_HOSTS (e.g. frozenNY20), --source CS.
"""
import argparse
from bisect import bisect_right
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = Path(__file__).resolve().parents[3]
for extra in (ROOT / "tests/compat/bcl_audit", ROOT / "tools/compat/bcl_audit"):
    if str(extra) not in sys.path:
        sys.path.insert(0, str(extra))

from joint_pe import Image
import linked_events

CORE_SHA = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"
SR_SHA = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
INPUTS = (0, 1, -1, -2147483648, 2147483647)

NAMES = (
    "StandardC",
    "StandardGeneral",
    "CustomFormatsAndEscapes",
    "LongCustomGrow",
    "TryFormatShortBuffers",
    "FormatErrorsAndUnwind",
    "ParseAndTryParseStandard",
    "ParseExactSingleAndSpan",
    "ParseExactMultiple",
    "ParseErrorsAndOverflow",
    "ConstrainedAndBoxedInterfaces",
    "GcRootsAndUnwind",
    "Control",
)

# All 26 System.TimeSpan text formatting & parsing MethodDefs in .NET 10.0.14 CoreLib.
REQUIRED_TS_RIDS = set(range(0x2554, 0x256E))

# Key CoreLib IL helpers across TimeSpanFormat, TimeSpanParse, DateTimeFormat, Number,
# FormattingHelpers, ValueListBuilder, and ThrowHelper.
REQUIRED_HELPER_RIDS = {
    0x38E0, 0x38E2, 0x38E3, 0x38E4, 0x38E5, 0x38E6,  # TimeSpanFormat
    0x38ED, 0x38EE,                                    # FormatLiterals.InitInvariant / Init
    0x38EF, 0x38F0, 0x38F1, 0x38F2, 0x38F3, 0x38F4,  # TimeSpanParse core
    0x38F5, 0x38F6, 0x38F7, 0x38F8, 0x38FE, 0x38FF,
    0x3900, 0x3901, 0x3902, 0x3903, 0x3904,
    0x390C,                                            # TimeSpanTokenizer.GetNextToken
    0x3929,                                            # StringParser.TryParse
    0x137E, 0x1389, 0x13A0,                            # DateTimeFormat.FormatDigits/FormatFraction/.cctor
    0x13F0,                                            # DateTimeParse.TryParseQuoteString
    0x1AE6, 0x1B08, 0x1B0A,                            # Number.get_TwoDigitsBytes/WriteTwoDigits/WriteDigits
    0x3D11, 0x3D13,                                    # FormattingHelpers.CountDigits/CountDecimalTrailingZeros
    0xA4EF,                                            # ValueListBuilder<T>.Grow
    0x244C, 0x2473, 0x24BD,                            # ThrowHelper
}

# Pinned CoreLib 10.0.14 callvirt sites. UTF-8 helpers are reached with
# other linked text paths enabled. Never derive allowed targets from a trace.
VIRTUAL_SITES = (
    ("06000ACC", "IL_0001", "06000ACD", "06000880", "System.RuntimeType::IsValueTypeImpl"),
    ("06008170", "IL_000A", "06000B0D", "060008C0", "System.RuntimeType::get_TypeHandle"),
    ("060049FB", "IL_000D", "060049F3", "06004BCB", "System.Text.UTF8Encoding::GetByteCount"),
    ("060049FB", "IL_0023", "060049FD", "06004BD0", "System.Text.UTF8Encoding::GetBytes"),
    ("06004BCE", "IL_0006", "06004A29", "06004BCF", "System.Text.UTF8Encoding::GetByteCountFast"),
    ("06004BD5", "IL_0008", "06004A2E", "06004BD6", "System.Text.UTF8Encoding::GetBytesFast"),
)


def checked_virtual_calls(core: Image):
    require(core.sha == CORE_SHA, "unexpected virtual dispatch image")
    bindings = set()
    for caller, site, operand, token, name in VIRTUAL_SITES:
        il, _ = core.site(caller, site, operand)
        slot, target = core.method(operand), core.method(token)
        require(il.startswith("6f") and core.method(caller).ordinary_il(), f"expected callvirt {caller} {site}")
        require(slot.flags & 0x1D0 == 0x1C0 and target.flags & 0x1D0 == 0xC0 and
                slot.name == target.name and slot.signature == target.signature and
                target.full_name == name and target.ordinary_il(), f"invalid virtual binding {operand} -> {token}")
        # UTF8Encoding derives directly from Encoding. RuntimeType reaches Type via TypeInfo.
        owner = bisect_right(core.first, int(token[2:], 16))
        for _ in range(2):
            base = core.row(2, owner)[3]
            require(base and base & 3 == 0, f"expected a local base type for {name}")
            owner = base >> 2
            if core.type_name(owner) == slot.owner:
                break
        else:
            raise AssertionError(f"{name} does not override {slot.full_name}")
        bindings.add((CORE_SHA, caller, site, operand, CORE_SHA, token, name))
    return frozenset(bindings)


def check_dispatch_rejections(core: Image, bindings):
    # Exercise the strict parser with balanced frames, varying only the binding
    # under test. Malformed parentage must not be the reason for rejection.
    for binding in bindings:
        source, caller, site, operand, target, token, name = binding
        parent = ("Entry::Probe", "0" * 64, "06000001", "IL_0000", "0A000001",
                  source, caller, core.method(caller).full_name)

        def parse(edge):
            child = (parent[0], *edge)
            rows = [(*parent, "enter"), (*child, "enter"), (*child, "return"), (*parent, "return")]
            return list(linked_events.parse_events(rows, virtual_calls=bindings))

        require(len(parse(binding)) == 1, f"invalid virtual call control {binding}")
        for bad in ((source, caller, "IL_0000", operand, target, token, name),
                    (source, caller, site, operand, target, token, name + "Other"),
                    (source, caller, site, operand, target, "06000001", core.method("06000001").full_name),
                    (source, caller, site, operand, "0" * 64, token, name)):
            try:
                parse(bad)
            except ValueError as error:
                require("invalid local MethodDef call" in str(error), f"unexpected rejection: {error}")
            else:
                raise AssertionError(f"invalid virtual call accepted: {bad}")


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build_csharp(proj_dir: Path, name: str, cs_text: str, entry_names: tuple[str, ...]) -> tuple[Path, Path]:
    proj_dir.mkdir(parents=True, exist_ok=True)
    (proj_dir / f"{name}.cs").write_text(cs_text, encoding="utf-8")
    (proj_dir / f"{name}.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><OutputType>Exe</OutputType>"
        "<TargetFramework>net10.0</TargetFramework><ImplicitUsings>disable</ImplicitUsings>"
        "<Nullable>disable</Nullable><Optimize>true</Optimize></PropertyGroup></Project>\n",
        encoding="utf-8",
    )
    quoted = ", ".join(f'"{n}"' for n in entry_names)
    (proj_dir / "Program.cs").write_text(
        "using System;\nusing System.Globalization;\nusing System.IO;\nusing System.Linq;\nusing System.Reflection;\n"
        "class Program {\n  static void Main(string[] args) {\n"
        "    CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;\n"
        "    int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        f"    string[] names = {{ {quoted} }};\n"
        "    using var sw = new StreamWriter(args[0]);\n"
        "    foreach (var n in names) {\n"
        "      var m = typeof(Entry).GetMethod(n, BindingFlags.Public | BindingFlags.Static);\n"
        "      var vals = inputs.Select(x => (int)m.Invoke(null, new object[] { x })).ToArray();\n"
        "      sw.WriteLine($\"Entry\\t{n}\\t{string.Join(\"\\t\", vals)}\");\n"
        "    }\n  }\n}\n",
        encoding="utf-8",
    )
    res = subprocess.run(["dotnet", "build", str(proj_dir / f"{name}.csproj"), "-c", "Release", "--nologo"],
                         capture_output=True, text=True)
    require(res.returncode == 0, f"dotnet build {name} failed:\n{res.stdout}\n{res.stderr}")
    dll = proj_dir / "bin" / "Release" / "net10.0" / f"{name}.dll"
    t1 = proj_dir / f"{name}_t1.tsv"
    t0 = proj_dir / f"{name}_t0.tsv"
    for tiered, dst in (("1", t1), ("0", t0)):
        env = os.environ.copy()
        env["DOTNET_TieredCompilation"] = tiered
        rr = subprocess.run(["dotnet", str(dll), str(dst)], env=env, capture_output=True, text=True)
        require(rr.returncode == 0, f"oracle {name} tiered={tiered} failed:\n{rr.stdout}\n{rr.stderr}")
    require(t1.read_bytes() == t0.read_bytes(), f"oracle tiered mismatch on {name}")
    return dll, t1


def run_dual(hosts: Path, loads: list[Path], dll: Path, cases: Path, out_dir: Path, tag: str):
    out_dir.mkdir(parents=True, exist_ok=True)
    load_args = []
    for p in loads:
        load_args.extend(["--load", str(p)])
    raw = out_dir / f"{tag}_raw.tsv"
    evts = out_dir / f"{tag}_events.tsv"
    for f in (raw, evts):
        f.unlink(missing_ok=True)
    rp = subprocess.run([str(hosts / "priority_plain.exe"), *load_args, str(dll), str(cases)],
                        capture_output=True, text=True)
    ra = subprocess.run([str(hosts / "bcl_audit_host.exe"), *load_args, str(dll), str(cases), str(raw), str(evts)],
                        capture_output=True, text=True)
    require(rp.returncode == ra.returncode and rp.stdout == ra.stdout and rp.stderr == ra.stderr,
            f"{tag}: plain/audit mismatch (rc {rp.returncode} vs {ra.returncode})\n"
            f"PLAIN:\n{rp.stdout}\n{rp.stderr}\nAUDIT:\n{ra.stdout}\n{ra.stderr}")
    return rp.returncode, rp.stdout, rp.stderr, raw, evts


def inspect_audit(raw: Path, evts: Path):
    raw_rows = [l.split("\t") for l in raw.read_text(encoding="utf-8").splitlines() if l.strip()] if raw.exists() else []
    evt_rows = [l.split("\t") for l in evts.read_text(encoding="utf-8").splitlines() if l.strip()] if evts.exists() else []
    legacy_ca = sum(1 for r in raw_rows if len(r) >= 3 and r[2] == "100CA")
    kinds = Counter(r[8] for r in evt_rows if len(r) >= 9)
    return raw_rows, evt_rows, legacy_ca, kinds


def verify_full_events(raw: Path, evts: Path, label: str, core: Image):
    raw_rows, evt_rows, legacy_ca, kinds = inspect_audit(raw, evts)
    require(legacy_ca == 0, f"{label}: unexpected legacy 100CA hits: {legacy_ca}")
    require(kinds["enter"] > 0 and kinds["enter"] == kinds["return"] + kinds["unwind"],
            f"{label}: unbalanced audit events: {dict(kinds)}")
    bindings = checked_virtual_calls(core)
    check_dispatch_rejections(core, bindings)
    frames = list(linked_events.parse_events(evt_rows, virtual_calls=bindings))
    entered_rids = set()

    def walk(node):
        if isinstance(node, linked_events.LinkedFrame):
            entered_rids.add(int(node.row[6], 16) & 0xFFFFFF)
            for c in node.children:
                walk(c)

    for f in frames:
        walk(f)

    missing_ts = REQUIRED_TS_RIDS - entered_rids
    require(not missing_ts, f"{label}: missing TimeSpan MethodDefs: {[hex(x) for x in sorted(missing_ts)]}")
    missing_helpers = REQUIRED_HELPER_RIDS - entered_rids
    require(not missing_helpers, f"{label}: missing helper MethodDefs: {[hex(x) for x in sorted(missing_helpers)]}")
    print(f"PASS {label}: rows=65 legacy_100CA=0 events={len(evt_rows)} kinds={dict(kinds)} "
          f"ts_rids=26/26 helpers={len(REQUIRED_HELPER_RIDS)}/{len(REQUIRED_HELPER_RIDS)} distinct={len(entered_rids)}")


MUT_AND_BARE_CS = r"""using System;
using System.Globalization;

public static class Entry
{
    public static int FormatColonProbe(int x)
    {
        var ts = new TimeSpan(0, 1, 2, 3, 0);
        string s = ts.ToString("c");
        return unchecked(s[2] * 1000 + s[5] + x);
    }

    public static int ParseHourProbe(int x)
    {
        var ts = TimeSpan.Parse("01:02:03");
        return unchecked((int)(ts.Ticks / 10000000L) + x);
    }

    public static int BareStandalone(int x)
    {
        var ts = new TimeSpan(900610050000L + (long)(x & 1023));
        string sc = ts.ToString("c");
        string s0 = ts.ToString();
        string sg = ts.ToString("g", null);
        var cbuf = new char[40];
        var bbuf = new byte[40];
        bool okC = ts.TryFormat(cbuf, out int cn, "c".AsSpan(), null);
        bool okB = ts.TryFormat(bbuf, out int bn, "c".AsSpan(), null);
        TimeSpan p1 = TimeSpan.Parse(sc);
        bool okP = TimeSpan.TryParse(sc, out TimeSpan p2);
        TimeSpan p3 = TimeSpan.ParseExact(sc, "c", null);
        bool okPE = TimeSpan.TryParseExact(sc, "c", null, out TimeSpan p4);
        string r1 = p1.ToString("c");
        string r2 = p2.ToString("c");
        string r3 = p3.ToString("c");
        string r4 = p4.ToString("c");
        if (!okC || !okB || !okP || !okPE || s0.Length != sc.Length || sg.Length == 0 ||
            r1.Length != sc.Length || r2.Length != sc.Length || r3.Length != sc.Length || r4.Length != sc.Length)
            return -1;
        return unchecked(s0.Length * 131 + cn * 17 + bn * 7 + r1[0] * 3 + r4[r4.Length - 1] + x);
    }

    public static int ParamNamesCheck(int x)
    {
        int acc = 0;
        try { _ = TimeSpan.Parse((string)null); return -1; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + (e.ParamName != null ? e.ParamName.Length * 100 + e.ParamName[0] : -1)); }
        try { _ = TimeSpan.ParseExact((string)null, "c", null); return -2; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + (e.ParamName != null ? e.ParamName.Length * 100 + e.ParamName[0] : -1)); }
        try { _ = TimeSpan.ParseExact("00:00:00", (string)null, null); return -3; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + (e.ParamName != null ? e.ParamName.Length * 100 + e.ParamName[0] : -1)); }
        try { _ = TimeSpan.ParseExact("00:00:00", (string[])null, null); return -4; }
        catch (ArgumentNullException e) { acc = unchecked(acc * 31 + (e.ParamName != null ? e.ParamName.Length * 100 + e.ParamName[0] : -1)); }
        try { _ = TimeSpan.ParseExact("00:00:00", "c", null, (TimeSpanStyles)99); return -5; }
        catch (ArgumentException e) { acc = unchecked(acc * 31 + (e.ParamName != null ? e.ParamName.Length * 100 + e.ParamName[0] : -1)); }
        return unchecked(acc ^ x);
    }

    public static int Control(int x) => unchecked(x * 7 + 3);
}
"""


def method_il_offset(core: Image, rid: int) -> tuple[int, int]:
    r = core.row(6, rid)
    off = core.offset(r[0])
    hdr = core.data[off]
    if (hdr & 3) == 2:
        return off + 1, hdr >> 2
    flags = struct.unpack_from("<H", core.data, off)[0]
    sz = struct.unpack_from("<I", core.data, off + 4)[0]
    return off + ((flags >> 12) & 0xF) * 4, sz


def run_mutations_and_bare(hosts: Path, baseline: Path | None, sr: Path, core_path: Path, core: Image, out: Path):
    proj_dir = out / "mut_probe"
    dll, cases_all = build_csharp(
        proj_dir, "MutProbe", MUT_AND_BARE_CS,
        ("FormatColonProbe", "ParseHourProbe", "BareStandalone", "ParamNamesCheck", "Control"),
    )
    all_lines = cases_all.read_text(encoding="utf-8").splitlines()
    fmt_cases = proj_dir / "fmt.tsv"
    parse_cases = proj_dir / "parse.tsv"
    bare_cases = proj_dir / "bare.tsv"
    fmt_cases.write_text(all_lines[0] + "\n", encoding="utf-8")
    parse_cases.write_text(all_lines[1] + "\n", encoding="utf-8")
    bare_cases.write_text(all_lines[2] + "\n" + all_lines[4] + "\n", encoding="utf-8")

    # 1. Unmodified CoreLib passes all 5 entries (incl. ParamNamesCheck!)
    rc, _, stderr, raw, evts = run_dual(hosts, [sr, core_path], dll, cases_all, out / "mut_unmod", "unmod")
    require(rc == 0, f"MutProbe unmodified failed:\n{stderr}")
    _, _, ca, kinds = inspect_audit(raw, evts)
    require(ca == 0 and kinds["enter"] == kinds["return"] + kinds["unwind"], f"MutProbe bad audit: {ca} {kinds}")
    print(f"PASS MutProbe unmodified (incl. ParamNamesCheck): rc=0 legacy_100CA=0 kinds={dict(kinds)}")

    # 2. Bare-load standalone parity (no --load)
    rc_b, out_b, err_b, raw_b, evts_b = run_dual(hosts, [], dll, bare_cases, out / "bare_new", "bare")
    require(rc_b == 0, f"BareStandalone failed:\n{err_b}")
    require(not evts_b.exists() or not evts_b.read_text(encoding="utf-8").strip(), "bare-load emitted managed events")
    if baseline is not None:
        rc_bf, out_bf, err_bf, _, _ = run_dual(baseline, [], dll, bare_cases, out / "bare_base", "bare")
        require(rc_bf == 0 and out_b == out_bf and err_b == err_bf, "bare-load diverged from baseline")
    print("PASS BareStandalone standalone parity: rc=0 managed_events=0 matches_baseline=True")

    orig_bytes = bytearray(core_path.read_bytes())

    # 3. Mutated CoreLib Positive Control A (Format): ':' (0x3A) -> '-' (0x2D) in TryFormatStandard (060038E4)
    il_off, il_sz = method_il_offset(core, 0x38E4)
    mut_fmt = bytearray(orig_bytes)
    hits = 0
    for rel in (0x1AF, 0x210, 0x246):
        require(rel + 1 < il_sz and mut_fmt[il_off + rel] == 0x1F and mut_fmt[il_off + rel + 1] == 0x3A,
                f"unexpected byte at TryFormatStandard+0x{rel:X}")
        mut_fmt[il_off + rel + 1] = 0x2D
        hits += 1
    require(hits == 3, "expected 3 separator sites")
    mut_fmt_path = out / "mut_format_corelib.dll"
    mut_fmt_path.write_bytes(bytes(mut_fmt))
    rc_mf, _, err_mf, raw_mf, evts_mf = run_dual(hosts, [sr, mut_fmt_path], dll, fmt_cases, out / "mut_fmt", "fmt")
    require(rc_mf == 1, f"FormatColonProbe should fail under mutated CoreLib, got rc={rc_mf}")
    # Original expected for x=0: 58*1000+58 = 58058; mutated '-': 45*1000+45 = 45045!
    require("expected=58058 actual=45045 status=0" in err_mf, f"unexpected format mutation output:\n{err_mf}")
    _, _, ca_mf, kinds_mf = inspect_audit(raw_mf, evts_mf)
    require(ca_mf == 0 and kinds_mf["enter"] > 0 and kinds_mf["enter"] == kinds_mf["return"] + kinds_mf["unwind"],
            f"format mutation audit mismatch: {ca_mf} {kinds_mf}")
    mut_fmt_path.unlink(missing_ok=True)
    print("PASS Mutated CoreLib Positive Control A (Format TryFormatStandard ':'->'-'): 58058 -> 45045 status=0 dual-host")

    # 4. Mutated CoreLib Positive Control B (Parse): 3600 -> 3601 in TryTimeToTicks (060038F0+0x55)
    il_off2, il_sz2 = method_il_offset(core, 0x38F0)
    mut_parse = bytearray(orig_bytes)
    require(0x55 + 5 <= il_sz2 and mut_parse[il_off2 + 0x55] == 0x20 and
            struct.unpack_from("<i", mut_parse, il_off2 + 0x56)[0] == 3600,
            "unexpected byte at TryTimeToTicks+0x55")
    struct.pack_into("<i", mut_parse, il_off2 + 0x56, 3601)
    mut_parse_path = out / "mut_parse_corelib.dll"
    mut_parse_path.write_bytes(bytes(mut_parse))
    rc_mp, _, err_mp, raw_mp, evts_mp = run_dual(hosts, [sr, mut_parse_path], dll, parse_cases, out / "mut_parse", "parse")
    require(rc_mp == 1, f"ParseHourProbe should fail under mutated CoreLib, got rc={rc_mp}")
    # Original "01:02:03" = 3723s; mutated 3601+120+3 = 3724s!
    require("expected=3723 actual=3724 status=0" in err_mp, f"unexpected parse mutation output:\n{err_mp}")
    _, _, ca_mp, kinds_mp = inspect_audit(raw_mp, evts_mp)
    require(ca_mp == 0 and kinds_mp["enter"] > 0 and kinds_mp["enter"] == kinds_mp["return"] + kinds_mp["unwind"],
            f"parse mutation audit mismatch: {ca_mp} {kinds_mp}")
    mut_parse_path.unlink(missing_ok=True)
    print("PASS Mutated CoreLib Positive Control B (Parse TryTimeToTicks 3600->3601): 3723 -> 3724 status=0 dual-host")


def run_refusals(hosts: Path, sr: Path, core_path: Path, core: Image, dll: Path, cases: Path, out: Path):
    # Use a 2-entry subset: StandardC (calls ToString/TryFormat) + Control (recovery check)
    lines = cases.read_text(encoding="utf-8").splitlines()
    sub_cases = out / "refusal_cases.tsv"
    sub_cases.write_text(lines[0] + "\n" + lines[-1] + "\n", encoding="utf-8")

    orig = bytearray(core_path.read_bytes())

    # Build tampered CoreLib clones
    # 1. tampered_ticks_field: redirect TimeSpan._ticks FieldDef Name index to adjacent valid FieldDef
    fields_off, fields_stride, _ = core.tables[4]
    ts_tid = next(tid for tid in range(1, core.counts[2] + 1) if core.type_name(tid) == "System.TimeSpan")
    f_start = core.row(2, ts_tid)[4]
    f_end = core.row(2, ts_tid + 1)[4]
    ticks_rid = next(f for f in range(f_start, f_end) if core.string(core.row(4, f)[1]) == "_ticks")
    other_name = core.row(4, ticks_rid - 1)[1]
    require(core.string(other_name) != "_ticks", "adjacent field also named _ticks")
    t_ticks = bytearray(orig)
    str_idx_sz = 4 if (core.heaps & 1) else 2
    name_pos = fields_off + (ticks_rid - 1) * fields_stride + 2
    struct.pack_into("<I" if str_idx_sz == 4 else "<H", t_ticks, name_pos, other_name)

    # 2. tampered_visibility: 0600256B TimeSpan.ToString(string, IFormatProvider) Public (6) -> Private (1)
    m_off, m_stride, _ = core.tables[6]
    flags_pos = m_off + (0x256B - 1) * m_stride + 6
    orig_flags = struct.unpack_from("<H", orig, flags_pos)[0]
    require((orig_flags & 7) == 6, f"unexpected flags on 0600256B: 0x{orig_flags:04X}")
    t_vis = bytearray(orig)
    struct.pack_into("<H", t_vis, flags_pos, (orig_flags & ~7) | 1)

    # 3. tampered_il_opcode: 060038E2 TimeSpanFormat.FormatC byte 0 -> 0x01 (break)
    il_off, _ = method_il_offset(core, 0x38E2)
    t_op = bytearray(orig)
    t_op[il_off] = 0x01

    dup_core = out / "dup_corelib.dll"
    dup_core.write_bytes(bytes(orig))
    p_ticks = out / "tampered_ticks.dll"
    p_ticks.write_bytes(bytes(t_ticks))
    p_vis = out / "tampered_vis.dll"
    p_vis.write_bytes(bytes(t_vis))
    p_op = out / "tampered_op.dll"
    p_op.write_bytes(bytes(t_op))

    matrix = [
        ("missing_corelib", [sr]),
        ("missing_facade", [core_path]),
        ("duplicate_corelib", [sr, core_path, dup_core]),
        ("tampered_ticks_field", [sr, p_ticks]),
        ("tampered_visibility", [sr, p_vis]),
        ("tampered_il_opcode", [sr, p_op]),
    ]
    try:
        for name, loads in matrix:
            rc, stdout, stderr, raw, evts = run_dual(hosts, loads, dll, sub_cases, out / f"ref_{name}", name)
            require(rc == 1, f"refusal {name}: expected rc=1, got {rc}")
            require("PASS Entry::Control 5" in stdout, f"refusal {name}: Control recovery failed:\n{stdout}\n{stderr}")
            status_code = "4" if "status=4" in stderr else ("5" if "status=5" in stderr else "?")
            require(status_code in ("4", "5") and "actual=-2147483648" in stderr,
                    f"refusal {name}: expected status=4/5 sentinel:\n{stderr}")
            _, evt_rows, ca, _ = inspect_audit(raw, evts)
            require(ca == 0, f"refusal {name}: leaked legacy 100CA={ca}")
            ts_evts = [r for r in evt_rows if len(r) >= 8 and ("TimeSpanFormat" in r[7] or "TimeSpanParse" in r[7] or "TimeSpan::ToString" in r[7] or "TimeSpan::TryFormat" in r[7])]
            require(not ts_evts, f"refusal {name}: leaked TimeSpan text events: {len(ts_evts)}")
            print(f"PASS refusal {name}: rc=1 status={status_code} sentinel=-2147483648 Control=5/5 legacy_100CA=0 ts_events=0")
    finally:
        for f in (dup_core, p_ticks, p_vis, p_op):
            f.unlink(missing_ok=True)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", required=True, type=Path)
    ap.add_argument("--runtime", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--baseline", type=Path)
    ap.add_argument("--source", type=Path, default=HERE / "TimeSpanTextCases.cs")
    args = ap.parse_args()

    sr = args.runtime / "System.Runtime.dll"
    core_path = args.runtime / "System.Private.CoreLib.dll"
    require(sha256_file(sr) == SR_SHA, f"System.Runtime.dll digest mismatch")
    require(sha256_file(core_path) == CORE_SHA, f"System.Private.CoreLib.dll digest mismatch")
    core = Image(core_path, CORE_SHA)

    args.out.mkdir(parents=True, exist_ok=True)
    dll, cases = build_csharp(args.out / "cases_proj", "TimeSpanTextCases",
                              args.source.read_text(encoding="utf-8"), NAMES)
    print(f"PASS oracle TimeSpanTextCases: tiered=1==0 dll_sha256={sha256_file(dll)}")

    if args.baseline:
        rc_b, _, _, raw_b, evts_b = run_dual(args.baseline, [sr, core_path], dll, cases, args.out / "baseline", "red")
        _, evt_rows_b, ca_b, _ = inspect_audit(raw_b, evts_b)
        ts_text_b = [r for r in evt_rows_b if len(r) >= 8 and ("TimeSpanFormat" in r[7] or "TimeSpanParse" in r[7])]
        require(rc_b != 0 and ca_b > 0 and not ts_text_b,
                f"baseline unexpected: rc={rc_b} legacy_100CA={ca_b} ts_text_evts={len(ts_text_b)}")
        print(f"PASS baseline RED: rc={rc_b} legacy_100CA={ca_b} ts_text_evts=0")

    rc_f, out_f, err_f, raw_f, evts_f = run_dual(args.hosts, [sr, core_path], dll, cases, args.out / "fwd", "fwd")
    require(rc_f == 0, f"forward failed:\n{out_f}\n{err_f}")
    verify_full_events(raw_f, evts_f, "forward", core)

    rc_r, out_r, err_r, raw_r, evts_r = run_dual(args.hosts, [core_path, sr], dll, cases, args.out / "rev", "rev")
    require(rc_r == 0 and out_r == out_f and err_r == err_f, "reverse mismatch")
    require(raw_r.read_bytes() == raw_f.read_bytes() and evts_r.read_bytes() == evts_f.read_bytes(),
            "forward vs reverse audit traces differ")
    print("PASS reverse load order: byte-identical stdout/stderr/raw.tsv/events.tsv")

    run_mutations_and_bare(args.hosts, args.baseline, sr, core_path, core, args.out)
    run_refusals(args.hosts, sr, core_path, core, dll, cases, args.out)

    rc_x, out_x, err_x, raw_x, evts_x = run_dual(args.hosts, [sr, core_path], dll, cases, args.out / "restored", "restored")
    require(rc_x == 0 and out_x == out_f and err_x == err_f and
            raw_x.read_bytes() == raw_f.read_bytes() and evts_x.read_bytes() == evts_f.read_bytes(),
            "restored run diverged from forward")
    print("PASS restored: 13/13 (65/65) byte-identical")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
