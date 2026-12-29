"""TASK-042/054. System.TimeOnly formatting on original .NET 10.0.14 CoreLib IL.

Usage:
  python -B tests/compat/bcl_audit/time_only_format.py --hosts HOSTS --runtime FX --out OUT
Optional:
  --source PATH      path to TimeOnlyFormatCases.cs (default: sibling file)
  --baseline HOSTS   frozen baseline hosts directory for RED comparison
"""
import argparse
from collections import Counter
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys

INPUTS = (0, 1, -1, -2147483648, 2147483647)
NAMES = (
    "StandardO",
    "StandardR",
    "StandardShortLong",
    "CustomSpecifiers",
    "CustomLiteralsAndEscapes",
    "TryFormatShortBuffers",
    "InvalidFormatsThrow",
    "CustomProvider",
    "ConstrainedInterfaces",
    "LongCustomGrow",
    "GcRootsAndUnwind",
    "Control",
)
BARE_PASS = (
    "StandardO",
    "StandardR",
    "StandardShortLong",
    "CustomSpecifiers",
    "TryFormatShortBuffers",
    "Control",
)
REQUIRED_CORELIB_METHODS = {
    "06002551": "System.TimeSpan::FromTicks",
    "06002505": "System.TimeOnly::ToLongTimeString",
    "06002506": "System.TimeOnly::ToShortTimeString",
    "06002507": "System.TimeOnly::ToString",
    "06002508": "System.TimeOnly::ToString",
    "06002509": "System.TimeOnly::ToString",
    "0600250A": "System.TimeOnly::ToString",
    "0600250B": "System.TimeOnly::TryFormat",
    "0600250C": "System.TimeOnly::TryFormat",
    "0600250D": "System.TimeOnly::TryFormatCore",
    "06002514": "System.TimeOnly+<>c::<ToString>b__90_0",
    "06002515": "System.TimeOnly+<>c::<ToString>b__90_1",
    "060024E5": "System.TimeOnly::ToDateTime",
    "06001394": "System.DateTimeFormat::IsValidCustomTimeOnlyFormat",
    "06001395": "System.DateTimeFormat::TryFormatTimeOnlyO",
    "06001396": "System.DateTimeFormat::TryFormatTimeOnlyR",
    "0600138D": "System.DateTimeFormat::Format",
    "0600138E": "System.DateTimeFormat::Format",
    "0600138F": "System.DateTimeFormat::TryFormat",
    "06001390": "System.DateTimeFormat::TryFormat",
    "0600138C": "System.DateTimeFormat::ExpandStandardFormatToCustomPattern",
    "06001386": "System.DateTimeFormat::FormatCustomized",
    "06001389": "System.DateTimeFormat::FormatFraction",
    "06001387": "System.DateTimeFormat::AppendChar",
    "06001388": "System.DateTimeFormat::AppendString",
    "06001383": "System.DateTimeFormat::ParseQuoteString",
    "0600138B": "System.DateTimeFormat::FormatCustomizedRoundripTimeZone",
    "060013A0": "System.DateTimeFormat::.cctor",
    "06001B08": "System.Number::WriteTwoDigits",
    "06001B0A": "System.Number::WriteDigits",
    "0600249D": "System.ThrowHelper::ThrowFormatException_BadFormatSpecifier",
    "06001310": "System.FormatException::.ctor",
    "060038EF": "System.Globalization.TimeSpanParse::Pow10UpToMaxFractionDigits",
    "060009B0": "System.String::Create",
}
EXPECTED_SR = "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445"
EXPECTED_CORE = "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28"


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


class MiniPE:
    """Minimal ECMA-335 PE metadata reader for surgical CoreLib mutation tests."""

    def __init__(self, data: bytes) -> None:
        self.data = data
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        require(data[pe:pe + 4] == b"PE\0\0", "invalid PE")
        nsec = struct.unpack_from("<H", data, pe + 6)[0]
        opt_sz = struct.unpack_from("<H", data, pe + 20)[0]
        opt = pe + 24
        magic = struct.unpack_from("<H", data, opt)[0]
        dd_off = opt + (112 if magic == 0x20B else 96)
        cli_rva = struct.unpack_from("<I", data, dd_off + 14 * 8)[0]
        self.sections = []
        sec_off = opt + opt_sz
        for i in range(nsec):
            o = sec_off + i * 40
            vsz, vrva, rsz, rptr = struct.unpack_from("<IIII", data, o + 8)
            self.sections.append((vrva, max(vsz, rsz), rptr))
        cli_off = self.rva_to_off(cli_rva)
        md_rva = struct.unpack_from("<I", data, cli_off + 8)[0]
        md_off = self.rva_to_off(md_rva)
        ver_len = struct.unpack_from("<I", data, md_off + 12)[0]
        pos = md_off + 16 + ver_len + 2
        nstreams = struct.unpack_from("<H", data, pos)[0]
        pos += 2
        self.streams = {}
        for _ in range(nstreams):
            soff, ssz = struct.unpack_from("<II", data, pos)
            pos += 8
            end = data.index(b"\0", pos)
            name = data[pos:end].decode("ascii")
            pos = (end + 4) & ~3
            self.streams[name] = (md_off + soff, ssz)
        t_off, _ = self.streams["#~"]
        heap_sizes = data[t_off + 6]
        valid = struct.unpack_from("<Q", data, t_off + 8)[0]
        p = t_off + 24
        self.counts = {}
        for tid in range(64):
            if valid & (1 << tid):
                self.counts[tid] = struct.unpack_from("<I", data, p)[0]
                p += 4
        s_sz = 4 if (heap_sizes & 1) else 2
        g_sz = 4 if (heap_sizes & 2) else 2
        b_sz = 4 if (heap_sizes & 4) else 2

        def idx(tid: int) -> int:
            return 4 if self.counts.get(tid, 0) >= 65536 else 2

        def cidx(tids: tuple[int, ...], bits: int) -> int:
            lim = 1 << (16 - bits)
            return 4 if any(self.counts.get(t, 0) >= lim for t in tids) else 2

        tdor = cidx((2, 1, 27), 2)
        hc = cidx((4, 8, 23), 2)
        hca = cidx((6, 4, 1, 2, 8, 9, 10, 0, 14, 23, 20, 17, 26, 27, 32, 35, 38, 39, 40, 42, 43, 44), 5)
        hfm = cidx((4, 8), 1)
        hds = cidx((2, 6, 32), 2)
        mrp = cidx((2, 1, 26, 6, 27), 3)
        hs = cidx((20, 23), 1)
        mdor = cidx((6, 10), 1)
        mf = cidx((4, 6), 1)
        imp = cidx((38, 35, 39), 2)
        cat = cidx((6, 10), 3)
        rs = cidx((0, 26, 35, 1), 2)
        tomd = cidx((2, 6), 1)

        row_sizes = {
            0: 2 + s_sz + 3 * g_sz,
            1: rs + 2 * s_sz,
            2: 4 + 2 * s_sz + tdor + idx(4) + idx(6),
            4: 2 + s_sz + b_sz,
            6: 4 + 2 + 2 + s_sz + b_sz + idx(8),
            8: 2 + 2 + s_sz,
            9: idx(2) + tdor,
            10: mrp + s_sz + b_sz,
            11: 2 + hc + b_sz,
            12: hca + cat + b_sz,
            13: hfm + b_sz,
            14: 2 + hds + b_sz,
            15: 2 + 4 + idx(2),
            16: 4 + idx(4),
            17: b_sz,
            18: idx(2) + idx(20),
            20: 2 + s_sz + tdor,
            21: idx(2) + idx(23),
            23: 2 + s_sz + b_sz,
            24: 2 + idx(6) + hs,
            25: idx(2) + mdor + mdor,
            26: s_sz,
            27: b_sz,
            28: 2 + mf + s_sz + idx(26),
            29: 4 + idx(4),
            32: 4 + 8 + 4 + b_sz + 2 * s_sz,
            35: 8 + 4 + b_sz + 2 * s_sz + b_sz,
            38: 4 + 4 + 2 * s_sz + imp,
            39: 4 + s_sz + b_sz,
            40: 4 + 4 + s_sz + imp,
            41: idx(2) + idx(2),
            42: 2 + 2 + tomd + s_sz,
            43: mdor + b_sz,
            44: idx(42) + tdor,
        }
        self.s_sz = s_sz
        self.tables = {}
        for tid in range(64):
            if tid in self.counts:
                stride = row_sizes[tid]
                self.tables[tid] = (p, stride, self.counts[tid])
                p += stride * self.counts[tid]

    def rva_to_off(self, rva: int) -> int:
        for vrva, vsz, rptr in self.sections:
            if vrva <= rva < vrva + vsz:
                return rptr + (rva - vrva)
        raise ValueError(f"unmapped RVA {rva:#x}")

    def method_row_off(self, rid: int) -> int:
        base, stride, count = self.tables[6]
        require(1 <= rid <= count, f"bad MethodDef rid {rid}")
        return base + (rid - 1) * stride

    def field_row_off(self, rid: int) -> int:
        base, stride, count = self.tables[4]
        require(1 <= rid <= count, f"bad FieldDef rid {rid}")
        return base + (rid - 1) * stride

    def method_il_range(self, rid: int) -> tuple[int, int]:
        off = self.method_row_off(rid)
        rva = struct.unpack_from("<I", self.data, off)[0]
        pos = self.rva_to_off(rva)
        hdr = self.data[pos]
        if (hdr & 3) == 2:
            return pos + 1, hdr >> 2
        flags, _, sz, _ = struct.unpack_from("<HHII", self.data, pos)
        hsz = ((flags >> 12) & 0xF) * 4
        return pos + hsz, sz


def build_and_oracle(out: Path, source: Path) -> tuple[Path, dict[str, list[int]], Path]:
    proj = out / "proj"
    proj.mkdir(parents=True, exist_ok=True)
    shutil.copy2(source, proj / "TimeOnlyFormatCases.cs")
    (proj / "TimeOnlyFormatCases.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\">\n"
        "  <PropertyGroup>\n"
        "    <OutputType>Exe</OutputType>\n"
        "    <TargetFramework>net10.0</TargetFramework>\n"
        "    <ImplicitUsings>disable</ImplicitUsings>\n"
        "    <Nullable>disable</Nullable>\n"
        "    <Optimize>true</Optimize>\n"
        "  </PropertyGroup>\n"
        "</Project>\n",
        encoding="utf-8",
    )
    (proj / "Program.cs").write_text(
        "using System;\n"
        "using System.Globalization;\n"
        "using System.IO;\n"
        "using System.Linq;\n"
        "using System.Reflection;\n"
        "class Program {\n"
        "    static void Main(string[] args) {\n"
        "        CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;\n"
        "        int[] inputs = { 0, 1, -1, int.MinValue, int.MaxValue };\n"
        f"        string[] names = {{ {', '.join(repr(n).replace(chr(39), chr(34)) for n in NAMES)} }};\n"
        "        using var sw = new StreamWriter(args[0]);\n"
        "        foreach (var name in names) {\n"
        "            var m = typeof(Entry).GetMethod(name, BindingFlags.Public | BindingFlags.Static);\n"
        "            var vals = inputs.Select(x => (int)m.Invoke(null, new object[] { x })).ToArray();\n"
        "            sw.WriteLine($\"Entry\\t{name}\\t{string.Join(\"\\t\", vals)}\");\n"
        "        }\n"
        "    }\n"
        "}\n",
        encoding="utf-8",
    )
    res = subprocess.run(
        ["dotnet", "build", str(proj / "TimeOnlyFormatCases.csproj"), "-c", "Release", "--nologo"],
        capture_output=True, text=True, timeout=180,
    )
    require(res.returncode == 0, f"dotnet build failed:\n{res.stdout}\n{res.stderr}")
    dll = proj / "bin" / "Release" / "net10.0" / "TimeOnlyFormatCases.dll"
    t1 = out / "cases_t1.tsv"
    t0 = out / "cases_t0.tsv"
    for tiered, dst in (("1", t1), ("0", t0)):
        env = os.environ.copy()
        env["DOTNET_TieredCompilation"] = tiered
        r = subprocess.run(["dotnet", str(dll), str(dst)], env=env, capture_output=True, text=True, timeout=120)
        require(r.returncode == 0, f"oracle tiered={tiered} failed:\n{r.stdout}\n{r.stderr}")
    require(t1.read_bytes() == t0.read_bytes(), "oracle tiered=1 vs tiered=0 mismatch")
    oracle: dict[str, list[int]] = {}
    for line in t1.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        parts = line.split("\t")
        oracle[parts[1]] = [int(v) for v in parts[2:]]
    require(tuple(oracle.keys()) == NAMES, "oracle entry names mismatch")
    return dll, oracle, t1


def write_subset_cases(path: Path, oracle: dict[str, list[int]], names: tuple[str, ...]) -> Path:
    lines = [f"Entry\t{n}\t" + "\t".join(str(v) for v in oracle[n]) for n in names]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def run_dual(hosts: Path, deps: list[Path], dll: Path, cases: Path, out_dir: Path, label: str):
    out_dir.mkdir(parents=True, exist_ok=True)
    load_args: list[str] = []
    for d in deps:
        load_args.extend(["--load", str(d)])
    raw = out_dir / f"{label}_raw.tsv"
    evts = out_dir / f"{label}_events.tsv"
    for p in (raw, evts):
        p.unlink(missing_ok=True)
    results = {}
    for host in ("priority_plain", "bcl_audit_host"):
        extra = [str(raw), str(evts)] if host == "bcl_audit_host" else []
        r = subprocess.run(
            [str(hosts / f"{host}.exe"), *load_args, str(dll), str(cases), *extra],
            capture_output=True, text=True, timeout=240,
        )
        results[host] = (r.returncode, r.stdout, r.stderr)
        (out_dir / f"{label}_{host}.log").write_text(r.stdout + "\n---STDERR---\n" + r.stderr, encoding="utf-8")
    rc_p, out_p, err_p = results["priority_plain"]
    rc_a, out_a, err_a = results["bcl_audit_host"]
    require(rc_p == rc_a and out_p == out_a and err_p == err_a,
            f"{label}: dual-host mismatch plain=({rc_p}) vs audit=({rc_a})\nPLAIN:\n{out_p}\n{err_p}\nAUDIT:\n{out_a}\n{err_a}")
    trace = [l.split("\t") for l in raw.read_text(encoding="utf-8").splitlines() if l.strip()] if raw.exists() else []
    managed = [l.split("\t") for l in evts.read_text(encoding="utf-8").splitlines() if l.strip()] if evts.exists() else []
    return rc_p, out_p, err_p, trace, managed


def verify_managed_audit(trace: list[list[str]], managed: list[list[str]]) -> tuple[int, int, int, int]:
    d9 = sum(1 for r in trace if len(r) >= 3 and r[2] == "100D9")
    require(d9 == 0, f"expected 0 legacy 100D9 dispatches, got {d9}")
    counts = Counter(r[8] for r in managed if len(r) >= 9)
    enters = counts["enter"]
    returns = counts["return"]
    unwinds = counts["unwind"]
    throws = counts["throw"]
    require(enters > 0 and enters == returns + unwinds,
            f"unbalanced audit events: enter={enters} return={returns} unwind={unwinds}")
    require(throws > 0 and unwinds > 0, f"expected FormatException throws/unwinds, got throws={throws} unwinds={unwinds}")

    seen_tokens: dict[str, set[str]] = {}
    vlb_grow = 0
    for r in managed:
        if len(r) >= 9 and r[8] == "enter":
            seen_tokens.setdefault(r[6], set()).add(r[7])
            if "ValueListBuilder`1::Grow" in r[7]:
                vlb_grow += 1
    for tok, full_name in REQUIRED_CORELIB_METHODS.items():
        require(tok in seen_tokens and full_name in seen_tokens[tok],
                f"missing required CoreLib IL execution for {tok} {full_name}")
    require(vlb_grow > 0, "expected ValueListBuilder<T>::Grow execution in LongCustomGrow")
    return enters, returns, unwinds, throws


def verify_bare(hosts: Path, source: Path, dll: Path, oracle: dict[str, list[int]], out: Path) -> None:
    # TimeSpan.FromTicks is an IL-only factory (see typed_bind/Interval). A
    # missing CoreLib must fail at binding, including for untaken Pick branches.
    cases = write_subset_cases(out / "cases_bare.tsv", oracle, BARE_PASS)
    rc, stdout, stderr, raw, managed = run_dual(hosts, [], dll, cases, out / "bare_factory", "factory")
    failed = [line for line in stderr.splitlines() if line.startswith("Entry::")]
    expected = [
        f"Entry::{name} input={value} expected={result} actual=-2147483648 status=5"
        for name in BARE_PASS if name != "Control"
        for value, result in zip(INPUTS, oracle[name], strict=True)
    ]
    require(rc == 1 and failed == expected and "PASS Entry::Control 5" in stdout and not raw and not managed,
            f"bare factory refusal or recovery failed: rc={rc}\n{stdout}\n{stderr}")
    print(f"PASS bare FromTicks: {len(expected)} refused, zero events, Control 5/5")

    # Exercise the same formatting cases through the standalone Int64
    # constructor. Keep the original linked caller and its oracle unchanged.
    ctor_dir = out / "standalone"
    ctor_dir.mkdir(parents=True, exist_ok=True)
    ctor_source = ctor_dir / "TimeOnlyFormatCases.cs"
    content = source.read_text(encoding="utf-8")
    require("TimeSpan.FromTicks(" in content, "missing TimeSpan factory exercise")
    ctor_source.write_text(content.replace("TimeSpan.FromTicks(", "new TimeSpan("), encoding="utf-8")
    ctor_dll, ctor_oracle, _ = build_and_oracle(ctor_dir, ctor_source)
    require(ctor_oracle == oracle, "standalone constructor changed reference results")
    rc, stdout, stderr, _, managed = run_dual(hosts, [], ctor_dll, cases, out / "bare", "bare")
    require(rc == 0 and not stderr.strip() and not managed and
            all(f"PASS Entry::{name} {len(INPUTS)}" in stdout.splitlines() for name in BARE_PASS),
            f"bare-load parity failed rc={rc} mg={len(managed)}:\n{stdout}\n{stderr}")
    print(f"PASS bare-load standalone parity: {len(BARE_PASS)}/{len(BARE_PASS)} entries "
          f"({len(BARE_PASS) * len(INPUTS)} rows), 0 managed audit events")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--source", type=Path, default=Path(__file__).with_name("TimeOnlyFormatCases.cs"))
    ap.add_argument("--baseline", type=Path, default=None)
    args = ap.parse_args()

    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    sr = args.runtime / "System.Runtime.dll"
    core = args.runtime / "System.Private.CoreLib.dll"
    require(sr.exists() and core.exists(), "missing framework images")
    require(sha256_file(sr) == EXPECTED_SR, f"unexpected System.Runtime.dll hash: {sha256_file(sr)}")
    require(sha256_file(core) == EXPECTED_CORE, f"unexpected CoreLib hash: {sha256_file(core)}")

    dll, oracle, all_cases = build_and_oracle(out, args.source)
    print(f"ORACLE PASS: 12 entries / 60 rows, tiered=1 == tiered=0, dll_sha256={sha256_file(dll)}")

    # Optional frozen baseline RED check
    if args.baseline:
        rc_b, out_b, _, trace_b, _ = run_dual(args.baseline, [sr, core], dll, all_cases, out / "baseline", "baseline")
        d9_b = sum(1 for r in trace_b if len(r) >= 3 and r[2] == "100D9")
        require(rc_b != 0 and d9_b > 0, f"expected baseline RED failure with 100D9 > 0, got rc={rc_b} 100D9={d9_b}")
        print(f"BASELINE RED VERIFIED: rc={rc_b} legacy_100D9={d9_b}")

    # 1. Forward linked dual-host
    rc_f, out_f, err_f, trace_f, managed_f = run_dual(args.hosts, [sr, core], dll, all_cases, out / "forward", "forward")
    require(rc_f == 0 and not err_f.strip(), f"forward linked failed rc={rc_f}:\n{out_f}\n{err_f}")
    enters, returns, unwinds, throws = verify_managed_audit(trace_f, managed_f)
    print(f"PASS forward dual-host: 12/12 entries (60/60 rows), 100D9=0, enter={enters} return={returns} unwind={unwinds} throw={throws}")

    # 2. Reverse framework load order
    rc_r, out_r, err_r, trace_r, managed_r = run_dual(args.hosts, [core, sr], dll, all_cases, out / "reverse", "reverse")
    require(rc_r == 0 and out_r == out_f and err_r == err_f, "reverse load order output mismatch")
    require(trace_r == trace_f and managed_r == managed_f, "reverse load order trace/audit mismatch")
    print("PASS reverse load order dual-host: byte-identical stdout/trace/audit")

    # 3. Mutated CoreLib positive controls (prove genuine CoreLib IL execution)
    # Use a minimal probe without String.op_Equality (which pins exact CoreLib SHA-256).
    core_bytes = core.read_bytes()
    pe = MiniPE(core_bytes)
    mut_dir = out / "mutations"
    mut_dir.mkdir(parents=True, exist_ok=True)
    probe_proj = mut_dir / "probe_proj"
    probe_proj.mkdir(parents=True, exist_ok=True)
    (probe_proj / "MutProbe.csproj").write_text(
        "<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><OutputType>Library</OutputType>"
        "<TargetFramework>net10.0</TargetFramework><ImplicitUsings>disable</ImplicitUsings>"
        "<Optimize>true</Optimize></PropertyGroup></Project>\n",
        encoding="utf-8",
    )
    (probe_proj / "MutProbe.cs").write_text(
        "using System;\n"
        "public static class Entry {\n"
        "    public static int ProbeO(int x) { var s = TimeOnly.MinValue.ToString(\"O\"); return s[2] * 1000 + s[5] * 10 + s.Length + (x & 1); }\n"
        "    public static int ProbeR(int x) { var s = TimeOnly.MinValue.ToString(\"R\"); return s[2] * 1000 + s[5] * 10 + s.Length + (x & 1); }\n"
        "}\n",
        encoding="utf-8",
    )
    rp = subprocess.run(["dotnet", "build", str(probe_proj / "MutProbe.csproj"), "-c", "Release", "--nologo"],
                        capture_output=True, text=True, timeout=180)
    require(rp.returncode == 0, f"MutProbe build failed:\n{rp.stdout}\n{rp.stderr}")
    probe_dll = probe_proj / "bin" / "Release" / "net10.0" / "MutProbe.dll"
    # Official expected values: ':'=58 -> O: 58596+(x&1), R: 58588+(x&1)
    cases_probe = mut_dir / "cases_probe.tsv"
    cases_probe.write_text(
        "Entry\tProbeO\t" + "\t".join(str(58596 + (x & 1)) for x in INPUTS) + "\n"
        "Entry\tProbeR\t" + "\t".join(str(58588 + (x & 1)) for x in INPUTS) + "\n",
        encoding="utf-8",
    )
    rc_po, out_po, err_po, _, _ = run_dual(args.hosts, [sr, core], probe_dll, cases_probe, mut_dir, "probe_official")
    require(rc_po == 0 and not err_po.strip(), f"official MutProbe failed:\n{out_po}\n{err_po}")

    # 3a. Mutate ':' (0x1F 0x3A) -> '-' (0x1F 0x2D, 45) inside DateTimeFormat::TryFormatTimeOnlyO (06001395)
    il_o, sz_o = pe.method_il_range(0x1395)
    body_o = core_bytes[il_o:il_o + sz_o]
    pat_colon = b"\x1f\x3a"
    require(body_o.count(pat_colon) == 2, f"unexpected ':' count in 06001395: {body_o.count(pat_colon)}")
    pos_o = il_o + body_o.index(pat_colon)
    mut_o = mut_dir / "core_mut_O.dll"
    mut_o.write_bytes(core_bytes[:pos_o] + b"\x1f\x2d" + core_bytes[pos_o + 2:])
    rc_mo, out_mo, err_mo, _, _ = run_dual(args.hosts, [sr, mut_o], probe_dll, cases_probe, mut_dir, "mut_O")
    require(rc_mo != 0 and "PASS Entry::ProbeR 5" in out_mo and "Entry::ProbeO input=0 expected=58596 actual=45596 status=0" in err_mo,
            f"mut_O did not produce expected observable IL change:\n{out_mo}\n{err_mo}")
    mut_o.unlink()
    print("PASS mutated CoreLib positive control #1 (06001395 TryFormatTimeOnlyO ':' -> '-'): ProbeO 58596->45596, ProbeR PASS")

    # 3b. Mutate ':' (0x1F 0x3A) -> '.' (0x1F 0x2E, 46) inside DateTimeFormat::TryFormatTimeOnlyR (06001396)
    il_r, sz_r = pe.method_il_range(0x1396)
    body_r = core_bytes[il_r:il_r + sz_r]
    require(body_r.count(pat_colon) == 2, f"unexpected ':' count in 06001396: {body_r.count(pat_colon)}")
    pos_r = il_r + body_r.index(pat_colon)
    mut_r = mut_dir / "core_mut_R.dll"
    mut_r.write_bytes(core_bytes[:pos_r] + b"\x1f\x2e" + core_bytes[pos_r + 2:])
    rc_mr, out_mr, err_mr, _, _ = run_dual(args.hosts, [sr, mut_r], probe_dll, cases_probe, mut_dir, "mut_R")
    require(rc_mr != 0 and "PASS Entry::ProbeO 5" in out_mr and "Entry::ProbeR input=0 expected=58588 actual=46588 status=0" in err_mr,
            f"mut_R did not produce expected observable IL change:\n{out_mr}\n{err_mr}")
    mut_r.unlink()
    print("PASS mutated CoreLib positive control #2 (06001396 TryFormatTimeOnlyR ':' -> '.'): ProbeR 58588->46588, ProbeO PASS")

    # 4. Pre-execution refusals + same-context recovery (status=5, sentinel -2147483648, 0 formatting events, Control PASS)
    ref_cases = write_subset_cases(mut_dir / "cases_refusal.tsv", oracle, ("StandardO", "ConstrainedInterfaces", "Control"))

    def check_refusal(label: str, deps: list[Path]) -> None:
        rc, out_s, err_s, tr, mg = run_dual(args.hosts, deps, dll, ref_cases, out / "refusals", label)
        require(rc != 0, f"refusal {label} unexpectedly passed")
        require("PASS Entry::Control 5" in out_s, f"refusal {label} failed same-context Control recovery:\n{out_s}\n{err_s}")
        for entry in ("StandardO", "ConstrainedInterfaces"):
            for x in INPUTS:
                needle = f"Entry::{entry} input={x} expected={oracle[entry][INPUTS.index(x)]} actual=-2147483648 status=5"
                require(needle in err_s, f"refusal {label} missing expected line: {needle}\nSTDERR:\n{err_s}")
        fmt_evts = [r for r in mg if len(r) >= 9 and r[6] in REQUIRED_CORELIB_METHODS]
        require(not fmt_evts, f"refusal {label} leaked {len(fmt_evts)} TimeOnly formatting audit events")
        d9_r = sum(1 for r in tr if len(r) >= 3 and r[2] == "100D9")
        require(d9_r == 0, f"refusal {label} fell back to native 100D9 ({d9_r})")
        print(f"PASS refusal + same-context recovery: {label}")

    check_refusal("missing_corelib", [sr])
    check_refusal("missing_facade", [core])
    check_refusal("duplicate_corelib", [sr, core, core])

    # Tamper TimeOnly._ticks FieldDef (040006CF) Name index -> adjacent valid FieldDef's Name (040006CE)
    f_off = pe.field_row_off(0x06CF)
    adj_off = pe.field_row_off(0x06CE)
    adj_name = core_bytes[adj_off + 2:adj_off + 2 + pe.s_sz]
    require(adj_name != core_bytes[f_off + 2:f_off + 2 + pe.s_sz], "adjacent field has same name")
    bad_field = mut_dir / "core_bad_ticks.dll"
    bad_field.write_bytes(core_bytes[:f_off + 2] + adj_name + core_bytes[f_off + 2 + pe.s_sz:])
    try:
        check_refusal("tampered_ticks_field", [sr, bad_field])
    finally:
        bad_field.unlink(missing_ok=True)

    # Tamper TimeOnly.ToString(string, IFormatProvider) (0600250A) visibility public(6) -> private(1)
    m_off = pe.method_row_off(0x250A)
    orig_flags = struct.unpack_from("<H", core_bytes, m_off + 6)[0]
    require((orig_flags & 7) == 6, f"unexpected 0600250A flags {orig_flags:#x}")
    new_flags = (orig_flags & ~7) | 1
    bad_vis = mut_dir / "core_bad_vis.dll"
    bad_vis.write_bytes(core_bytes[:m_off + 6] + struct.pack("<H", new_flags) + core_bytes[m_off + 8:])
    try:
        check_refusal("tampered_visibility", [sr, bad_vis])
    finally:
        bad_vis.unlink(missing_ok=True)

    # Tamper IL inside TryFormatTimeOnlyO (06001395): inject unsupported opcode 0xA8 (invalid/unsupported) at IL_000E (ldc.i4.0)
    bad_il = mut_dir / "core_bad_il.dll"
    require(core_bytes[il_o + 0x0E] == 0x16, f"unexpected opcode at 06001395 IL_000E: {core_bytes[il_o + 0x0E]:#x}")
    bad_il.write_bytes(core_bytes[:il_o + 0x0E] + b"\xde" + core_bytes[il_o + 0x0E + 1:])
    try:
        check_refusal("tampered_il_opcode", [sr, bad_il])
    finally:
        bad_il.unlink(missing_ok=True)

    # 5. Bare-load standalone parity (no --load flags)
    verify_bare(args.hosts, args.source, dll, oracle, out)

    # Verify original framework images untouched
    require(sha256_file(sr) == EXPECTED_SR and sha256_file(core) == EXPECTED_CORE, "framework image modified")
    print("ALL TIMEONLY FORMATTING AUDIT CHECKS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
