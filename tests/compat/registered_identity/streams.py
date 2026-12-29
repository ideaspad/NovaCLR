"""Exercise Default stream binding with zero, one and two registered images."""
import argparse
import csv
import os
from pathlib import Path
import sys
import tempfile

from verify import AMBIGUOUS, HERE, INPUTS, MISSING, SENTINEL, build, digest, require, run

# Reuse the existing ordinary PE fixtures and C# array emitter.
sys.path.insert(0, str(HERE.parent))
from stream_contexts.verify import array, build as payload


MARKS = {"Left": 0x23, "Right": 0x6a}
NAMES = ("ByString", "ByName", "ByContext")


def scenarios():
    yield "missing", (), (*NAMES, "CustomOnly", "Control")
    yield "empty-stream", (), ("StreamRight", "Control")
    for side, other in (("Left", "Right"), ("Right", "Left")):
        same, conflict, recover = "Stream" + side, "Stream" + other, "Recover" + side
        suffix = side.lower()
        yield "names-" + suffix, (side,), (*NAMES, recover, conflict, same, "WithDefault", "Control")
        yield "stream-" + suffix, (side,), (same, *NAMES, "WithDefault", recover, "Control")
        yield "conflict-" + suffix, (side,), (conflict, *NAMES, same, recover, "WithDefault", "Control")
        yield "ambiguous-" + suffix, (side, other), (same, conflict, *NAMES, "CustomOnly", "Control")
        yield "duplicate-" + suffix, (side, side), (*NAMES, same, conflict, "CustomOnly", "Control")


def prepare(out):
    os.environ.pop("LIB", None)
    os.environ.pop("Platform", None)
    (out / "global.json").write_text('{"sdk":{"version":"10.0.403","rollForward":"disable"}}', encoding="ascii")
    source = (HERE / "StreamCalls.cs").read_text(encoding="utf-8")
    images = {}
    for key, marker in MARKS.items():
        path = payload(out / key, "RegisteredPayload", "public static class Marker { }\n", bytes([marker]))
        data = path.read_bytes()
        require(data.startswith(b"MZ") and len(data) <= 16384, "invalid payload")
        source = source.replace("/*" + key.upper() + "*/", array(data))
        images[key] = path
    caller = build(out, "StreamCalls", source)
    oracle = build(out, "StreamOracle", (HERE / "StreamOracle.cs").read_text(encoding="utf-8"), True)
    return images, caller, oracle


def expectation(name, registry, explicit):
    if name == "Control":
        return 81
    if name in ("CustomOnly", "WithDefault"):
        return 2047
    # Default cannot hold two independent registrations on .NET. Only the
    # NovaCLR host can supply an ambiguous directory to the same managed code.
    if explicit and len(registry) == 2:
        return AMBIGUOUS
    if name in NAMES:
        return MARKS[registry[0]] if registry else MISSING
    if name.startswith("Stream"):
        side = name.removeprefix("Stream")
        return AMBIGUOUS if registry and side != registry[0] else (1792 | MARKS[side])
    require(name == "Recover" + registry[0], "wrong recovery scenario")
    return 4095


def check_reference(phase, registry, methods, rows):
    tag, action, left, right = rows[0]
    preload = "empty" if not registry else "single"
    if len(registry) == 2:
        preload = "reused" if registry[0] == registry[1] else "rejected"
    require(tag == "registry" and action == preload and left != right, "wrong reference preload")
    calls = [(name, str(x)) for name in methods for x in INPUTS]
    require([(r[0], r[2]) for r in rows[1:]] == calls, "missing or reordered Microsoft results")
    tokens = {}
    for name, token, value, output, error in rows[1:]:
        want = expectation(name, registry, False)
        require(tokens.setdefault(name, token) == token, "inconsistent MethodDef")
        ok = (output == str(int(value) ^ want) and not error) if isinstance(want, int) else (not output and error == want)
        require(ok, f"{phase} .NET {name}({value}) got {output or error}, expected XOR mask or exception {want}")
    return tokens


def observe_miss(out, command):
    # A prior failed lookup of the simple name can affect later lookups in
    # the same CLR process even after a successful stream load. A previously
    # unrequested full name lets us verify that the stream was published.
    methods = ("ByString", "StreamLeft", "ByName", "ByContext", "ByString")
    rows = run([*command, "-", "-", *methods], out, "oracle-after-miss")
    calls = [(name, str(x)) for name in methods for x in INPUTS]
    require([(r[0], r[2]) for r in rows[1:]] == calls, "wrong .NET miss sequence")
    for name, _, value, output, error in rows[1:]:
        if name == "ByName":
            require(not error and int(output) == (int(value) ^ MARKS["Left"]), "missing stream after name miss")
        else:
            require(not output and error == MISSING, "unexpected .NET simple name result after miss")


def check_native(phase, registry, methods, tokens, rows, policy, failures):
    calls = [(phase, name, mode) for name in methods for mode in ("single", "batch")]
    require([tuple(r[:3]) for r in rows] == calls, "missing or reordered NovaCLR results")
    for _, name, mode, status, first, second, diagnostic in rows:
        want = expectation(name, registry, True)
        if isinstance(want, int):
            ok = (status == "0" and not diagnostic and int(first) == (INPUTS[0] ^ want)
                  and int(second) == ((INPUTS[1] ^ want) if mode == "batch" else SENTINEL))
        else:
            ok = (status == "6" and int(first) == int(second) == SENTINEL
                  and f"0x{tokens[name]} IL_" in diagnostic and f": {want} " in diagnostic
                  and f"[StreamCalls.dll!Registered.Entry.{name}]" in diagnostic)
        row = (phase, name, mode, expectation(name, registry, False), want, status, int(ok))
        policy.append(row)
        if not ok:
            failures.append((*row, first, second, diagnostic))


def verify(out, host):
    images, caller, oracle = prepare(out)
    paths = [caller, oracle, *images.values()] + ([host] if host else [])
    original = {path: digest(path) for path in paths}
    with (out / "inputs.sha256").open("w", encoding="utf-8", newline="") as stream:
        for path, sha in original.items():
            label = path.relative_to(out).as_posix() if path != host else path.name
            stream.write(f"{sha}  {label}\n")
    command = ["dotnet", "exec", "--fx-version", "10.0.14", oracle, caller, *images.values()]
    observe_miss(out, command)
    references = []
    for phase, registry, methods in scenarios():
        slots = [images[key] for key in registry] + ["-"] * (2 - len(registry))
        args = [*slots, *methods]
        rows = run([*command, *args], out, "oracle-" + phase)
        tokens = check_reference(phase, registry, methods, rows)
        references.append((phase, registry, methods, args, tokens))
    count = sum(len(item[2]) * len(INPUTS) for item in references)
    print(f"Microsoft .NET 10.0.14 {count} checks in {len(references)} processes plus 10 miss observations",
          flush=True)
    if not host:
        return
    policy, failures = [], []
    for phase, registry, methods, args, tokens in references:
        rows = run([host, "--streams", phase, caller, *args], out, "native-" + phase)
        check_native(phase, registry, methods, tokens, rows, policy, failures)
    require(all(digest(path) == sha for path, sha in original.items()), "input changed during run")
    with (out / "policy.tsv").open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("phase", "method", "mode", "dotnet", "explicit", "status", "match"))
        writer.writerows(policy)
    with (out / "failures.tsv").open("w", encoding="utf-8", newline="") as stream:
        csv.writer(stream, delimiter="\t", lineterminator="\n").writerows(failures)
    print(f"NovaCLR {len(policy) - len(failures)}/{len(policy)} explicit registry stream checks")
    require(not failures, f"first difference {failures[:1]}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--host", type=Path)
    mode.add_argument("--reference-only", action="store_true")
    parser.add_argument("--out", type=Path)
    options = parser.parse_args()
    if options.out:
        work = options.out.resolve()
        work.mkdir(parents=True)
    else:
        work = Path(tempfile.mkdtemp(prefix="registered-streams-", dir=Path.cwd()))
    print("Registered streams output", work, flush=True)
    verify(work, options.host.resolve(strict=True) if options.host else None)
