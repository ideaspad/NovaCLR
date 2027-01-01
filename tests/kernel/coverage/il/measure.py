"""TEST-051: account for raw CIL encodings. No coverage inferred from opcode names."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
PIN = "bca90388df26ea1a9dccdf02993b74070a857a82ff4c5c5d373604ce3f8a98cd"
KERNEL = "8d3b4d87a0b0453bf96a4be896d2e06485eb28954aee5f1538c9aaebd1c148d3"
PROBE = "414730b3f91719f40df318ca80e2d18c9abe6a8e97d475e565a2ed1c68581c95"
IMAGES = {
    "Kernel": (0x06000001, "0216320A021F0A3002022A1F0A2A162A"),
    "Wrap": (0x06000002, "0217582A"),
    "Bump": (0x06000003, "7E0500000A175825800500000A2A"),
    "Statics": (0x06000004, "1F64280100002B5A1F0A280200002B5A58280100002B582A"),
    "Probe": (0x06000001, "02162F02162A02033102032A022A"),
}
PREFIXES = {0xFE12, 0xFE13, 0xFE14, 0xFE16, 0xFE19, 0xFE1E}
WIDTH = {
    "InlineNone": 0, "ShortInlineI": 1, "ShortInlineVar": 1, "ShortInlineBrTarget": 1,
    "InlineVar": 2, "InlineI": 4, "InlineField": 4, "InlineMethod": 4, "InlineString": 4,
    "InlineType": 4, "InlineTok": 4, "InlineBrTarget": 4, "InlineSig": 4,
    "InlineSwitch": 4, "ShortInlineR": 4, "InlineR": 8, "InlineI8": 8,
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def encoding(value):
    return f"{value:02X}"


def carriers(catalog):
    """Hand-assembled scalar bodies have four zeroed i32 locals and MaxStack 8."""
    cases = {}

    def add(name, source, result, args=(), stage="run"):
        require(name not in cases, f"duplicate carrier {name}")
        cases[name] = (source, args, stage, result)

    for i, (arg, result) in enumerate(((-1, 0), (4, 4), (11, 10))):
        add(f"kernel{i}", "Kernel", result, (arg,))
        add(f"probe{i}", "Probe", result, (arg, 10))
    add("wrap", "Wrap", -2147483648, (2147483647,))
    for i in range(10):
        add(f"constant{i}", f"{i + 0x15:02X}2A", i - 1)
    add("full_constant", "20341200002A", 0x1234)
    add("stack", "0002255865662A", 13, (7,))
    add("pop", "0226032A", 11, (7, 11))
    add("conv", "02696D2A", -3, (-3,))
    add("variables", "020A030B040C050D060758085809582A", 15, (1, 2, 4, 8))
    add("short_variables", "0E001300110010010E012A", 9, (9, 10))
    add("wide_variables", "FE090000FE0E0000FE0C0000FE0B0100FE0901002A", 9, (9, 10))
    for op, result in {"58": 13, "59": 7, "5A": 30, "5F": 2, "60": 11, "61": 9,
                       "62": 80, "63": 1, "64": 1, "FE01": 0, "FE02": 1, "FE03": 1,
                       "FE04": 0, "FE05": 0}.items():
        add("binary_" + op, "0203" + op + "2A", result, (10, 3))
    add("signed_shift", "0203632A", -1, (-2, 1))
    add("unsigned_shift", "0203642A", 2147483647, (-2, 1))
    # Every conditional runs both directions. For unsigned comparisons -1 > 2.
    for op in range(0x2B, 0x38):
        for long_form in (False, True):
            byte = op + 13 if long_form else op
            name = f"branch_{byte:02X}"
            if op == 0x2B:
                add(name, f"{byte:02X}" + ("00000000" if long_form else "00") + "172A", 1)
                continue
            head = "02" if op < 0x2E else "0203"
            body = head + f"{byte:02X}" + ("02000000" if long_form else "02") + "162A172A"
            for i, (x, y) in enumerate(((0, 0), (-1, 2), (2, 1))):
                ux, uy = x & 0xFFFFFFFF, y & 0xFFFFFFFF
                taken = (not x, bool(x), x == y, x >= y, x > y, x <= y, x < y, x != y,
                         ux >= uy, ux > uy, ux <= uy, ux < uy)[op - 0x2C]
                add(f"{name}_{i}", body, int(taken), (x, y))
    add("invalid_opcode", "FE08", 0, stage="decode_invalid")
    add("invalid_prefix", "FE13002A", 0, stage="decode_invalid")
    add("inside_operand", "2B0120010000002A", 0, stage="decode_invalid")
    add("underflow", "582A", 0, stage="verify_invalid")
    add("bad_merge", "022D0117182A", 4, (0,), "verify_invalid")
    add("division", "02035B2A", 3, (10, 3), "optional")
    # All encodings receive a framing check, including those absent from the DLLs.
    # Zero operands can be placeholders. Never submit these shapes to verify or run.
    prefix_tail = {0xFE12: "014A", 0xFE13: "4A", 0xFE14: "2801000006",
                   0xFE16: "010000026F01000006", 0xFE19: "046F01000006",
                   0xFE1E: "8F01000002"}
    for value, (_, operand) in catalog.items():
        raw = encoding(value)
        add("shape_" + raw, raw + prefix_tail.get(value, "00" * WIDTH[operand]) + "2A", 0, stage="shape")
    return cases


def positions(hex_body, catalog):
    """Independent byte walker for the small carriers. No control flow simulation."""
    body = bytes.fromhex(hex_body)
    index = start = 0
    mapping = []
    while index < len(body):
        code = body[index]
        index += 1
        if code == 0xFE:
            require(index < len(body), "missing extended opcode")
            code = 0xFE00 | body[index]
            index += 1
        require(code in catalog, "non-catalog encoding")
        operand = catalog[code][1]
        if operand == "InlineSwitch":
            index += 4 * int.from_bytes(body[index:index + 4], "little")
        index += WIDTH[operand]
        require(index <= len(body), "short carrier operand")
        mapping.append((start, code))
        if code not in PREFIXES:
            start = index
    require(index == start, "dangling prefix")
    return mapping


def check_path(name, raw, sites, events):
    # Check the observed edges against the original bytes without running the IL.
    # Positive scalar carriers have no prefixes, exception edges, or switches.
    body = bytes.fromhex(raw)
    require(events and events[0] == 0 and (events[-1], 0x2A) in sites, f"{name}: missing entry or return")
    edges = {}
    for (at, code), (after, _) in zip(sites, sites[1:]):
        values = set() if code in (0x2A, 0x2B, 0x38) else {after}
        if 0x2B <= code <= 0x44:
            values.add(after + int.from_bytes(body[at + 1:after], "little", signed=True))
        edges[at] = values
    for at, after in zip(events, events[1:]):
        require(after in edges.get(at, ()), f"{name}: event skipped an instruction or invented a target")


def check_calls(catalog, closed, invocations):
    require(len(closed) == 3 and [n for n, _ in invocations] == [112, 324], "incomplete Statics closure")
    result = {}
    for method_id, (token, raw, checks) in closed.items():
        source = "Statics" if token == IMAGES["Statics"][0] else "Bump"
        require((token, raw) == IMAGES[source], "wrong generic body")
        sites = positions(raw, catalog)
        require(checks == [at for at, _ in sites], "missing checked site in generic body")
        result[method_id] = dict(source=source, token=token, il=raw, decoded=sites, checked=checks,
                                 trace=[], stage="run", methodId=method_id)
    # Both invocations must re-enter one instantiation twice and another once.
    require(invocations[0][1] == invocations[1][1], "unstable closed method identities")
    for _, trace in invocations:
        require({i for i, _ in trace} == set(closed), "unknown trace method")
        root = trace[0][0]
        children = [i for i, offset in trace if i != root and offset == 0]
        require(result[root]["source"] == "Statics" and len(children) == 3 and
                children[0] == children[2] != children[1] and
                all(result[i]["source"] == "Bump" for i in children), "generic identity mismatch")
        path = []
        queue = iter(children)
        for at, code in result[root]["decoded"]:
            path.append((root, at))
            if code == 0x28:
                target = next(queue)
                path.extend((target, pc) for pc in result[target]["checked"])
        require(trace == path, "call site or method order mismatch")
        for method_id, at in trace:
            result[method_id]["trace"].append(at)
    return {f"closed_{key}": value for key, value in result.items()}


def reconcile(catalog, scan, cases, emitted):
    closed, invocations = {}, []
    methods, static, records = 0, {}, {}
    for line in emitted.splitlines():
        kind, *fields = line.split("\t")
        if kind == "closed":
            index, token, raw, checks = fields
            require(int(index) not in closed, "duplicate method id")
            closed[int(index)] = int(token), raw, [int(v) for v in checks.split(",") if v]
        elif kind == "invoke":
            value, trace = fields
            invocations.append((int(value), [tuple(map(int, t.split(":"))) for t in trace.split(",") if t]))
        elif kind == "bodies":
            require(methods == 0 and len(fields) == 1, "duplicate or invalid method total")
            methods = int(fields[0])
        elif kind == "decoded":
            key, count = map(int, fields)
            require(key in catalog and key not in static and count > 0, "duplicate or invalid opcode")
            static[key] = count
        else:
            require(kind == "case" and len(fields) == 8, "unexpected candidate output")
            name, token, raw, decoded, checked, trace, stage, result = fields
            require(name in cases and name not in records, f"missing or duplicate input {name}")
            source, args, expected_stage, expected = cases[name]
            require((int(token), raw) == IMAGES.get(source, (0, source)), f"wrong IL source {name}")
            if expected_stage == "optional" and stage == "verify_unsupported":
                expected_stage, expected = stage, 2
            require(stage == ("run" if expected_stage == "optional" else expected_stage)
                    and int(result) == expected, f"{name}: unexpected {stage} {result}, expected {expected_stage} {expected}")
            sites = [tuple(map(int, item.split(":"))) for item in decoded.split(",") if item]
            verified = [int(i) for i in checked.split(",") if i]
            events = [int(i) for i in trace.split(",") if i]
            require(sites == ([] if stage == "decode_invalid" else positions(raw, catalog)),
                    f"{name}: candidate decoder disagrees with independent byte walk")
            if stage == "run":
                require(verified == sorted(set(verified)) and set(verified) <= {s for s, _ in sites},
                        f"{name}: inconsistent IR positions")
                require(set(events) <= set(verified), f"{name}: inconsistent executed positions")
                check_path(name, raw, sites, events)
            else:
                require(not events and not verified, f"{name}: partial trace on refusal or shape")
            records[name] = dict(source=source, args=args, token=token, il=raw, decoded=sites,
                                 checked=verified, trace=events, stage=stage, valueOrOffset=int(result))
    expected = {int(op["encoding"], 16): op["count"] for op in scan["opCodes"].values()}
    require(methods == scan["bodies"] and static == expected, "framework scan mismatch")
    require(set(cases) == set(records), "missing carrier result")
    records.update(check_calls(catalog, closed, invocations))
    return static, records


def report(catalog, scan, static, records):
    shape, checked, executed, images, refused = (Counter() for _ in range(5))
    for name, case in records.items():
        events = Counter(case["trace"])
        for at, op in case["decoded"]:
            if case["stage"] == "shape":
                if at == 0 and name == "shape_" + encoding(op):
                    shape[op] += 1
            elif case["stage"] == "run":
                if at in case["checked"]:
                    checked[op] += 1
                executed[op] += events[at]
                if case["source"] in IMAGES:
                    images[op] += events[at]
            elif case["stage"] == "verify_unsupported" and at == case["valueOrOffset"]:
                refused[op] += 1
    require(set(shape) == set(catalog) and all(value == 1 for value in shape.values()), "incomplete framing probes")
    rows = []
    for op, (name, operand) in sorted(catalog.items()):
        observed = scan["opCodes"].get(name, {})
        if observed:
            require(observed["encoding"] == encoding(op), "opcode spelling changed")
        rows.append(dict(encoding=encoding(op), mnemonic=name, operand=operand, prefix=int(op in PREFIXES),
                         frameworkMethods=observed.get("methods", 0), frameworkOccurrences=observed.get("count", 0),
                         decodedFramework=static.get(op, 0), decodedShape=shape[op],
                         checkedSites=checked[op], executedEvents=executed[op],
                         dllEvents=images[op], standaloneEvents=executed[op] - images[op],
                         unsupportedAtSite=refused[op], status="EXECUTED" if executed[op] else "NOT_EXECUTED"))
    return rows


def measure(root, source, runtime, fixtures, candidate, out, debug):
    pin_path = root / "tests/compat/il/win-x64-10.0.14.json"
    require(
        pin_path.is_file(),
        f"missing static reference lock {pin_path}; "
        "run from the repository, an R9+ SDK snapshot, or pass --root PATH",
    )
    require(digest(pin_path) == PIN, "static reference lock drift")
    lock = json.loads(pin_path.read_text(encoding="utf-8"))
    corpus = hashlib.sha256()
    for path in sorted(runtime.glob("*.dll"), key=lambda p: p.name):
        corpus.update(path.name.encode() + b"\0" + bytes.fromhex(digest(path)))
    require(corpus.hexdigest() == lock["corpusSha256"], "unexpected implementation corpus")
    sdk = runtime.parents[2]
    dotnet = sdk / "dotnet.exe"
    csc = sdk / "sdk/10.0.403/Roslyn/bincore/csc.dll"
    refs = sorted((sdk / "packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0").glob("*.dll"))
    kernel, probe = fixtures / "original/KernelCases.dll", fixtures / "Probe.dll"
    require(digest(kernel) == KERNEL and digest(probe) == PROBE, "unexpected managed fixtures")
    require(not out.exists(), "choose a new output directory")
    require(candidate.name.lower() == "novaclr.lib", "use the candidate static library")
    inventory = root / "tools/compat/il/Inventory.cs"
    require(
        inventory.is_file(),
        f"missing IL inventory source {inventory}; "
        "run from the repository, an R9+ SDK snapshot, or pass --root PATH",
    )
    sources = [HERE / "Catalog.cs", inventory, HERE / "probe.cpp", HERE / "measure.py"]
    inputs = [*sources, kernel, probe, candidate, csc]
    headers = source / "src"
    for required in ("il/decode.h", "il/verify.h", "runtime/call_driver.h", "metadata/cli_image.h"):
        require((headers / required).is_file(), f"missing candidate header {required}")
    hashes = {p.name: digest(p) for p in inputs}
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        work = Path(directory)
        settings = {"runtimeOptions": {"tfm": "net10.0", "rollForward": "Disable",
                    "framework": {"name": "Microsoft.NETCore.App", "version": "10.0.14"}}}
        (work / "Catalog.runtimeconfig.json").write_text(json.dumps(settings), encoding="utf-8")
        subprocess.run([dotnet, csc, "-nologo", "-noconfig", "-nostdlib+", "-langversion:14",
                        "-target:exe", "-optimize+", "-deterministic+", "-warnaserror+", "-out:Catalog.dll",
                        *["-r:" + str(p) for p in refs], *sources[:2]], cwd=work, check=True, timeout=120)
        reference = json.loads(subprocess.check_output([dotnet, "Catalog.dll", runtime], cwd=work, timeout=120))
        scan = lock["scan"]["il"]
        observed = {name: {key: op[key] for key in ("encoding", "count", "methods")}
                    for name, op in scan["opCodes"].items()}
        require(reference["scan"] == observed and reference["bodies"] == scan["bodies"], "static IL inventory drift")
        catalog = {int(k): v for k, v in reference["codes"].items()}
        require(len(catalog) == 219 and len(set(op[0] for op in catalog.values())) == 219,
                "reconcile new runtime opcode definitions before comparison")
        cases = carriers(catalog)
        with (work / "cases.txt").open("w", encoding="ascii", newline="\n") as stream:
            for name, (source, args, _, _) in cases.items():
                print(name, source, *args, file=stream)
        switches = ["/MDd", "/D_ITERATOR_DEBUG_LEVEL=0", "/Od"] if debug else ["/MD", "/O2", "/DNDEBUG"]
        subprocess.run(["cl", "/nologo", "/std:c++17", "/EHsc", "/utf-8", "/W4", "/WX", "/permissive-",
                        *switches, "/I" + str(headers), HERE / "probe.cpp", candidate, "bcrypt.lib", "/Fe:probe.exe"],
                       cwd=work, check=True, timeout=120)
        emitted = subprocess.check_output([work / "probe.exe", kernel, probe], cwd=work, timeout=120).decode("ascii")
        require(hashes == {p.name: digest(p) for p in inputs}, "inputs changed during measurement")
        static, records = reconcile(catalog, scan, cases, emitted)
        rows = report(catalog, scan, static, records)
        summary = dict(target="win-x64", patch=lock["patch"], corpusSha256=lock["corpusSha256"],
                       inputSha256=hashes, backend="NovaCLR slot interpreter", options=switches,
                       executableSha256=digest(work / "probe.exe"), rawSha256=hashlib.sha256(emitted.encode("ascii")).hexdigest(),
                       frameworkBodies=scan["bodies"], frameworkInstructions=sum(static.values()),
                       total=len(rows), frameworkEncodings=len(static), decodedShapes=len(catalog),
                       checked=sum(r["checkedSites"] > 0 for r in rows),
                       checkedSites=sum(len(r["checked"]) for r in records.values()),
                       notVisitedSites=sum(len(set(r["checked"]) - set(r["trace"])) for r in records.values()),
                       executedEvents=sum(len(r["trace"]) for r in records.values()),
                       executed=sum(r["executedEvents"] > 0 for r in rows),
                       executedInFixtures=sum(r["dllEvents"] > 0 for r in rows),
                       notExecuted=[r["encoding"] for r in rows if not r["executedEvents"]],
                       carriers=dict(Counter(r["stage"] for r in records.values() if "methodId" not in r)),
                       closedCallResults=[112, 324], closedInstances=3,
                       completion="PARTIAL", internalCalls="NOT_EVALUATED", dynamicTargets="NOT_EVALUATED")
        out.mkdir()
        with (out / "opcodes.csv").open("w", encoding="utf-8", newline="") as stream:
            table = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
            table.writeheader()
            table.writerows(rows)
        (out / "observed.tsv").write_bytes(emitted.encode("ascii"))
        for file, contents in (("summary.json", summary), ("cases.json", records)):
            (out / file).write_text(json.dumps(contents, sort_keys=True, indent=2) + "\n",
                                    encoding="utf-8", newline="\n")
        return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=HERE.parents[3])
    for key in ("runtime", "fixtures", "candidate", "out"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--source", type=Path, help="matching candidate source root if different from --root")
    parser.add_argument("--debug", action="store_true", help="use Debug CRT matching the candidate")
    parser.add_argument("--require-complete", action="store_true", help="fail on unexecuted raw encodings")
    args = parser.parse_args()
    summary = measure(args.root.resolve(), (args.source or args.root).resolve(), args.runtime.resolve(), args.fixtures.resolve(),
                      args.candidate.resolve(), args.out.resolve(), args.debug)
    print(f"TEST-051 {summary['completion']} Win-x64: {summary['total']} raw forms, "
          f"{summary['frameworkEncodings']} present in framework, {summary['decodedShapes']} decoded shapes, "
          f"{summary['checked']} checked, {summary['executed']} executed, {len(summary['notExecuted'])} missing")
    return 3 if args.require_complete and summary["notExecuted"] else 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        sys.exit(f"TEST-051 measurement failed: {error}")
