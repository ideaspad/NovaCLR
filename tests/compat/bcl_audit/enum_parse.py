"""Verify System.Enum parsing & inspection via original .NET 10.0.14 CoreLib IL.

python -B tests/compat/bcl_audit/enum_parse.py --hosts HOSTS --runtime FX --out OUT
Optional: --source PATH (defaults to sibling EnumParse.cs), --baseline OLD_HOSTS.
"""
import argparse
from collections import Counter
from contextlib import closing
from pathlib import Path
import subprocess as sp
import sys

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "tools/compat/bcl_audit"))
sys.path.insert(0, str(REPO / "tests/compat/bcl_audit"))

from decimal_cases import CORE, IMAGES, INPUTS, digest
from decimal_scale import capture  # noqa: E402
from external_cases import build  # noqa: E402
from joint_pe import Image  # noqa: E402
from linked_events import parse_events  # noqa: E402

METHODS = (
    "ParseGenericWidths",
    "TryParseGenericWidths",
    "ParseTypeWidths",
    "TryParseTypeWidths",
    "IsDefinedAll",
    "GetNameAll",
    "GetNamesAll",
    "GetValuesAll",
    "GetValuesUnderlyingAll",
    "GetUnderlyingTypeAll",
    "HasFlagAll",
    "ExceptionsAndRecovery",
    "GcRootingAndCache",
)

ALLOWED_IL_INTRINSICS = {
    "System.Runtime.CompilerServices.Unsafe",
    "System.Runtime.InteropServices.MemoryMarshal",
    "System.Runtime.CompilerServices.RuntimeHelpers",
    "System.Runtime.Intrinsics.Vector128",
    "System.Runtime.Intrinsics.Vector256",
    "System.Runtime.Intrinsics.Vector512",
    "System.PackedSpanHelpers",
    "System.Threading.Interlocked",
    "System.Threading.Thread",
    "System.SR",
    "System.Environment",
    "System.AppContext",
    "System.Reflection.CustomAttribute",
    "System.Reflection.PseudoCustomAttribute",
    "System.Collections.Generic.HashSet`1",
    "<PrivateImplementationDetails>",
    "System.Buffers.ArrayPool`1",
}


def require(cond, msg):
    if not cond:
        raise AssertionError(msg)


def compile_and_run(source, out):
    # Use the identical assembly and method bodies for the reference and both native hosts.
    lines = [source.read_text(encoding="utf-8"), "public static class Oracle {",
             "    public static void Main() {"]
    for name in METHODS:
        for value in INPUTS:
            lines.append(f"        Console.WriteLine(Entry.{name}({value}));")
    lines.extend(["    }", "}"])
    dll = build(out / "build", "EnumParse", "\n".join(lines),
                "<Nullable>enable</Nullable><OutputType>Exe</OutputType></PropertyGroup>")
    result = sp.check_output(["dotnet", "exec", "--fx-version", "10.0.14", dll],
                             text=True, timeout=120)
    values = [int(x) for x in result.splitlines()]
    require(len(values) == len(METHODS) * len(INPUTS), "reference row count")
    return dll, {name: values[i*5:(i+1)*5] for i, name in enumerate(METHODS)}


def run_pair(hosts, dll, deps, folder, label, oracle):
    table = folder / f"{label}.tsv"
    table.write_text("".join(f"Entry\t{m}\t" + "\t".join(map(str, oracle[m])) + "\n"
                             for m in METHODS), encoding="ascii")
    raw = folder / f"{label}.raw.tsv"
    managed = folder / f"{label}.managed.tsv"
    reports = []
    for host in ("priority_plain", "bcl_audit_host"):
        args = [hosts / (host + ".exe")]
        for dep in deps:
            args.extend(["--load", dep])
        args.extend([dll, table])
        if host == "bcl_audit_host":
            args.extend([raw, managed])
        run = sp.run(args, capture_output=True, timeout=420)
        log = run.stdout + run.stderr
        (folder / f"{label}.{host}.log").write_bytes(log)
        reports.append((run.returncode, log))
    require(reports[0] == reports[1], f"{label} host mismatch")
    return reports[0][0], reports[0][1], raw, managed


def discover_pe_bindings(core: Image, rows: list[tuple[str, ...]]):
    """Independently PE-verify every same-image virtual dispatch & QCall activation."""
    virtual_calls = set()
    activations = set()
    for fields in rows:
        if len(fields) != 9:
            continue
        row = tuple(fields[:8])
        event = fields[8]
        _, src, caller, site, operand, tgt, tok, name = row
        if event not in ("enter", "return", "unwind"):
            continue
        if src == CORE and tgt == CORE and operand.startswith("06") and operand != tok:
            raw_hex, _ = core.site(caller, site, operand)
            raw = bytes.fromhex(raw_hex)
            decl = core.method(operand)
            impl = core.method(tok)
            if name.endswith("::.ctor") and decl.full_name == "System.RuntimeTypeHandle::CreateInstanceForAnotherGenericParameter":
                require(raw[0] == 0x28 and decl.rva == 0 and (decl.flags & 0x2000 or decl.impl & 0x1000) and impl.ordinary_il(),
                        f"invalid QCall activation {row}")
                activations.add(row[1:])
            else:
                op_byte = raw[6] if raw.startswith(b"\xfe\x16") else raw[0]
                require(op_byte == 0x6F and impl.ordinary_il() and decl.flags & 0x40 and
                        decl.signature == impl.signature and impl.full_name == name and
                        impl.name in (decl.name, f"{decl.owner}.{decl.name}"),
                        f"invalid virtual dispatch {row} raw={raw_hex}")
                virtual_calls.add(row[1:])
    return virtual_calls, activations


def audit_managed(core: Image, client: Image, caller_hash: str,
                  managed_path: Path, raw_path: Path):
    raw_lines = [tuple(l.split("\t")) for l in raw_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    legacy_enum = [r for r in raw_lines if len(r) >= 3 and r[2] == "1009F"]
    require(not legacy_enum, f"unexpected legacy 1009F native EnumOperation traces: {legacy_enum[:5]}")

    m_rows = [tuple(l.split("\t")) for l in managed_path.read_text(encoding="utf-8").splitlines() if l.strip()]
    require(len(m_rows) > 0, "empty managed.tsv")
    virtual_calls, activations = discover_pe_bindings(core, m_rows)
    items = list(parse_events(m_rows, virtual_calls=virtual_calls, activations=activations))
    require(len(items) > 0, "no root frames parsed")

    enum_entries = set()
    string_roots = 0
    root_frames = 0
    managed_calls = 0
    throws = 0
    services = Counter()
    for item in items:
        require(hasattr(item, "events"), f"unexpected legacy 8-col row in managed.tsv: {item}")
        entry, src, caller, site, operand, lib, target, label = item.row
        require(src == caller_hash and lib == CORE, f"unexpected root images: {item.row}")
        body = core.method(target)
        raw, (name, signature, _) = client.site(caller, site, operand)
        require(body.ordinary_il() and body.full_name == label and body.name == name,
                f"unexpected root method: {item.row}")
        if body.owner == "System.String":
            # HashStr in the caller reads returned names through these two accessors.
            require(raw.startswith("6f") and body.name in ("get_Length", "get_Chars") and
                    body.signature.hex() == signature and item.outcome == "return",
                    f"unverified string observer: {item.row}")
            string_roots += 1
        else:
            require(body.owner == "System.Enum", f"unexpected enum method: {item.row}")
            enum_entries.add(entry)
            root_frames += 1
        for ev in item.events():
            if ev.event == "enter":
                managed_calls += 1
                if ev.row != item.row:
                    _, esrc, ecaller, esite, eop, elib, etgt, elabel = ev.row
                    require(esrc == CORE and elib == CORE, f"non-CoreLib child edge: {ev.row}")
                    cm = core.method(etgt)
                    require(cm.ordinary_il() and cm.full_name == elabel, f"non-IL child enter: {ev.row}")
                    if not eop.startswith("04") and not elabel.endswith("::.cctor"):
                        core.site(ecaller, esite, eop)
            elif ev.event == "throw":
                throws += 1
            elif ev.event == "service":
                _, esrc, ecaller, esite, eop, elib, etgt, elabel = ev.row
                require(esrc == CORE and elib == CORE, f"non-CoreLib service: {ev.row}")
                cm = core.method(etgt)
                require(cm.full_name == elabel, f"service name mismatch: {ev.row}")
                # The .NET implementation delegates feature detection to the runtime.
                # Verify the exact, self-recursive stub instead of allowing arbitrary ISA methods.
                feature_probe = (cm.owner.startswith("System.Runtime.Intrinsics.") and
                                 cm.name == "get_IsSupported" and cm.signature == b"\x00\x00\x02" and
                                 cm.code == b"\x28" + int(etgt, 16).to_bytes(4, "little") + b"\x2a")
                is_genuine = (cm.rva == 0) or (cm.owner in ALLOWED_IL_INTRINSICS) or feature_probe
                require(is_genuine, f"non-boundary service intercept detected: {etgt} {elabel} rva={cm.rva:X}")
                core.site(ecaller, esite, eop)
                services[elabel] += 1
    return {
        "enum_entries": enum_entries,
        "string_roots": string_roots,
        "root_frames": root_frames,
        "managed_calls": managed_calls,
        "throws": throws,
        "service_total": sum(services.values()),
        "service_kinds": dict(services.most_common()),
        "virtual_slots": len(virtual_calls),
        "activations": len(activations),
    }


def make_tampered_corelib(core_path: Path, core: Image, dst: Path):
    data = bytearray(core_path.read_bytes())
    # Corrupt the Parse<TEnum>(string) body called by ParseGenericWidths.
    target_rid = None
    for rid in range(1, core.counts[6] + 1):
        m = core.method(f"06{rid:06X}")
        if m.owner == "System.Enum" and m.name == "Parse" and m.ordinary_il() and m.signature.hex() == "1001011e000e":
            target_rid = rid
            break
    require(target_rid is not None, "could not find System.Enum::Parse for tamper test")
    rva = core.row(6, target_rid)[0]
    off = core.offset(rva)
    head = data[off]
    il_start = off + 1 if (head & 3) == 2 else off + 4 * (int.from_bytes(data[off:off+2], "little") >> 12)
    data[il_start] = 0xFF  # illegal IL opcode byte
    dst.write_bytes(data)
    return dst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hosts", type=Path, required=True)
    ap.add_argument("--runtime", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--source", type=Path, default=Path(__file__).with_name("EnumParse.cs"))
    ap.add_argument("--baseline", type=Path, default=None)
    args = ap.parse_args()

    args.out.mkdir(parents=True, exist_ok=False)
    core_path = args.runtime / "System.Private.CoreLib.dll"
    rt_path = args.runtime / "System.Runtime.dll"
    require(digest(core_path) == CORE, "CoreLib SHA-256 mismatch")
    require(digest(rt_path) == IMAGES["System.Runtime.dll"], "System.Runtime SHA-256 mismatch")

    dll, oracle = compile_and_run(args.source, args.out)
    caller_hash = digest(dll)
    hosts = args.hosts
    with closing(Image(core_path, CORE)) as core, closing(Image(dll, caller_hash)) as client:
        for label, deps in (("forward", [rt_path, core_path]), ("reverse", [core_path, rt_path])):
            rc, log, raw, managed = run_pair(hosts, dll, deps, args.out, label, oracle)
            require(rc == 0 and b"sentinel overwritten" not in log, log.decode("utf-8", "replace")[:3500])
            expected = [f"PASS Entry::{m} 5" for m in METHODS]
            expected.append(f"NovaCLR priority methods={len(METHODS)} rows={len(METHODS)*5} exceptions=0")
            require(log.decode("utf-8").splitlines() == expected, f"{label} incomplete replay")
            stats = audit_managed(core, client, caller_hash, managed, raw)
            require(stats["enum_entries"] == {"Entry::" + m for m in METHODS} and stats["string_roots"],
                    f"{label}: missing enum execution or name observers")
            require(stats["root_frames"] and stats["managed_calls"] and stats["throws"],
                    f"{label}: missing managed roots, children or throws")
            print(f"PASS {label} {len(METHODS)*5} rows", stats, flush=True)

        tampered = make_tampered_corelib(core_path, core, args.out / "TamperedCoreLib.dll")
        for label, deps in (("no-core", [rt_path]), ("no-runtime", [core_path]),
                            ("tampered", [rt_path, tampered])):
            actual, traces, frames = capture(hosts, deps, args.out, dll, label,
                                              ["ParseGenericWidths"], oracle)
            require(len(actual) == 5 and all(code == 5 for _, code in actual.values()),
                    f"{label} refusal must return status 5")
            require(not traces and not frames, f"{label} must fail before executing any code")

    if args.baseline:
        rc, log, _, _ = run_pair(args.baseline, dll, [rt_path, core_path], args.out, "baseline", oracle)
        require(rc == 1 and b"status=5" in log, "old hosts must reject unsupported overloads")
    print("PASS enum parsing and inspection")


if __name__ == "__main__":
    main()
