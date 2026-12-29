"""TASK-047. Inspect the actual JSON getter call path on Windows x64.

python -B tests/compat/bcl_audit/json_getters.py --hosts NEW --runtime FX --out NEW_DIR [--before OLD]
NEW and OLD contain priority_plain.exe and bcl_audit_host.exe. FX points to
shared/Microsoft.NETCore.App/10.0.14 alongside SDK 10.0.403 and its reference pack.
A separate dotnet process supplies the expected rows and MemberRef sites. Only
NovaCLR loads the isolated diagnostic variants. No input framework file changes.
"""
import argparse
from collections import Counter
from hashlib import sha256
from pathlib import Path
import subprocess

CORE = "System.Private.CoreLib.dll"
RUNTIME = "System.Runtime.dll"
MEMORY = "System.Memory.dll"
WEB = "System.Text.Encodings.Web.dll"
JSON = "System.Text.Json.dll"
IMAGES = {
    CORE: "69d56e12535d3a8f2f8f89ac8f97577e6dc788d26f2e7b69be8fb5f6ff17ff28",
    RUNTIME: "d6b4189c8e9afce3629b27c902c198a54ad3a355ec8409d3880b3b68fb1cf445",
    MEMORY: "5bbec55d9b01c664055180840b651b1b1f01c15f7f45ee84192b95a09f2c355b",
    WEB: "319eb068c30ae985653a31911086141f5ba26b99e0ce7ff083f455ad42d4c584",
    JSON: "ff440fd7d4ae3d5a6d080c1ebaaae7d5f4145ea162ab12bf8931e92b4311f469",
}
READER = "System.Text.Json.Utf8JsonReader::get_"
CTOR = "System.Text.Json.Utf8JsonReader::.ctor"
OPTIONS = "System.Text.Json.JsonReaderOptions::"
TEXT = "System.Text.Json.JsonEncodedText::get_"
METHODS = {
    "FromState": ("06000388", CTOR, "1011F", "00000000"),
    "FromOptions": ("06000389", CTOR, "1011F", "00000000"),
    "CurrentState": ("06000387", READER, "1011F", "0000000F"),
    "IsFinalBlock": ("06000383", READER, "1011F", "00000010"),
    "HasValueSequence": ("0600037F", READER, "1011F", "00000011"),
    "ValueIsEscaped": ("06000381", READER, "1011F", "0000000E"),
    "TokenType": ("0600037E", READER, "1011F", "0000000A"),
    "TokenStartIndex": ("0600037A", READER, "1011F", "0000000B"),
    "BytesConsumed": ("06000379", READER, "1011F", "0000000D"),
    "Value": ("06000327", TEXT, "10121", "0000000F"),
}
SHAPES = {
    "Final": ["FromState", "IsFinalBlock"], "Sequence": ["FromOptions", "HasValueSequence"],
    "Escape": ["FromOptions", "ValueIsEscaped"], "Token": ["FromOptions", "TokenType"],
    "Offset": ["FromOptions", "TokenStartIndex"], "Consumed": ["FromOptions", "BytesConsumed"],
    "Copy": ["FromOptions", "BytesConsumed", "BytesConsumed"],
    "Resume": ["FromState", "CurrentState", "FromState", "TokenStartIndex", "BytesConsumed"],
    "DefaultValue": ["Value"], "Encoded": ["Value"],
}


def require(condition, detail):
    if not condition:
        raise RuntimeError(str(detail))


def digest(file):
    return sha256(file.read_bytes()).hexdigest()


def prepare_probe(runtime, out, stem, names, *, owner="Entry", sources=()):
    for file, expected in IMAGES.items():
        require(digest(runtime / file) == expected, f"unexpected {file}")
    base = runtime.parents[2]
    tool = base / "dotnet.exe"
    pack = base / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0"
    dll = out / (stem + ".dll")
    command = [tool, base / "sdk/10.0.403/Roslyn/bincore/csc.dll", "/nologo", "/target:exe",
               "/optimize+", "/langversion:14", "/deterministic+", "/out:" + str(dll)]
    command += ["/r:" + str(pack / f) for f in (RUNTIME, MEMORY, WEB, JSON, "System.Console.dll")]
    subprocess.run([*command, Path(__file__).resolve().with_name(stem + ".cs.in"), *sources],
                   cwd=out, check=True, timeout=120)
    dll.with_suffix(".runtimeconfig.json").write_text(
        '{"runtimeOptions":{"tfm":"net10.0","rollForward":"Disable",'
        '"framework":{"name":"Microsoft.NETCore.App","version":"10.0.14"}}}', encoding="ascii")
    args = [tool, dll] if owner == "Entry" else [tool, dll, owner]
    reference = subprocess.run(args, cwd=out, check=True, capture_output=True, timeout=120)
    (out / "reference.tsv").write_bytes(reference.stdout)
    (out / "sites.tsv").write_bytes(reference.stderr)
    values = {}
    for line in reference.stdout.decode("ascii").splitlines():
        caller, name, *answers = line.split("\t")
        require(caller == owner and len(answers) == 5 and name not in values, line)
        values[name] = list(map(int, answers))
    require(tuple(values) == tuple(names), "reference row inventory")
    location, storage, *members = reference.stderr.decode("utf-8").splitlines()
    require(digest(Path(location)) == IMAGES[JSON] and storage == "System.Byte", "runtime identity")
    return dll, values, members


def prepare(runtime, out):
    dll, values, members = prepare_probe(runtime, out, "JsonGetterProbe", SHAPES)
    sites = {name: [] for name in SHAPES}
    for line in members:
        name, caller, offset, member, target, label = line.split("\t")
        key = ("FromState" if target == "06000388" else "FromOptions") if label == CTOR else label.split("::get_")[-1]
        token, prefix, *_ = METHODS[key]
        require(token == target and (prefix if prefix == CTOR else prefix + key) == label, line)
        sites[name].append((key, caller, offset, member))
    require({k: [s[0] for s in v] for k, v in sites.items()} == SHAPES, "site inventory")
    return dll, sites, values


def run_probe(hosts, dll, images, case, names, values, answers, reject, diagnostic, *, owner="Entry"):
    out = dll.parent
    count = 5 * len(names)
    matrix = out / (case + ".tsv")
    with matrix.open("w", encoding="ascii") as fp:
        for name in names:
            row = answers if answers is not None else values[name]
            print(owner, name, *row, sep="\t", file=fp)
    args = [a for image in images for a in ("--load", image)]
    raw = out / (case + ".raw.tsv")
    calls = out / (case + ".calls.tsv")
    for audit in (False, True):
        name = "bcl_audit_host" if audit else "priority_plain"
        command = [hosts / (name + ".exe"), *args, dll, matrix]
        if audit:
            command += [raw, calls]
        run = subprocess.run(command, capture_output=True, timeout=180)
        log = out / f"{case}-{name}.log"
        log.write_bytes(run.stdout + run.stderr)
        lines = run.stdout.decode("utf-8").splitlines()
        error = run.stderr.decode("utf-8")
        summary = f"NovaCLR priority methods={len(names)} rows={count} exceptions=0"
        require(lines and lines[-1] == summary and run.returncode == int(bool(reject)), log)
        if reject:
            require(len(lines) == 1 and "sentinel overwritten" not in error, log)
            for method in names:
                for x, answer in zip((0, 1, -1, -2147483648, 2147483647), values[method]):
                    sentinel = 2147483647 if answer == -2147483648 else -2147483648
                    expected = (f"{owner}::{method} input={x} expected={answer} "
                                f"actual={sentinel} status={reject}")
                    require(expected in error, log)
            if diagnostic:
                require(error.count(diagnostic) == count, log)
        else:
            require(not error and lines[:-1] == [f"PASS {owner}::{n} 5" for n in names], log)
    return raw, calls


def linked_events(edge, default_depth=True):
    result = [edge + ["enter"]]
    if edge[6] == "06000389":
        for offset, method, name in (("IL_0004", "0600036F", "System.Text.Json.JsonReaderState::.ctor"),
                                     ("IL_0009", "06000388", CTOR)):
            child = [edge[0], edge[5], edge[6], offset, method, edge[5], method, name]
            result += linked_events(child, default_depth)
    if edge[6] == "06000388":
        setter = "System.Text.Json.Utf8JsonReader::set_"
        for offset, method, name in (("004C", "06000382", setter + "ValueIsEscaped"),
                                     ("0087", "06000369", OPTIONS + "get_MaxDepth"),
                                     ("0096", "0600036A", OPTIONS + "set_MaxDepth"),
                                     ("00B1", "0600037B", setter + "TokenStartIndex"),
                                     ("00D2", "06001CE1", "System.ReadOnlySpan`1::get_Empty"),
                                     ("00D7", "06000378", setter + "ValueSpan"),
                                     ("0102", "06000380", setter + "HasValueSequence"),
                                     ("010D", "06000385", setter + "ValueSequence")):
            if method == "0600036A" and not default_depth:
                continue
            owner, member = (IMAGES[CORE], "0A000194") if method == "06001CE1" else (edge[5], method)
            child = [edge[0], edge[5], edge[6], "IL_" + offset, member, owner, method, name]
            result += [child + ["enter"], child + ["return"]]
    if edge[6] == "06000387":
        # CurrentState reads ValueIsEscaped, then constructs a new state.
        for offset, method, name in (("IL_0019", "06000381", READER + "ValueIsEscaped"),
                                     ("IL_003C", "06000370", "System.Text.Json.JsonReaderState::.ctor")):
            child = [edge[0], edge[5], edge[6], offset, method, edge[5], method, name]
            result += [child + ["enter"], child + ["return"]]
    return result + [edge + ["return"]]



def checked_reads(events, native, source, target):
    """Extract complete Read subtrees, checking each actual segment dispatch."""
    keep, reads, producers = [], [], []
    token = "0600038A"
    reader = "System.Text.Json.Utf8JsonReader::"
    name = reader + "Read"
    thrower = "System.Text.Json.ThrowHelper::"
    i = 0
    while i < len(events):
        row = events[i]
        i += 1
        if row[7] != name:
            require(row[7] not in (reader + "ReadSingleSegment", reader + "ReadMultiSegment"), row)
            keep.append(row)
            continue
        require(row[8] == "enter" and row[5:7] == [target, token], row)
        if row[1] == source:
            require(row[4].startswith("0A"), row)
        else:
            require(row[1] == target and row[4] == token and (row[2], row[3]) in {
                ("0600038C", "IL_000A"), ("0600038C", "IL_0030"),
                ("0600038E", "IL_0013"), ("0600038E", "IL_0037")}, row)
        reads.append(row)

        def child(offset, method, label, owner=token):
            return [row[0], target, owner, "IL_" + offset, method, target, method, label]

        def expect(edge):
            nonlocal i
            require(i < len(events) and events[i] == edge, (edge, events[i:i+1]))
            i += 1

        def entered(edge):
            return events[i:i+1] == [edge + ["enter"]]

        def call(edge):
            expect(edge + ["enter"])
            expect(edge + ["return"])

        def error(owner, offset):
            edge = child(offset, "0600018C", thrower + "ThrowJsonReaderException", owner)
            expect(edge + ["enter"])
            expect(child("0004", "0600018D", thrower + "GetJsonReaderException", "0600018C") + ["service"])
            expect([row[0], target, "0600018C", "IL_0009", "00000000", target, "0600018C", edge[7], "throw"])
            expect(edge + ["unwind"])

        core = IMAGES[CORE]
        segment, more, skip, rollback = "0600039E", "0600039F", "060003A2", "060003B2"
        span = "System.ReadOnlySpan`1::"

        def length(owner, offset):
            call([row[0], target, owner, "IL_" + offset, "0A000001", core, "06001CDA", span + "get_Length"])

        def item(owner, offset):
            edge = [row[0], target, owner, "IL_" + offset, "0A000002", core, "06001CD9", span + "get_Item"]
            if not entered(edge):
                return False
            expect(edge + ["enter"])
            expect([row[0], core, "06001CD9", "IL_0016", "2B0004B3", core, "06008364",
                    "System.Runtime.CompilerServices.Unsafe::Add", "service"])
            expect(edge + ["return"])
            return True

        def available(offset):
            edge = child(offset, more, reader + "HasMoreData", segment)
            expect(edge + ["enter"])
            length(more, "000D")
            last = child("001E", "06000372", reader + "get_IsLastSpan", more)
            depth = child("002B", "0600022B", "System.Text.Json.BitStack::get_CurrentDepth", more)
            if entered(last):
                call(last)
                if entered(depth):
                    call(depth)
                    for where in ("003F", "0079"):
                        if entered(child(where, "0600018C", thrower + "ThrowJsonReaderException", more)):
                            error(more, where)
                            expect(edge + ["unwind"])
                            return False
                        if where == "003F":
                            call(child("004A", "06000367", OPTIONS + "get_CommentHandling", more))
            expect(edge + ["return"])
            return True

        def produce():
            if entered(child("00B4", "0600018C", thrower + "ThrowJsonReaderException", segment)):
                error(segment, "00B4")
                return False
            require(i < len(events), row)
            offset = events[i][3][3:]
            nested = offset in ("007E", "012F")
            owner = rollback if nested else segment
            parent = reader + ("ConsumeNextTokenOrRollback" if nested else "ReadSingleSegment")
            if nested:
                edge = child(offset, rollback, parent, segment)
                expect(edge + ["enter"])
                offset = "0026"
            leaves = {
                "0026": ("060003B3", "ConsumeNextToken"), "0098": ("0600039A", "EndObject"),
                "00D1": ("060003A8", "ConsumePropertyName"), "0109": ("0600039C", "EndArray"),
                "0112": ("060003A3", "ConsumeValue"), "0125": ("060003A3", "ConsumeValue"),
                "013D": ("060003A1", "ReadFirstToken")}
            require(offset in leaves and nested == (offset == "0026"), events[i:i+1])
            method, label = leaves[offset]
            expect(child(offset, method, reader + label, owner) + ["service"])
            producers.append([parent, "IL_" + offset, "1011F", "00000007", row[0], owner])
            thrown = [row[0], target, owner, "IL_" + offset, "00000000", target, owner, parent, "throw"]
            ok = events[i:i+1] != [thrown]
            if not ok:
                expect(thrown)
            if nested:
                expect(edge + ["return" if ok else "unwind"])
            return ok

        entry = child("0009", segment, reader + "ReadSingleSegment")
        expect(entry + ["enter"])
        call(child("000C", "06000378", reader + "set_ValueSpan", segment))
        call(child("0013", "06000382", reader + "set_ValueIsEscaped", segment))
        normal = available("0019")
        if normal and item(segment, "002F"):
            space = child("003C", skip, reader + "SkipWhiteSpace", segment)
            ready = True
            if entered(space):
                expect(space + ["enter"])
                length(skip, "006F")
                while item(skip, "0011"):
                    if not entered([row[0], target, skip, "IL_006F", "0A000001", core, "06001CDA",
                                    span + "get_Length"]):
                        break
                    length(skip, "006F")
                expect(space + ["return"])
                normal = available("0042")
                ready = normal and item(segment, "0058")
            if ready:
                call(child("0067", "0600037B", reader + "set_TokenStartIndex", segment))
                normal = produce()
        expect(entry + ["return" if normal else "unwind"])
        if not normal:
            expect(row[:8] + ["unwind"])
            continue
        for offset, method, label in (("0022", "0600037E", reader + "get_TokenType"),
                                      ("0030", "0600036D", OPTIONS + "get_AllowMultipleValues")):
            edge = child(offset, method, label)
            if events[i:i+1] == [edge + ["enter"]]:
                expect(edge + ["enter"])
                expect(edge + ["return"])
        if entered(child("0044", "0600018C", thrower + "ThrowJsonReaderException")):
            error(token, "0044")
            expect(row[:8] + ["unwind"])
        else:
            expect(row[:8] + ["return"])
    services = [r for r in native if r[2:4] == ["1011F", "00000007"]]
    require(services == producers, "native reader operations must match only the marked leaf services")
    return keep, reads


def check_case(hosts, fixture, images, case, *, old=False, subset=(), answers=None, reject=0):
    dll, sites, values = fixture
    names = subset or tuple(values)
    count = 5 * len(names)
    diagnostic = None
    if case == "wrong-owner":
        diagnostic = "0x06000383 IL_0001"
    if case == "wrong-destination":
        diagnostic = "0x06000388 IL_0009"
    if case == "missing-memory":
        diagnostic = "assembly: missing identity"
    if case == "wrong-enum":
        _, caller, offset, _ = sites["Token"][-1]
        diagnostic = f"0x{caller} {offset}: assembly: missing type"
    raw, calls = run_probe(hosts, dll, images, case, names, values, answers, reject, diagnostic)
    source = digest(dll)
    candidates = [file for file in images if file.name == JSON or file.name not in IMAGES]
    require(len(candidates) == int(case != "without-json"), case)
    target = digest(candidates[0]) if candidates else IMAGES[JSON]
    actual = [line.split("\t") for line in calls.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 9 for row in actual), calls)
    legacy, expected = [], []
    for name in names:
        for _ in range(5):
            for index, (key, caller, offset, member) in enumerate(sites[name]):
                definition, owner, code, operation = METHODS[key]
                if old:
                    legacy.append((name, offset, code, operation))
                elif not reject:
                    label = owner if owner == CTOR else owner + key
                    edge = ["Entry::" + name, source, caller, offset, member, target, definition, label]
                    expected += linked_events(edge, default_depth=index == 0)
    entries = [line.split("\t") for line in raw.read_text(encoding="utf-8").splitlines()]
    require(all(len(row) == 6 for row in entries), raw)
    if not old:
        actual, reads = checked_reads(actual, entries, source, target)
        if not subset:
            require(len(reads) == 55, "unexpected getter reader count")
    # Keep nested CoreLib calls until the entire Read subtree is checked.
    actual = [row for row in actual if target in (row[1], row[5]) or row[7].startswith("System.Text.Json.")]
    require(actual == expected, f"getter call events differ in {calls}")
    codes = {tuple(data[2:]) for data in METHODS.values()}
    native = [(row[0].split("::")[-1], row[1], row[2], row[3])
              for row in entries if tuple(row[2:4]) in codes]
    require(native == legacy, f"unexpected native getter in {raw}")
    if not subset:
        controls = Counter(tuple(row[2:4]) for row in entries if row[2] in ("1011F", "10121")
                           and tuple(row[2:4]) not in codes)
        require(controls == {("1011F", "00000007"): 55,
                             ("10121", "0000000E"): 5}, controls)
    print(f"PASS {case} hosts=2 rows/host={count} events={len(actual)} legacy={len(native)} status={reject}",
          flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("hosts", "runtime", "out", "before"):
        parser.add_argument("--" + name, type=Path, required=name != "before")
    args = parser.parse_args()
    out, runtime, hosts = args.out.resolve(), args.runtime.resolve(), args.hosts.resolve()
    out.mkdir(parents=True)
    fixture = prepare(runtime, out)
    images = tuple(runtime / name for name in IMAGES)
    if args.before:
        check_case(args.before.resolve(), fixture, images, "before", old=True)
    check_case(hosts, fixture, images, "after")
    check_case(hosts, fixture, images[:-1], "without-json", old=True)
    check_case(hosts, fixture, images[1:], "missing-core", reject=5, subset=("Final", "DefaultValue"))
    check_case(hosts, fixture, (images[0], *images[2:]), "missing-runtime", reject=5,
               subset=("Final", "DefaultValue"))
    check_case(hosts, fixture, tuple(image for image in images if image.name != MEMORY),
               "missing-memory", reject=5, subset=("Final",))

    # Diagnostic copies. The first swaps a compatible FieldDef. The second
    # executes sub in place of add on a single-segment reader. The third
    # tries to load a field owned by JsonEncodedText on a reader receiver.
    original = images[-1].read_bytes()

    def variant(label, first, replacement):
        start, end = bytes.fromhex(first), bytes.fromhex(replacement)
        require(len(start) == len(end) and original.count(start) == 1, label)
        copy = out / (label + ".dll")
        copy.write_bytes(original.replace(start, end))
        return (*images[:-1], copy)

    # Make the constructor store false instead of loading its final-block
    # argument. Redirecting that store to the state type must fail binding.
    initial = "02037DAA00000402047DAB000004"
    changed = variant("force-partial", initial, "02037DAA00000402167DAB000004")
    check_case(hosts, fixture, changed, "force-partial", subset=("Final",), answers=[0] * 5)
    changed = variant("wrong-destination", initial, "02037DAA00000402047DA2000004")
    check_case(hosts, fixture, changed, "wrong-destination", reject=5, subset=("Final",))
    changed = variant("swap", "027BAB0000042A", "027BC00000042A")
    if args.before:
        check_case(args.before.resolve(), fixture, changed, "before-swap", old=True, subset=("Final",))
    check_case(hosts, fixture, changed, "swap", subset=("Final",), answers=[0] * 5)
    changed = variant("sub", "027BB6000004027BAF0000046A582A", "027BB6000004027BAF0000046A592A")
    check_case(hosts, fixture, changed, "sub", subset=("Consumed",),
               answers=[-v for v in fixture[2]["Consumed"]])
    changed = variant("wrong-owner", "027BAB0000042A", "027B7E0000042A")
    check_case(hosts, fixture, changed, "wrong-owner", subset=("Final",), reject=5)
    # A wrong caller TypeRef must fail even though the field is still byte-sized.
    caller = fixture[0].read_bytes()
    require(caller.count(b"JsonTokenType\0") == 1, "enum TypeRef drift")
    bad_enum = out / "wrong-enum.dll"
    bad_enum.write_bytes(caller.replace(b"JsonTokenType\0", b"JsonTokenTypQ\0"))
    check_case(hosts, (bad_enum, *fixture[1:]), images, "wrong-enum", subset=("Token",), reject=5)
    require(digest(images[-1]) == IMAGES[JSON], "original framework image changed")
    check_case(hosts, fixture, tuple(reversed(images)), "restored")


if __name__ == "__main__":
    main()
