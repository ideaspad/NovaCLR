"""TASK-047. Check Utf8JsonReader.GetBoolean, including its cold exception path.

python -B tests/compat/bcl_audit/json_boolean.py --hosts NEW --runtime FX --out NEW_DIR --recovery EXE
NEW contains priority_plain.exe and bcl_audit_host.exe. FX is the Windows x64
Microsoft.NETCore.App/10.0.14 folder. EXE is bcl_json_skip_recovery.exe.
Only the NovaCLR hosts load diagnostic copies of the JSON assembly.
"""
import argparse
from pathlib import Path
import subprocess

from json_getters import CORE, IMAGES, JSON, MEMORY, checked_reads, digest, prepare_probe, require, run_probe


OWNER = "JsonBooleanCases"
NAMES = ("BooleanPair", "InvalidBoolean", "BooleanPosition")
READER = "System.Text.Json.Utf8JsonReader::"
HELPER = "System.Text.Json.ThrowHelper::"
THROW = HELPER + "ThrowInvalidOperationException_ExpectedBoolean"
FACTORY = HELPER + "GetInvalidOperationException"
GET = "060003F1"


def call_sites(members):
    sites = {name: [] for name in NAMES}
    for line in members:
        name, caller, offset, member, target, method = line.split("\t")
        require(member.startswith("0A") and caller.startswith("06"), line)
        required = (GET, "GetBoolean") if sites[name] else ("06000389", ".ctor")
        require((target, method) == required, line)
        sites[name].append((caller, offset, member))
    for name, group in sites.items():
        require(len(group) == (3 if name == NAMES[0] else 2) and len(set(group)) == len(group), group)
        require(all(call[0] == group[0][0] for call in group), group)
    return sites


def subtree(name, site, source, target):
    caller, offset, member = site
    root = OWNER + "::" + name
    entry = [root, source, caller, offset, member, target, GET, READER + "GetBoolean"]

    def child(parent, offset, method, label):
        return [root, target, parent, "IL_" + offset, method, target, method, label]

    first = child(GET, "0001", "0600037E", READER + "get_TokenType")
    rows = [entry + ["enter"], first + ["enter"], first + ["return"]]
    if name == "BooleanPair":
        return rows + [entry + ["return"]]
    second = child(GET, "0014", "0600037E", READER + "get_TokenType")
    thrower = child(GET, "0019", "06000180", THROW)
    factory = child("06000180", "0006", "06000187", FACTORY)
    resource = child("06000187", "0000", "06000034", "System.SR::get_InvalidCast")
    lookup = child("06000034", "0005", "0600000D", "System.SR::GetResourceString")
    formatter = child("06000187", "000C", "0600000F", "System.SR::Format")
    exception = child("06000187", "0011", "0600017B", FACTORY)
    ctor = [root, target, "0600017B", "IL_0001", "0A0000C2", IMAGES[CORE], "060018C5",
            "System.InvalidOperationException::.ctor"]
    origin = [root, target, "06000180", "IL_000B", "00000000", target, "06000180", THROW]
    return rows + [
        second + ["enter"], second + ["return"], thrower + ["enter"], factory + ["enter"],
        resource + ["enter"], lookup + ["service"], resource + ["return"], formatter + ["service"],
        exception + ["enter"], ctor + ["service"], exception + ["return"], factory + ["return"],
        origin + ["throw"], thrower + ["unwind"], entry + ["unwind"],
    ]


def check_graph(events, raw, sites, names, source, target):
    remaining, reads = checked_reads(events, raw, source, target)
    require(len(reads) == sum({"BooleanPair": 15, "InvalidBoolean": 5, "BooleanPosition": 13}[n]
                              for n in names), names)
    require(all(row[3] == "00000007" for row in raw if row[2] == "1011F"), "legacy reader service")
    actual = [row for row in remaining if row[6] == GET or
              row[2] in (GET, "06000180", "06000187", "06000034", "0600017B")]
    expected, outcomes, setters = [], [], []
    for name in names:
        for _ in range(5):
            for site in sites[name][1:]:
                expected.extend(subtree(name, site, source, target))
                code = "20000" if name == "BooleanPair" else "20001"
                outcomes.append([READER + "GetBoolean", site[1], code, GET, OWNER + "::" + name, site[0]])
                if code == "20001":
                    setters.append([FACTORY, "IL_000C", "10089", "00000020", OWNER + "::" + name, "0600017B"])
    require(actual == expected, "unexpected GetBoolean invocation graph or image provenance")
    require([row for row in raw if row[3] == GET] == outcomes, "getter outcome")
    require([row for row in raw if row[2:4] == ["10089", "00000020"]] == setters, "Exception.Source")


def main():
    parser = argparse.ArgumentParser()
    for key in ("hosts", "runtime", "out", "recovery"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    hosts, runtime, out = args.hosts.resolve(), args.runtime.resolve(), args.out.resolve()
    out.mkdir(parents=True)
    images = tuple(runtime / file for file in IMAGES)
    source = Path(__file__).resolve().parents[1] / "coverage/cases/JsonBooleanCases.cs"
    dll, values, members = prepare_probe(runtime, out, "JsonIterationProbe", NAMES,
                                          owner=OWNER, sources=(source,))
    sites = call_sites(members)

    def check(label, files, names=NAMES, *, answers=None, rejection="", site=None):
        raw, calls = run_probe(hosts, dll, files, label, names, values, answers, 5 if rejection else 0,
                               rejection, owner=OWNER)
        native = [line.split("\t") for line in raw.read_text(encoding="utf-8").splitlines()]
        events = [line.split("\t") for line in calls.read_text(encoding="utf-8").splitlines()]
        if rejection:
            require(not events and not native, label)
            if site is not None:
                expected = []
                for name in names:
                    caller, offset, _ = sites[name][site]
                    expected.extend([f"invoke: 0x{caller} {offset}: {rejection} [{dll.name}!{OWNER}.{name}]"] * 5)
                for host in ("priority_plain", "bcl_audit_host"):
                    lines = (out / f"{label}-{host}.log").read_text(encoding="utf-8").splitlines()
                    require([line.strip() for line in lines if "invoke:" in line] == expected, label)
        else:
            require(all(len(row) == 6 for row in native) and all(len(row) == 9 for row in events), label)
            check_graph(events, native, sites, names, digest(dll), digest(files[-1]))
        print(f"PASS {label} rows/host={len(names)*5} rejected={bool(rejection)}", flush=True)

    check("complete", images)
    check("absent", (), rejection="unbound external method", site=1)
    check("without-json", images[:-1], rejection="unbound external method", site=1)
    check("json-only", images[-1:], rejection="assembly: missing identity", site=0)
    check("without-memory", [item for item in images if item.name != MEMORY],
          rejection="assembly: missing identity", site=0)

    for name in NAMES:
        ctor, first = sites[name][:2]
        retry = [name, *first[:2], ctor[1], *map(str, values[name]), "--boolean"]
        result = subprocess.run([args.recovery.resolve(strict=True), dll, *images, *retry],
                                capture_output=True, timeout=180)
        log = out / f"{name}-recovery.log"
        log.write_bytes(result.stdout + result.stderr)
        lines = result.stdout.decode("ascii").splitlines()
        require(result.returncode == 0 and not result.stderr and len(lines) == 9, log)
        require(lines[-1] == "PASS JSON boolean recovery accepted=24 rejected=48", log)
        print(name, lines[-1], flush=True)

    original = images[-1].read_bytes()

    def variant(label, old, new):
        old, new = bytes.fromhex(old), bytes.fromhex(new)
        require(len(old) == len(new) and original.count(old) == 1, label)
        file = out / (label + ".dll")
        file.write_bytes(original.replace(old, new))
        return (*images[:-1], file)

    # Replace ldc.i4.1 on the true path. Both calls still execute on each input.
    changed = variant("false", "061F093302172A061F0A2E0B", "061F093302162A061F0A2E0B")
    check("false", changed, ("BooleanPair",), answers=[n % 10 for n in values["BooleanPair"]])
    # Replace ldarg.1 with ldc.i4.8 (Number) just before box in the exception factory.
    changed = variant("number", "2834000006038C330000020228", "28340000061E8C330000020228")
    check("number", changed, ("InvalidBoolean",), answers=[values["InvalidBoolean"][0]] * 5)
    # Invalid calls must be rejected while planning, even on the cold path.
    for label, old, new, diagnostic in (
        ("thrower", "02287E0300062880010006162A", "02287E030006287F010006162A", "0x060003F1 IL_0019"),
        ("box", "2834000006038C330000020228", "2834000006038C3A0000020228", "0x06000187 IL_0006"),
        ("resource", "2834000006038C330000020228", "286A000006038C330000020228", "0x06000187 IL_0000"),
        ("format", "8C3300000202280F000006287B0100062A", "8C3300000202280E000006287B0100062A",
         "0x06000187 IL_000C"),
    ):
        check(label, variant(label, old, new), ("BooleanPair",), rejection=diagnostic)
    require(digest(images[-1]) == IMAGES[JSON], "framework input changed")
    check("restored", images)


if __name__ == "__main__":
    main()
