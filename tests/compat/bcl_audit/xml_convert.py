"""TASK-047. Compare XmlConvert scalar results and their actual managed call edges.

python -B tests/compat/bcl_audit/xml_convert.py --hosts NEW --runtime FX --out NEW_DIR [--before OLD]
NEW and OLD contain priority_plain.exe and bcl_audit_host.exe. FX is a Windows
x64 shared/Microsoft.NETCore.App/10.0.14 folder with the matching pack and SDK
10.0.403 installed in the same dotnet root. The reference uses a separate process.
A missing input, compiler failure, mismatched event or wrong status exits nonzero.
"""
import argparse
from hashlib import sha256
from pathlib import Path
import subprocess

RUNTIME = "System.Runtime.dll"
CORE = "System.Private.CoreLib.dll"
FACADE = "System.Xml.ReaderWriter.dll"
PRIVATE = "System.Private.Xml.dll"
IMAGES = {
    RUNTIME: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    CORE: "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    FACADE: "496dc55783342234033fe7162f618938691f25dd818633cdd386dba6e4e1c271",
    PRIVATE: "3467185933c682c10a67eb6b4eb78df5a1debc63d4def7708d23db9fb79780fc",
}
PAIR = ("06000B89", "IsXmlSurrogatePair")
BOOLEAN = ("06000B8C", "ToString")
TARGETS = {"High": PAIR, "Low": PAIR, "Order": PAIR,
           "BooleanText": BOOLEAN, "BooleanIdentity": BOOLEAN,
           "Data": ("06000B88", "IsXmlChar"), "Tail": ("06000B88", "IsXmlChar"),
           "Space": ("06000B8B", "IsWhitespaceChar"), "Start": ("06000B86", "IsStartNCNameChar"),
           "Name": ("06000B87", "IsNCNameChar"), "PublicId": ("06000B8A", "IsPublicIdChar")}
HELPERS = {
    "IsXmlChar": ("06000B54", "IsCharData", "00030000"),
    "IsWhitespaceChar": ("06000B50", "IsWhiteSpace", "00030001"),
    "IsPublicIdChar": ("06000B55", "IsPubidChar", "00030002"),
    "IsStartNCNameChar": ("06000B52", "IsStartNCNameSingleChar", "00030003"),
    "IsNCNameChar": ("06000B51", "IsNCNameSingleChar", "00030004"),
}
INPUTS = (0, 1, -1, -2147483648, 2147483647)
COMBINED = ("Data", "Space", "Name", "Start")


def require(value, detail):
    if not value:
        raise RuntimeError(detail)


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def prepare(runtime, out):
    for name, expected in IMAGES.items():
        require(digest(runtime / name) == expected, f"unexpected {name}")
    root = runtime.parents[2]
    dotnet = root / "dotnet.exe"
    csc = root / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    pack = root / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    source = Path(__file__).resolve().with_name("XmlConvertProbe.cs.in")
    caller = out / "XmlConvertProbe.dll"
    command = [dotnet, csc, "/nologo", "/langversion:14", "/optimize+", "/target:exe",
               "/deterministic+", "/out:" + str(caller)]
    command += ["/r:" + str(pack / file) for file in (RUNTIME, FACADE, "System.Console.dll")]
    subprocess.run([*command, source], cwd=out, timeout=120, check=True)
    caller.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}', encoding="ascii")
    oracle = subprocess.run([dotnet, caller], cwd=out, capture_output=True, timeout=90, check=True)
    (out / "reference.tsv").write_bytes(oracle.stdout)
    (out / "sites.tsv").write_bytes(oracle.stderr)
    location, *observed = oracle.stderr.decode("utf-8").splitlines()
    require(digest(Path(location)) == IMAGES[PRIVATE], "different XmlConvert assembly")
    sites = {}
    for row in observed:
        name, method, il, raw, definition, member = row.split("\t")
        require(name not in sites and TARGETS[name] == (definition, member), row)
        sites[name] = [method, il, raw]
    require(sites.keys() == TARGETS.keys(), "incomplete MemberRef inventory")
    values = {}
    for row in oracle.stdout.decode("ascii").splitlines():
        owner, name, *answers = row.split("\t")
        require(owner == "Entry" and len(answers) == len(INPUTS) and name not in values, row)
        values[name] = list(map(int, answers))
    require(tuple(values) == (*sites, "Combined"), "reference inventory")
    require(values["BooleanIdentity"] == [1] * 5, "reference literal identity")
    return caller, sites


def character_events(key, definition, member, x):
    xml, core = IMAGES[PRIVATE], IMAGES[CORE]
    helper, method, _ = HELPERS[member]
    owner = "System.Xml.XmlCharType::"
    outer = [key, xml, definition, "IL_0001", helper, xml, helper, owner + method]
    yield outer + ["enter"]
    if member == "IsPublicIdChar":
        if x in (0, 1, -1):
            chars = [key, xml, helper, "IL_0010", "0A00000B", core, "060009E1", "System.String::get_Chars"]
            yield chars + ["enter"]
            yield chars + ["return"]
    else:
        reader = [key, xml, helper, "IL_0001", "06000B67", xml, "06000B67", owner + "GetCharProperties"]
        table = [key, xml, "06000B67", "IL_0000", "06000B68", xml, "06000B68", owner + "get_CharProperties"]
        reference = [key, xml, "06000B67", "IL_0005", "2B0000C1", core, "06007BAF",
                     "System.Runtime.InteropServices.MemoryMarshal::GetReference"]
        add = [key, xml, "06000B67", "IL_000B", "2B0000C2", core, "06008363",
               "System.Runtime.CompilerServices.Unsafe::Add"]
        yield reader + ["enter"]
        yield table + ["enter"]
        yield table + ["return"]
        yield reference + ["enter"]
        yield reference + ["return"]
        yield add + ["service"]
        yield reader + ["return"]
    yield outer + ["return"]


def events(caller, sites):
    source = digest(caller)
    xml = IMAGES[PRIVATE]
    rows = []
    for name, site in sites.items():
        definition, member = TARGETS[name]
        key = "Entry::" + name
        root = [key, source, *site, xml, definition, "System.Xml.XmlConvert::" + member]
        for x in INPUTS:
            rows.append(root + ["enter"])
            if member == "IsXmlSurrogatePair":
                high = name == "Low" or (name == "High" and x in (0, 1)) or (name == "Order" and x >= 0)
                for low in range(1 + int(high)):
                    token = "06000B5D" if low else "06000B5C"
                    method = "IsLowSurrogate" if low else "IsHighSurrogate"
                    edge = [key, xml, definition, "IL_0009" if low else "IL_0001",
                            token, xml, token, "System.Xml.XmlCharType::" + method]
                    check = [key, xml, token, "IL_000B", "06000B66", xml,
                             "06000B66", "System.Xml.XmlCharType::InRange"]
                    rows += [edge + ["enter"], check + ["enter"], check + ["return"], edge + ["return"]]
            elif member in HELPERS:
                rows.extend(character_events(key, definition, member, x))
            rows.append(root + ["return"])
    key = "Entry::Combined"
    for x in INPUTS:
        for name in COMBINED:
            definition, member = TARGETS[name]
            root = [key, source, *sites[name], xml, definition, "System.Xml.XmlConvert::" + member]
            rows.append(root + ["enter"])
            rows.extend(character_events(key, definition, member, x))
            rows.append(root + ["return"])
    return rows


def exercise(hosts, runtime, out, caller, sites, name, dependencies, before=False, refused=0,
             table_only=False):
    loads = [item for file in dependencies for item in ("--load", runtime / file)]
    methods = (*sites, "Combined")
    cases = out / "reference.tsv"
    if table_only:
        methods = (*COMBINED, "Tail", "Combined")
        records = cases.read_text(encoding="ascii").splitlines()
        cases = out / (name + ".tsv")
        cases.write_text("".join(row + "\n" for row in records if row.split("\t")[1] in methods), encoding="ascii")
    count = len(methods) * len(INPUTS)
    for audit in (False, True):
        host = hosts / ("bcl_audit_host.exe" if audit else "priority_plain.exe")
        raw, calls = out / (name + ".raw.tsv"), out / (name + ".calls.tsv")
        command = [host, *loads, caller, cases]
        if audit:
            command.extend([raw, calls])
        run = subprocess.run(command, capture_output=True, timeout=180)
        log = out / (name + ("-audit.log" if audit else "-plain.log"))
        log.write_bytes(run.stdout + run.stderr)
        lines = run.stdout.decode("utf-8").splitlines()
        error = run.stderr.decode("utf-8")
        require(f"NovaCLR priority methods={len(methods)} rows={count} exceptions=0" in lines, log)
        require(run.returncode == int(before or bool(refused)) and "sentinel overwritten" not in error, log)
        if refused:
            require(error.count(f"actual=-2147483648 status={refused}") == count and len(lines) == 1, log)
            if refused == 3:
                require(error.count("0x06000B67 IL_000B: operand type mismatch") == count, log)
        else:
            expected = {f"PASS Entry::{method} 5" for method in methods
                        if not (before and method == "BooleanIdentity")}
            require(set(lines[:-1]) == expected, log)
            if before:
                require(error.count("Entry::BooleanIdentity input=") == 5 and
                        error.count("expected=1 actual=0 status=0") == 5, log)
            else:
                require(not error, log)
    traces = [row.split("\t") for row in calls.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 9 for row in traces), calls)
    actual = [row for row in traces if IMAGES[PRIVATE] in (row[1], row[5]) or row[7].startswith("System.Xml.")]
    expected = [] if before or refused else events(caller, sites)
    require(actual == expected, f"XML method edges differ in {calls}")
    old = [row.split("\t")[3] for row in raw.read_text(encoding="utf-8").splitlines()
           if "\t100B7\t" in row]
    if before:
        control = {"ToString": "00030E02", "IsXmlSurrogatePair": "00030005"}
        control.update({member: data[2] for member, data in HELPERS.items()})
        operations = [control[TARGETS[key][1]] for key in sites for _ in INPUTS]
        operations.extend(control[TARGETS[key][1]] for _ in INPUTS for key in COMBINED)
        require(old == operations, raw)
    else:
        require(not old, raw)
    print(f"PASS {name} hosts=2 rows/host={count} xml-events={len(actual)} old-bindings={len(old)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--runtime", required=True, type=Path)
    parser.add_argument("--hosts", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--before", type=Path)
    opts = parser.parse_args()
    out, runtime, hosts = opts.out.resolve(), opts.runtime.resolve(), opts.hosts.resolve()
    out.mkdir(parents=True)
    caller, sites = prepare(runtime, out)
    deps = (CORE, RUNTIME, FACADE, PRIVATE)
    if opts.before:
        exercise(opts.before.resolve(), runtime, out, caller, sites, "before", deps, before=True)
    exercise(hosts, runtime, out, caller, sites, "after", deps)
    exercise(hosts, runtime, out, caller, sites, "missing-target", deps[:-1], refused=5)
    exercise(hosts, runtime, out, caller, sites, "missing-facade", (CORE, RUNTIME, PRIVATE), refused=5)
    exercise(hosts, runtime, out, caller, sites, "missing-core", deps[1:], refused=5, table_only=True)
    exercise(hosts, runtime, out, caller, sites, "missing-runtime", (CORE, FACADE, PRIVATE),
             refused=5, table_only=True)
    # Change only the get_CharProperties length in an isolated copy. The
    # FieldRVA is still exactly 65536 bytes. This copy never runs on .NET.
    image = (runtime / PRIVATE).read_bytes()
    getter = bytes.fromhex("7FBB2300042000000100739B00000A2A")
    require(image.count(getter) == 1, "byte table initializer drift")
    changed = out / "oversized.dll"
    changed.write_bytes(image.replace(getter, getter[:6] + (65537).to_bytes(4, "little") + getter[10:]))
    exercise(hosts, runtime, out, caller, sites, "oversized", (*deps[:-1], changed),
             refused=5, table_only=True)
    # Use a second GetReference<byte> where Add<byte> is needed. Both are
    # valid MethodSpecs, but the latter call site has a different stack shape.
    reader = bytes.fromhex("28680B000628C100002B0228C200002B472A")
    require(image.count(reader) == 1, "byte table reader drift")
    changed = out / "wrong-call.dll"
    changed.write_bytes(image.replace(reader, reader[:12] + b"\xc1" + reader[13:]))
    exercise(hosts, runtime, out, caller, sites, "wrong-call", (*deps[:-1], changed),
             refused=3, table_only=True)
    require(digest(runtime / PRIVATE) == IMAGES[PRIVATE], "implementation changed")
    exercise(hosts, runtime, out, caller, sites, "restored", tuple(reversed(deps)))


if __name__ == "__main__":
    main()
