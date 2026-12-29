"""Check field-like event accessors, capture lifetimes and delegate identity in both NovaCLR hosts."""
import argparse
from collections import Counter
from pathlib import Path
import shutil
import subprocess
import tempfile


INPUTS = (0, 1, -1, -(1 << 31), (1 << 31) - 1)
# Keep the oracle independent of reflection order and reject the fixture's error sentinels.
EXPECTED = {
    "Instance": lambda x: x + 23,
    "Captured": lambda x: x + 50,
    "Static": lambda x: x + 74,
    "Identity": lambda x: x ^ 124,
    "EqualDistinct": lambda x: x ^ 991,
    "LastSequence": lambda x: ((x + 1) * 13 + x + 2) * 13 + x + 3,
    "NamedAndPlain": lambda x: x + 22,
    "DeadCycle": lambda x: x ^ 309,
    "Snapshot": lambda x: x + 50,
    "OnlyAddress": lambda x: x + 100,
    "ReplacedDuringCall": lambda x: x + 103,
    "LocalIdentity": lambda x: x ^ 455,
    "NullReceiver": lambda x: x ^ 414,
    "CloneRelease": lambda x: x + 137,
    "SelectedSlot": lambda x: x + (100 if (x & 1) == 0 else 211),
    "ExchangeSlot": lambda x: x + 100,
}


def signed(value):
    return (value + (1 << 31)) % (1 << 32) - (1 << 31)


def run(work, name, *command, code=0):
    result = subprocess.run(command, cwd=work, capture_output=True, timeout=300)
    (work / f"{name}.out").write_bytes(result.stdout)
    (work / f"{name}.err").write_bytes(result.stderr)
    if result.returncode != code:
        raise RuntimeError(f"{name} returned {result.returncode}, expected {code}. See {work}.")
    return result.stdout.decode("utf-8").splitlines(), result.stderr.decode("utf-8").splitlines()


def build(work):
    for file in ("EventCases.cs", "Oracle.cs"):
        shutil.copyfile(Path(__file__).with_name(file), work / file)
    (work / "NuGet.Config").write_text(
        "<configuration><packageSources><clear /></packageSources></configuration>", encoding="ascii")
    (work / "Events.csproj").write_text("""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <OutputType>Exe</OutputType>
    <TargetFramework>net10.0</TargetFramework>
    <LangVersion>14</LangVersion>
    <DebugType>none</DebugType>
    <PathMap>$(MSBuildProjectDirectory)=/_/events</PathMap>
  </PropertyGroup>
</Project>
""", encoding="utf-8")
    run(work, "build", "dotnet", "build", "Events.csproj", "-c", "Release", "--nologo", "-m:1",
        "-p:NuGetAudit=false", "-p:UseSharedCompilation=false")
    dll = work / "bin/Release/net10.0/Events.dll"
    lines, _ = run(work, "reference", "dotnet", "--fx-version", "10.0.14", dll)
    rows = {}
    for line in lines:
        owner, name, *values = line.split("\t")
        if owner != "EventCases" or name in rows or name not in EXPECTED:
            raise ValueError(f"Unexpected oracle row {line}")
        if [int(v) for v in values] != [signed(EXPECTED[name](x)) for x in INPUTS]:
            raise ValueError(f"Oracle disagrees with independent check for {name}")
        rows[name] = line
    if rows.keys() != EXPECTED.keys():
        raise ValueError("Incomplete event fixture")
    (work / "cases.tsv").write_text("\n".join(rows.values()) + "\n", encoding="ascii")
    return dll, rows


def check_trace(path):
    # A method-spec call follows the address of the same field in each retry loop.
    # There are no competing writes in these event accessors, so the loop runs once.
    events = {
        "Instance": ["add_Changed", "add_Changed", "remove_Changed"],
        "Captured": ["add_Changed", "add_Changed", "remove_Changed"],
        "Static": ["add_Global", "add_Global", "remove_Global"],
        "LastSequence": ["add_Changed"] * 3 + ["remove_Changed"],
        "NamedAndPlain": ["add_Settled", "add_Settled", "remove_Settled", "add_Signal",
                          "remove_Settled", "remove_Signal"],
        "DeadCycle": ["add_Changed"],
        "Snapshot": ["add_Changed", "Drain"],
        "CloneRelease": ["add_Changed", "remove_Changed"],
    }
    steps = {entry: [] for entry in events}
    offsets = Counter()
    selected = []
    for line in path.read_text(encoding="utf-8").splitlines():
        caller, _, op, token, target, _ = line.split("\t")
        entry = target.removeprefix("EventCases::")
        method = caller.removeprefix("EventCases+Publisher::")
        if entry in steps and caller.startswith("EventCases+Publisher::"):
            if method.startswith(("add_", "remove_")) or method == "Drain":
                if op in {"7C", "7F"}:
                    if not token.startswith("04"):
                        raise ValueError(f"Expected FieldDef in {line}")
                    steps[entry].append((method, op))
                elif op == "28" and token.startswith("2B"):
                    steps[entry].append((method, "atomic"))
        if caller == target == "EventCases::SelectedSlot" and op == "7C":
            selected.append(token)
        if caller == "EventCases::Effect":
            raise ValueError("Null receiver evaluated the replacement")
        if caller == "EventCases::CollectAndClear" and op == "28":
            offsets[entry, "nested_gc"] += 1
        if caller == "EventCases+Listener::Fold" and op == "80":
            offsets[entry, "fold"] += 1
    field_rows = path.with_name("fields.tsv").read_text(encoding="utf-8").splitlines()[2:]
    tokens = dict(row.split("\t") for row in field_rows)
    if selected != [tokens["Backup" if x & 1 else "Field"] for x in INPUTS]:
        raise ValueError("Wrong delegate field after merging conditional addresses")
    for entry, methods in events.items():
        sequence = []
        for method in methods:
            sequence.extend([(method, "7F" if method.endswith("_Global") else "7C"), (method, "atomic")])
        if steps[entry] != sequence * len(INPUTS):
            raise ValueError(f"Event trace mismatch in {entry} at {path}")
    if offsets != Counter({("OnlyAddress", "nested_gc"): 5, ("SelectedSlot", "nested_gc"): 5,
                           ("LastSequence", "fold"): 15}):
        raise ValueError(f"Unexpected nested GC or handler calls {offsets}")


def negative_images(work, dll):
    direct, selected, *fields = (work / "fields.tsv").read_text(encoding="utf-8").splitlines()
    tokens = {name: int(value, 16).to_bytes(4, "little") for name, value in
              (line.split("\t") for line in fields)}
    original = dll.read_bytes()
    variants = [
        ("ExchangeSlot", direct, "Field", ("Readonly", "Other", "Shared", "Alternate")),
        ("SelectedSlot", selected, "Backup", ("Readonly", "Other")),
    ]
    for entry, body_hex, field, replacements in variants:
        body = bytes.fromhex(body_hex)
        needle = b"\x7c" + tokens[field]
        if original.count(body) != 1 or body.count(needle) != 1:
            raise ValueError(f"Expected a unique {entry} body and ldflda")
        index = original.index(body) + body.index(needle) + 1
        for replacement in replacements:
            name = f"{entry}-{replacement}"
            mutated = bytearray(original)
            mutated[index:index + 4] = tokens[replacement]
            image = work / f"{name}.dll"
            image.write_bytes(mutated)
            yield entry, name, image


def verify(work, plain, audit, dll, rows):
    if plain.samefile(audit):
        raise ValueError("Separate plain and traced executables are required")
    trace = work / "dispatch.tsv"
    expected = [f"PASS EventCases::{name} 5" for name in rows]
    expected.append(f"NovaCLR priority methods={len(rows)} rows={5 * len(rows)} exceptions=0")
    hosts = [("plain", plain), ("audit", audit)]
    for label, host in hosts:
        args = [trace] if host == audit else []
        lines, errors = run(work, label, host, dll, work / "cases.tsv", *args)
        if errors or lines != expected:
            raise ValueError(f"Positive event checks failed in {label}")
    check_trace(trace)

    for entry, name, image in negative_images(work, dll):
        rejected = work / f"rejected-{entry}.tsv"
        rejected.write_text(rows[entry] + "\n" + rows["Instance"] + "\n", encoding="ascii")
        for label, host in hosts:
            args = [work / f"{name}.tsv"] if host == audit else []
            out, errors = run(work, f"{label}-{name}", host, image, rejected, *args, code=1)
            # The standard consumer checks the result sentinel and both guard
            # words on every failure. Verify all five calls and same-context recovery.
            refused = [line for line in errors if line.startswith("EventCases::")]
            want = [f"EventCases::{entry} input={x} expected={signed(EXPECTED[entry](x))} "
                    "actual=-2147483648 status=3" for x in INPUTS]
            recovery = ["PASS EventCases::Instance 5", "NovaCLR priority methods=2 rows=10 exceptions=0"]
            if refused != want or out != recovery:
                raise ValueError(f"Invalid rejection or recovery for {label}-{name}")
            if host == audit:
                trace = args[0].read_text(encoding="utf-8")
                if f"EventCases::{entry}" in trace or "EventCases::Instance" not in trace:
                    raise ValueError(f"Unexpected dispatch after rejecting {name}")
    print(expected[-1])
    print("Each host rejected 30 invalid field accesses and passed 30 follow-up invocations")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--plain", type=Path, required=True)
    parser.add_argument("--native", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.output:
        work = args.output.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="novaclr-event-closures-")).resolve()
    try:
        verify(work, args.plain.resolve(strict=True), args.native.resolve(strict=True), *build(work))
    except Exception:
        print("Retained evidence in", work)
        raise
    if not args.output:
        shutil.rmtree(work)


if __name__ == "__main__":
    main()
