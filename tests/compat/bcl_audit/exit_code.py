"""Windows x64 ExitCode InternalCall and guest context checks for .NET 10.0.14.

python -B exit_code.py --hosts HOSTS --runtime FX --context exit_context.exe
                       --source ExitAccess.cs --out NEW [--baseline OLD_HOSTS]
Build exit_context.c against the same static library as priority_plain.
The archived probe Main methods are not run. Nonzero status retains the evidence.
"""
import argparse
from contextlib import closing
import ctypes
import importlib.util
import json
from pathlib import Path
import subprocess
import sys

from decimal_cases import CORE, INPUTS
from icall_cases import DEFS, PROJECT_EXE, build, digest
from migration import ROOT, require
from scalar_cases import framework

sys.path.insert(0, str(ROOT / "tools/compat/bcl_audit"))
from joint_pe import Image

HERE = Path(__file__).resolve().parent
ORDER = ("Read", "Set", "Exchange", "Read", "Nested", "Read", "Sign", "Caught", "Read", "Reset", "Read")
GET, SET = "0600054B", "0600054C"
HOSTS = ("priority_plain.exe", "bcl_audit_host.exe")


def child(out, tag, command, status):
    # Do not inherit application environment variables in either probe child.
    directory = ctypes.create_unicode_buffer(32768)
    length = ctypes.windll.kernel32.GetWindowsDirectoryW(directory, len(directory))
    require(0 < length < len(directory), "Windows bootstrap directory")
    proc = subprocess.run(command, cwd=out, env={"SystemRoot": directory.value},
                          timeout=180, capture_output=True)
    (out / (tag + ".out")).write_bytes(proc.stdout)
    (out / (tag + ".err")).write_bytes(proc.stderr)
    require(proc.returncode == status, f"{tag} returned {proc.returncode}, expected {status}")
    return proc.stdout, proc.stderr


def archived_callers(out):
    # Rebuild precisely the two callers that established the original binding failures.
    probe = ROOT / "tests/compat/exitcode_binding/verify.py"
    spec = importlib.util.spec_from_file_location("exitcode_binding", probe)
    helpers = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helpers)
    lines = (helpers.EVIDENCE / "icall-inputs.sha256").read_text(encoding="ascii").splitlines()
    pins = {name: sha for sha, name in (row.split() for row in lines)}
    files = [helpers.build_caller(out, i)[0] for i in range(2)]
    require(all(digest(f) == pins[f.relative_to(out).as_posix()] for f in files), "archived callers")
    return files


def service_opcode(name="LinkedExitCode"):
    # A retired entry can leave an explicit gap in the dispatch numbering.
    source = (HERE.parents[2] / "src/vm/typed/plan.h").read_text(encoding="utf-8")
    body = source.split("enum class Builtin : uint16_t {")[1].split("};")[0]
    body = "\n".join(line.split("//", 1)[0] for line in body.splitlines())
    value = 0
    for item in body.split(","):
        if not item.strip():
            continue
        label, assigned, number = item.partition("=")
        require(label.strip().isidentifier(), "review builtin numbering")
        if assigned:
            value = int(number.strip(), 0)
        if label.strip() == name:
            return f"{0x10000 + value:05X}"
        value += 1
    raise ValueError("missing builtin " + name)


def check_events(caller, rows, raw, managed):
    services = {GET: 0, SET: 0}
    op = service_opcode()
    expected = []
    with closing(Image(caller, digest(caller))) as image:
        for i, row in enumerate(raw):
            name, site, opcode, operand, entry, token = row
            if opcode == "20000":
                # Linked dispatch labels the callee and preserves the caller token.
                require(i > 0 and (name, operand) == ("System.Math::Sign", "0600068C")
                        and raw[i - 1] == ["Entry::Sign", site, "28", "0A00000F", entry, token]
                        and entry == "Entry::Sign", "unexpected linked dispatch")
                continue
            require(image.method(token).full_name == name, "wrong caller")
            if opcode == op:
                require(i > 0 and operand in services and raw[i - 1][2] == "28", "unexpected service")
                previous = raw[i - 1]
                require(row[:2] + row[4:] == previous[:2] + previous[4:], "wrong service site")
                _, actual = image.site(token, site, previous[3])
                _, method, sig = DEFS[operand]
                require(actual == (method, sig, ""), "wrong accessor signature")
                services[operand] += 1
            elif opcode == "28" and operand.startswith("0A"):
                _, resolved = image.site(token, site, operand)
                if resolved[0] in ("get_ExitCode", "set_ExitCode"):
                    require(i + 1 < len(raw) and raw[i + 1][2] == op, "missing InternalCall")
                elif resolved[0] == "Sign":
                    require(i + 1 < len(raw) and raw[i + 1][2] == "20000", "missing linked dispatch")
                    expected.append([entry, image.sha, token, site, operand, CORE,
                                     "0600068C", "System.Math::Sign"])
    require(managed == expected, "only Math.Sign should produce a managed return")
    if len(rows) == 1:
        name = rows[0][1]
        token, operand = {"ExitRead": ("06000001", "0A00000E"), "State": ("06000004", "0A000011")}[name]
        owner = "Entry::" + name
        sequence = [("IL_0000", "28", "0A00000D"), ("IL_0000", "10084", "2000001F"),
                    ("IL_0009", "28", operand), ("IL_0009", op, GET)]
        require(raw == [[owner, *site, owner, token] for site in sequence] * len(INPUTS),
                "archived caller resolution")
    else:
        require(services == {GET: 65, SET: 30} and len(managed) == 5, "service or return count")
        require(sum(r[0] == "Entry::Combine" and r[4] == "Entry::Nested" and r[2] == op
                    for r in raw) == 15, "nested helper")


def exercise(out, tag, hosts, images, caller, rows, reject=False):
    table = out / (tag + ".tsv")
    table.write_text("".join("\t".join(row) + "\n" for row in rows), encoding="ascii")
    load = [value for path in images for value in ("--load", path)]
    traces = [out / (tag + suffix) for suffix in ("-dispatch.tsv", "-managed.tsv")]
    plain, audit = [child(out, tag + "-" + host, [hosts / host, *load, caller, table,
                         *(traces if i else [])], int(reject)) for i, host in enumerate(HOSTS)]
    require(plain == audit, tag + " host mismatch")
    output, errors = plain
    count = len(rows) * len(INPUTS)
    total = f"NovaCLR priority methods={len(rows)} rows={count} exceptions=0"
    passed = [f"PASS Entry::{row[1]} {len(INPUTS)}" for row in rows] if not reject else []
    require(output.decode().splitlines() == [*passed, total], tag + " incomplete execution")
    raw, managed = [[line.split("\t") for line in p.read_text(encoding="utf-8").splitlines()] for p in traces]
    if reject:
        actual = errors.decode().splitlines()
        expected = []
        for _, method, *values in rows:
            for x, value in zip(INPUTS, values, strict=True):
                sentinel = 2147483647 if value == "-2147483648" else -2147483648
                expected.append(f"Entry::{method} input={x} expected={value} actual={sentinel} status=5")
        require(not raw and not managed and len(actual) == count * 2 and actual[::2] == expected,
                tag + " refusal or output sentinel")
        if rows[0][1] in ("ExitRead", "State"):
            require(all(" IL_0009: unbound external method " in line for line in actual[1::2]),
                    tag + " wrong first failure")
    else:
        require(not errors, tag + " diagnostics")
        check_events(caller, rows, raw, managed)
    print(tag, count, "refused" if reject else "matched", flush=True)
    return raw, managed


def changed_image(path, out):
    # Alter only the COFF timestamp. Keep all identities, signatures and IL intact.
    data = bytearray(path.read_bytes())
    data[int.from_bytes(data[60:64], "little") + 8] ^= 1
    copy = out / path.name
    copy.write_bytes(data)
    return copy


def changed_signatures(path, out):
    data = bytearray(path.read_bytes())
    with closing(Image(path, digest(path))) as image:
        targets = {"get_ExitCode", "set_ExitCode"}
        for row in range(1, image.counts[10] + 1):
            _, index, sig = image.row(10, row)
            name = image.string(index)
            if name in targets:
                offset = image.streams["#Blob"][0] + sig
                require(data[offset] == len(image.blob(sig)) and image.blob(sig)[-1] == 8, "Int32 slot")
                data[offset + data[offset]] = 2  # Boolean has the same I4 evaluation stack category.
                targets.remove(name)
        require(not targets, "missing accessor")
    copy = out / path.name
    copy.write_bytes(data)
    return copy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("hosts", "runtime", "context", "out"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--source", type=Path, default=HERE / "ExitAccess.cs")
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    hosts, runtime, context = args.hosts.resolve(), args.runtime.resolve(), args.context.resolve()
    out = args.out.resolve()
    out.mkdir(parents=True)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    images = framework(runtime)
    facade, core = images
    with closing(Image(core, CORE)) as image:
        for token in (GET, SET):
            method = image.method(token)
            require((method.owner, method.name, method.signature.hex()) == DEFS[token]
                    and (method.impl, method.flags, method.rva) == (0x1000, 0x896, 0), "InternalCall definition")
    caller = build(out / "app", "ExitAccess", args.source.read_text(encoding="utf-8-sig"), PROJECT_EXE)
    others = archived_callers(out)
    files = [caller, *others, *images, context, *(hosts / name for name in HOSTS)]
    hashes = {path: digest(path) for path in files}
    oracle = [runtime.parents[2] / "dotnet.exe", "exec", "--fx-version", "10.0.14", caller]
    require(child(out, "natural-result", [*oracle, "--child-result"], 23) == (b"", b""), "child result")
    data, errors = child(out, "oracle", [*oracle, "--reference"], 0)
    rows = [line.split("\t") for line in data.decode().splitlines()]
    require(not errors and tuple(row[1] for row in rows) == ORDER and
            all(row[0] == "Entry" and len(row) == 7 for row in rows), "reference scope")
    if args.baseline:
        exercise(out, "before", args.baseline.resolve(), images, caller, rows, True)
    forward = exercise(out, "linked", hosts, images, caller, rows)
    require(child(out, "unguarded", [context], 77) == (b"", b""), "missing launch guard")
    message, errors = child(out, "context", [context, "--isolated-guest", caller, *images, *others], 0)
    require(not errors and message.decode().splitlines() ==
            ["PASS linked reads, side effects, batch publication, teardown and host isolation"], "context")
    for old, name in zip(others, ("ExitRead", "State"), strict=True):
        lookup = [["Entry", name, *rows[0][2:]]]
        if args.baseline:
            exercise(out, "before-" + name, args.baseline.resolve(), images, old, lookup, True)
        exercise(out, name, hosts, images, old, lookup)
        exercise(out, "reverse-" + name, hosts, images[::-1], old, lookup)
    for tag, deps, app in (("none", [], caller), ("facade", [facade], caller), ("core", [core], caller),
                           ("duplicate-core", [*images, core], caller), ("duplicate-facade", [*images, facade], caller),
                           ("wrong-core", [facade, changed_image(core, out)], caller),
                           ("wrong-facade", [changed_image(facade, out), core], caller),
                           ("wrong-signatures", images, changed_signatures(caller, out))):
        exercise(out, tag, hosts, deps, app, rows[:2], True)
    require(exercise(out, "reverse", hosts, images[::-1], caller, rows) == forward, "load order")
    require(all(digest(p) == sha for p, sha in hashes.items()), "input drift")
    (out / "inputs.json").write_text(json.dumps({p.name: sha for p, sha in hashes.items()},
                                     sort_keys=True, indent=2) + "\n", encoding="ascii")
    print("PASS ExitCode service and host isolation")


if __name__ == "__main__":
    main()
